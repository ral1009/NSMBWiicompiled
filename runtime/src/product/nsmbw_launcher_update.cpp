// Update check for NSMBWCompiled.exe (docs/futureplans.md section 7e, step (b): check and log only).
//
// Asks GitHub for the newest release of ral1009/NSMBWiicompiled and compares its tag (v0.3.2) with
// this build's NSMBW_VERSION (set once in runtime/cmake/NsmbwProduct.cmake). The answer is the JSON
// from https://api.github.com/repos/ral1009/NSMBWiicompiled/releases/latest: no login is needed for
// a public repo (GitHub allows 60 such requests per hour per IP address), drafts and prereleases
// are never "latest", and each asset carries a "digest": "sha256:..." the later download step will
// check the zip against.
//
// Why it lives in the launcher: the game DLL is locked by Windows once loaded, so only the launcher,
// before LoadLibrary, can ever replace it; and the launcher already owns the pre-game window.
//
// It uses WinHTTP (part of Windows, winhttp.dll), so the package gains no new DLL. Any failure -
// offline, DNS, timeout, GitHub down, rate limit, unexpected JSON - only logs and the game starts
// as before; the check must never stop anyone from playing.
#include "nsmbw_launcher_update.h"

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <future>
#include <iterator>
#include <memory>
#include <sstream>
#include <thread>
#include <vector>

#ifndef NSMBW_VERSION
#error "NSMBW_VERSION must be defined by the build (NsmbwProduct.cmake)"
#endif

namespace nsmbw_launcher {
namespace {

constexpr const char* kLatestReleaseUrl = "https://api.github.com/repos/ral1009/NSMBWiicompiled/releases/latest";
// A release JSON is a few KB; the notes are the only part that can grow. Anything far larger is
// not what we asked for.
constexpr size_t kMaxResponseBytes = 4u << 20;

const char* Env(const char* name) {
    const char* v = std::getenv(name);
    return (v != nullptr && *v != '\0') ? v : nullptr;
}

std::wstring Widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

// ---- A minimal JSON reader ----------------------------------------------------------------------
// Only what a GitHub release needs: objects, arrays, strings (with \u escapes), numbers, true/false/
// null. Written here rather than adding a JSON library for one small document. Keys and values are
// kept in two parallel vectors because std::vector may hold the not-yet-complete Json type, while
// std::pair<std::string, Json> may not.
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    bool boolean = false;
    double number = 0;
    std::string string;
    std::vector<Json> items;        // array elements, or object values
    std::vector<std::string> keys;  // object keys, same order as items

    const Json* Get(const char* key) const {
        if (type != Type::Object) return nullptr;
        for (size_t i = 0; i < keys.size(); ++i)
            if (keys[i] == key) return &items[i];
        return nullptr;
    }
    std::string Str(const char* key) const {
        const Json* v = Get(key);
        return (v && v->type == Type::String) ? v->string : std::string();
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& text) : s_(text) {}

    bool Parse(Json& out) {
        // A UTF-8 byte-order mark (EF BB BF) is not JSON, but Windows tools write one (PowerShell
        // 5.1's Set-Content -Encoding utf8 does). GitHub never sends it; a test file can have it.
        if (s_.compare(0, 3, "\xEF\xBB\xBF") == 0) pos_ = 3;
        if (!Value(out, 0)) return false;
        SkipSpace();
        return pos_ == s_.size();  // trailing garbage = not valid JSON
    }

private:
    const std::string& s_;
    size_t pos_ = 0;

    void SkipSpace() {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r')) ++pos_;
    }
    bool Eat(char c) {
        SkipSpace();
        if (pos_ < s_.size() && s_[pos_] == c) { ++pos_; return true; }
        return false;
    }
    bool Literal(const char* word) {
        const size_t n = std::char_traits<char>::length(word);
        if (s_.compare(pos_, n, word) != 0) return false;
        pos_ += n;
        return true;
    }

    bool Value(Json& out, int depth) {
        if (depth > 64) return false;  // a hostile document can't recurse us off the stack
        SkipSpace();
        if (pos_ >= s_.size()) return false;
        const char c = s_[pos_];
        if (c == '{') return Object(out, depth);
        if (c == '[') return Array(out, depth);
        if (c == '"') { out.type = Json::Type::String; return String(out.string); }
        if (Literal("true")) { out.type = Json::Type::Bool; out.boolean = true; return true; }
        if (Literal("false")) { out.type = Json::Type::Bool; out.boolean = false; return true; }
        if (Literal("null")) { out.type = Json::Type::Null; return true; }
        return Number(out);
    }

    bool Object(Json& out, int depth) {
        out.type = Json::Type::Object;
        ++pos_;  // '{'
        if (Eat('}')) return true;
        do {
            SkipSpace();
            std::string key;
            if (pos_ >= s_.size() || s_[pos_] != '"' || !String(key)) return false;
            if (!Eat(':')) return false;
            out.keys.push_back(std::move(key));
            out.items.emplace_back();
            if (!Value(out.items.back(), depth + 1)) return false;
        } while (Eat(','));
        return Eat('}');
    }

    bool Array(Json& out, int depth) {
        out.type = Json::Type::Array;
        ++pos_;  // '['
        if (Eat(']')) return true;
        do {
            out.items.emplace_back();
            if (!Value(out.items.back(), depth + 1)) return false;
        } while (Eat(','));
        return Eat(']');
    }

    bool Number(Json& out) {
        const char* begin = s_.c_str() + pos_;
        char* end = nullptr;
        out.number = std::strtod(begin, &end);
        if (end == begin) return false;
        out.type = Json::Type::Number;
        pos_ += static_cast<size_t>(end - begin);
        return true;
    }

    static void AppendUtf8(std::string& out, uint32_t cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    bool Hex4(uint32_t& v) {
        if (pos_ + 4 > s_.size()) return false;
        v = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = s_[pos_++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(c - 'A' + 10);
            else return false;
        }
        return true;
    }

    bool String(std::string& out) {
        ++pos_;  // opening quote
        while (pos_ < s_.size()) {
            const char c = s_[pos_++];
            if (c == '"') return true;
            if (c != '\\') { out += c; continue; }  // UTF-8 bytes pass through unchanged
            if (pos_ >= s_.size()) return false;
            const char e = s_[pos_++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    // \uXXXX is a UTF-16 unit; characters above U+FFFF (emoji in release notes)
                    // arrive as two of them, a "surrogate pair", that combine into one code point.
                    uint32_t cp = 0;
                    if (!Hex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF && s_.compare(pos_, 2, "\\u") == 0) {
                        pos_ += 2;
                        uint32_t low = 0;
                        if (!Hex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    }
                    AppendUtf8(out, cp);
                    break;
                }
                default: return false;
            }
        }
        return false;  // no closing quote
    }
};

// ---- Fetching -----------------------------------------------------------------------------------

// Every WinHTTP handle must be closed; this closes it when it goes out of scope, on every return.
struct InternetHandle {
    HINTERNET h = nullptr;
    explicit InternetHandle(HINTERNET handle) : h(handle) {}
    ~InternetHandle() { if (h) WinHttpCloseHandle(h); }
    InternetHandle(const InternetHandle&) = delete;
    InternetHandle& operator=(const InternetHandle&) = delete;
};

// One GET, handing the body to `onData` piece by piece as it arrives (a 273 MB zip must not be held
// in memory). `onData` returns false to stop early (cancel). `receiveTimeoutMs` is how long one read
// may wait for data: short for the release check, long for the download.
bool HttpGetStream(const std::string& url, int receiveTimeoutMs,
                   const std::function<bool(const char*, size_t)>& onData, std::string& error) {
    const std::wstring wurl = Widen(url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    wchar_t host[256] = {};
    wchar_t path[2048] = {};
    parts.lpszHostName = host;
    parts.dwHostNameLength = static_cast<DWORD>(std::size(host));
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &parts)) { error = "bad URL"; return false; }

    // The User-Agent is required by GitHub's API; a generic name, nothing about the player.
    InternetHandle session(WinHttpOpen(L"NSMBWCompiled-updater", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                       WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.h) { error = "WinHttpOpen failed (" + std::to_string(GetLastError()) + ")"; return false; }
    // resolve, connect, send, receive (ms). Short connects: a slow network must not hold up the game.
    WinHttpSetTimeouts(session.h, 3000, 3000, 3000, receiveTimeoutMs);

    InternetHandle connection(WinHttpConnect(session.h, host, parts.nPort, 0));
    if (!connection.h) { error = "connect failed (" + std::to_string(GetLastError()) + ")"; return false; }
    const DWORD flags = parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    InternetHandle request(WinHttpOpenRequest(connection.h, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                              WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!request.h) { error = "request failed (" + std::to_string(GetLastError()) + ")"; return false; }

    // WinHTTP follows redirects by itself, which the download needs: github.com/.../releases/download/
    // answers 302 to a githubusercontent.com address that serves the file.
    const wchar_t* headers = L"Accept: application/vnd.github+json\r\n";
    if (!WinHttpSendRequest(request.h, headers, static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.h, nullptr)) {
        // 12002 = timeout, 12007 = name not resolved (offline), 12029 = cannot connect.
        error = "no response (WinHTTP error " + std::to_string(GetLastError()) + ")";
        return false;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
    if (status != 200) {
        // 403 here is usually the hourly rate limit; 404 means the repo has no release yet.
        error = "HTTP " + std::to_string(status);
        return false;
    }

    std::vector<char> buffer(256 * 1024);
    for (;;) {
        DWORD read = 0;
        if (!WinHttpReadData(request.h, buffer.data(), static_cast<DWORD>(buffer.size()), &read)) {
            error = "connection lost (WinHTTP error " + std::to_string(GetLastError()) + ")";
            return false;
        }
        if (read == 0) break;  // end of the response
        if (!onData(buffer.data(), read)) { error = "stopped"; return false; }
    }
    return true;
}

bool HttpGet(const std::string& url, std::string& body, std::string& error) {
    bool tooLarge = false;
    const bool ok = HttpGetStream(url, 5000, [&](const char* data, size_t n) {
        if (body.size() + n > kMaxResponseBytes) { tooLarge = true; return false; }
        body.append(data, n);
        return true;
    }, error);
    if (tooLarge) error = "response too large";
    return ok;
}

bool ReadLocalFile(const std::string& path, std::string& body, std::string& error) {
    std::ifstream in(Widen(path).c_str(), std::ios::binary);  // wide name: paths with non-ASCII folders
    if (!in) { error = "cannot open " + path; return false; }
    std::ostringstream ss;
    ss << in.rdbuf();
    body = ss.str();
    return true;
}

// ---- The check ----------------------------------------------------------------------------------

UpdateInfo RunCheck(const std::string& source) {
    UpdateInfo info;
    std::string body;
    const bool isHttp = source.rfind("http://", 0) == 0 || source.rfind("https://", 0) == 0;
    if (!(isHttp ? HttpGet(source, body, info.error) : ReadLocalFile(source, body, info.error))) return info;

    Json root;
    if (!JsonParser(body).Parse(root) || root.type != Json::Type::Object) {
        info.error = "response is not a JSON object";
        return info;
    }
    // /releases/latest never returns these, but a test file or another URL could.
    const Json* draft = root.Get("draft");
    const Json* pre = root.Get("prerelease");
    if ((draft && draft->boolean) || (pre && pre->boolean)) {
        info.error = "latest entry is a draft or prerelease";
        return info;
    }
    std::string tag = root.Str("tag_name");
    if (tag.empty()) { info.error = "no tag_name"; return info; }
    if (tag[0] == 'v' || tag[0] == 'V') tag.erase(0, 1);
    info.latestVersion = tag;
    info.notes = root.Str("body");
    info.releaseUrl = root.Str("html_url");
    // Only ever send the player to our own releases, whatever a response says.
    if (info.releaseUrl.rfind("https://github.com/ral1009/NSMBWiicompiled/releases/", 0) != 0)
        info.releaseUrl = "https://github.com/ral1009/NSMBWiicompiled/releases/latest";

    // The package zip is NSMBWCompiled-v<version>-<commit>.zip (package_nsmbw.ps1).
    if (const Json* assets = root.Get("assets"); assets && assets->type == Json::Type::Array) {
        for (const Json& asset : assets->items) {
            const std::string name = asset.Str("name");
            if (name.rfind("NSMBWCompiled-v", 0) != 0 || name.size() < 4 || name.compare(name.size() - 4, 4, ".zip") != 0)
                continue;
            info.zipName = name;
            info.zipUrl = asset.Str("browser_download_url");
            if (const Json* size = asset.Get("size"); size && size->type == Json::Type::Number)
                info.zipSize = static_cast<uint64_t>(size->number);
            const std::string digest = asset.Str("digest");  // absent on assets uploaded before mid-2025
            if (digest.rfind("sha256:", 0) == 0) info.zipSha256 = digest.substr(7);
            break;
        }
    }
    info.checked = true;
    info.newer = CompareVersions(info.latestVersion, NSMBW_VERSION) > 0;
    return info;
}

// ---- The download (step (d)) --------------------------------------------------------------------

constexpr const char* kOurDownloads = "https://github.com/ral1009/NSMBWiicompiled/releases/download/";

// SHA-256 through Windows' own crypto library (bcrypt.dll), fed piece by piece as the zip arrives,
// so the file never has to be read a second time.
class Sha256 {
public:
    Sha256() {
        if (BCryptOpenAlgorithmProvider(&alg_, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0)
            ok_ = BCryptCreateHash(alg_, &hash_, nullptr, 0, nullptr, 0, 0) == 0;
    }
    ~Sha256() {
        if (hash_) BCryptDestroyHash(hash_);
        if (alg_) BCryptCloseAlgorithmProvider(alg_, 0);
    }
    Sha256(const Sha256&) = delete;
    Sha256& operator=(const Sha256&) = delete;
    bool Ok() const { return ok_; }
    void Add(const char* data, size_t n) {
        ok_ = ok_ && BCryptHashData(hash_, reinterpret_cast<PUCHAR>(const_cast<char*>(data)), static_cast<ULONG>(n), 0) == 0;
    }
    std::string HexDigest() {
        unsigned char digest[32] = {};
        if (!ok_ || BCryptFinishHash(hash_, digest, sizeof(digest), 0) != 0) return {};
        static const char* hex = "0123456789abcdef";
        std::string out;
        for (unsigned char b : digest) { out += hex[b >> 4]; out += hex[b & 15]; }
        return out;
    }

private:
    BCRYPT_ALG_HANDLE alg_ = nullptr;
    BCRYPT_HASH_HANDLE hash_ = nullptr;
    bool ok_ = false;
};

std::string Lower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

// Shared with the background thread. If the launcher stops waiting, the thread keeps its own
// reference and finishes harmlessly; nothing it touches is freed under it.
std::shared_future<UpdateInfo> g_check;
bool g_started = false;
bool g_logged = false;

}  // namespace

int CompareVersions(const std::string& a, const std::string& b) {
    // "0.10.0" vs "0.9.1": compared field by field as numbers. A string compare would put 0.10
    // before 0.9. Missing fields count as 0, so "0.4" equals "0.4.0".
    size_t i = 0, j = 0;
    while (i < a.size() || j < b.size()) {
        unsigned long x = 0, y = 0;
        while (i < a.size() && a[i] >= '0' && a[i] <= '9') x = x * 10 + static_cast<unsigned long>(a[i++] - '0');
        while (j < b.size() && b[j] >= '0' && b[j] <= '9') y = y * 10 + static_cast<unsigned long>(b[j++] - '0');
        if (x != y) return x < y ? -1 : 1;
        // Skip the '.' (or anything else that ends a field, like "-beta").
        while (i < a.size() && !(a[i] >= '0' && a[i] <= '9')) ++i;
        while (j < b.size() && !(b[j] >= '0' && b[j] <= '9')) ++j;
    }
    return 0;
}

bool ManagedByRecompLauncher() {
    const char* managed = Env("RECOMPLAUNCHER");
    return managed && std::string(managed) == "1";
}

void StartUpdateCheck() {
    if (ManagedByRecompLauncher()) return;  // even with NSMBW_UPDATE_URL set
    const char* override = Env("NSMBW_UPDATE_URL");
    if (!override && (Env("NSMBW_AUTO_PRESS_SELFTEST") || Env("NSMBW_NO_UPDATE_CHECK"))) return;
    const std::string source = override ? override : kLatestReleaseUrl;
    std::packaged_task<UpdateInfo()> task([source] { return RunCheck(source); });
    g_check = task.get_future().share();
    std::thread(std::move(task)).detach();
    g_started = true;
}

UpdateInfo FinishUpdateCheck(unsigned timeoutMs) {
    UpdateInfo info;
    std::string state;
    if (!g_started) {
        state = "skipped";
    } else if (g_check.wait_for(std::chrono::milliseconds(timeoutMs)) != std::future_status::ready) {
        state = "still running after " + std::to_string(timeoutMs) + " ms; not waiting";
    } else {
        info = g_check.get();
    }
    if (!g_logged) {
        g_logged = true;
        if (info.checked) {
            std::fprintf(stderr, "[updater] running %s, latest release %s: %s", NSMBW_VERSION, info.latestVersion.c_str(),
                         info.newer ? "update available" : "up to date");
            if (info.newer)
                std::fprintf(stderr, " (zip %.1f MB, sha256 %s)", static_cast<double>(info.zipSize) / (1024.0 * 1024.0),
                             info.zipSha256.empty() ? "not listed" : info.zipSha256.c_str());
            std::fprintf(stderr, "\n");
        } else {
            std::fprintf(stderr, "[updater] running %s, check %s\n", NSMBW_VERSION,
                         state.empty() ? ("failed: " + info.error).c_str() : state.c_str());
        }
    }
    return info;
}

bool DownloadUpdate(const UpdateInfo& info, const std::filesystem::path& dir, DownloadProgress& progress,
                    std::filesystem::path& zipPath, std::string& error) {
    namespace fs = std::filesystem;
    // Only ever download our own release assets. A test (NSMBW_UPDATE_URL set) may use a local server.
    if (info.zipUrl.rfind(kOurDownloads, 0) != 0 && !Env("NSMBW_UPDATE_URL")) {
        error = "download address is not this project's releases: " + info.zipUrl;
        return false;
    }
    // The name becomes a file name in `dir`: no folders, drive letters or "..".
    if (info.zipName.empty() || info.zipName.find_first_of("/\\:") != std::string::npos ||
        info.zipName.find("..") != std::string::npos) {
        error = "unusable file name: " + info.zipName;
        return false;
    }
    // Both are required. Every asset uploaded since mid-2025 has a digest, so a release without one
    // is not something this updater should install.
    if (info.zipSize == 0 || info.zipSha256.size() != 64) {
        error = "the release does not list the zip's size and SHA-256";
        return false;
    }

    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) { error = "cannot create " + dir.string() + ": " + ec.message(); return false; }
    // Room for the zip, its extracted copy, and the old files kept for rollback during install.
    ULARGE_INTEGER freeBytes{};
    if (GetDiskFreeSpaceExW(dir.c_str(), &freeBytes, nullptr, nullptr) && freeBytes.QuadPart < info.zipSize * 3) {
        error = "not enough free disk space (need " + std::to_string(info.zipSize * 3 / (1024 * 1024)) + " MB, have " +
                std::to_string(freeBytes.QuadPart / (1024 * 1024)) + " MB)";
        return false;
    }

    const fs::path finalPath = dir / Widen(info.zipName);
    fs::path partPath = finalPath;
    partPath += L".part";
    Sha256 sha;
    if (!sha.Ok()) { error = "SHA-256 is not available"; return false; }

    bool writeFailed = false;
    bool tooLong = false;
    {
        std::ofstream out(partPath.c_str(), std::ios::binary | std::ios::trunc);
        if (!out) { error = "cannot write " + partPath.string() + " (is the folder read-only?)"; return false; }
        const bool ok = HttpGetStream(info.zipUrl, 30000, [&](const char* data, size_t n) {
            if (progress.cancel.load()) return false;
            const uint64_t total = progress.received.load() + n;
            if (total > info.zipSize) { tooLong = true; return false; }
            out.write(data, static_cast<std::streamsize>(n));
            if (!out) { writeFailed = true; return false; }
            sha.Add(data, n);
            progress.received.store(total);
            return true;
        }, error);
        out.close();
        if (progress.cancel.load()) error = "cancelled";
        else if (writeFailed || out.fail()) error = "writing the download failed (disk full?)";
        else if (tooLong) error = "the server sent more than the release's " + std::to_string(info.zipSize) + " bytes";
        else if (ok && progress.received.load() != info.zipSize)
            error = "download ended early (" + std::to_string(progress.received.load()) + " of " +
                    std::to_string(info.zipSize) + " bytes)";
        else if (ok) error.clear();
    }
    if (error.empty()) {
        const std::string got = sha.HexDigest();
        if (got != Lower(info.zipSha256)) error = "SHA-256 mismatch: got " + got + ", release lists " + Lower(info.zipSha256);
    }
    if (!error.empty()) {
        fs::remove(partPath, ec);
        return false;
    }
    fs::remove(finalPath, ec);
    fs::rename(partPath, finalPath, ec);
    if (ec) {
        error = "cannot rename the download: " + ec.message();
        fs::remove(partPath, ec);
        return false;
    }
    zipPath = finalPath;
    return true;
}

}  // namespace nsmbw_launcher
