// Tests the launcher's update check (runtime/src/product/nsmbw_launcher_update.cpp) without
// starting the game: version comparison, the JSON reader, and the release-JSON handling, using
// fake release files written to a temp folder. Pass --online to also query the real GitHub API.
// With --server it also tests the download (DownloadUpdate) against update_test_server.py:
//
//   clang++ -std=c++20 -O1 -DNSMBW_VERSION=\"0.3.1\" -I runtime/src/product
//       projects/nsmbw/tools/test_launcher_update.cpp -lwinhttp -lbcrypt -o build/test_launcher_update.exe
//   build/test_launcher_update.exe [--online] [--server http://127.0.0.1:<port> <served file> <its sha256>]
//   (start the server first: python -I projects/nsmbw/tools/update_test_server.py <port> <served file>)
//
// Includes the .cpp itself so the file-local functions (RunCheck, JsonParser) are reachable.
// Exit code 0 = every case passed.

#include "nsmbw_launcher_update.cpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

using namespace nsmbw_launcher;

namespace {

int g_failures = 0;

void Expect(bool ok, const std::string& what) {
    std::printf("%s  %s\n", ok ? "pass" : "FAIL", what.c_str());
    if (!ok) ++g_failures;
}

std::string WriteTemp(const char* name, const std::string& text) {
    const auto path = std::filesystem::temp_directory_path() / name;
    std::ofstream(path, std::ios::binary) << text;
    return path.string();
}

// A trimmed copy of the real v0.3.1 response's shape, with the fields the check reads.
std::string Release(const std::string& tag, bool prerelease, const std::string& extraAsset = "") {
    return "{\n  \"tag_name\": \"" + tag + "\",\n  \"draft\": false,\n  \"prerelease\": " +
           (prerelease ? "true" : "false") +
           ",\n  \"body\": \"Fixes \\\"quotes\\\", a tab\\there, caf\\u00e9 and \\ud83c\\udf44\\r\\n- item\",\n"
           "  \"assets\": [\n" + extraAsset +
           "    {\"name\": \"NSMBWCompiled-v" + tag.substr(1) + "-abc1234.zip\", \"size\": 286017583,\n"
           "     \"digest\": \"sha256:faa54adad26ac853bf58b5c2a897f1706f8743d2f4c3e99807523bfdea8f6ba4\",\n"
           "     \"browser_download_url\": \"https://github.com/ral1009/NSMBWiicompiled/releases/download/" + tag +
           "/x.zip\", \"uploader\": {\"id\": 1, \"site_admin\": false}, \"download_count\": 0, \"label\": null}\n"
           "  ]\n}\n";
}

// Download cases against update_test_server.py, which serves `servedFile` (known `sha256`).
void TestDownloads(const std::string& server, const std::string& servedFile, const std::string& sha256) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "nsmbw_update_download_test";
    std::error_code ec;
    fs::remove_all(dir, ec);

    UpdateInfo base;
    base.latestVersion = "0.4.0";
    base.zipName = "NSMBWCompiled-v0.4.0-abc1234.zip";
    base.zipSize = fs::file_size(servedFile);
    base.zipSha256 = sha256;

    auto run = [&](UpdateInfo info, const std::string& mode, std::string& error, int cancelAfterMs = 0) {
        info.zipUrl = server + "/" + mode + "/" + info.zipName;
        DownloadProgress progress;
        std::thread canceller;
        if (cancelAfterMs > 0) canceller = std::thread([&] { Sleep(cancelAfterMs); progress.cancel.store(true); });
        fs::path zip;
        const bool ok = DownloadUpdate(info, dir, progress, zip, error);
        if (canceller.joinable()) canceller.join();
        return ok;
    };
    auto leftovers = [&] {
        size_t n = 0;
        for (const auto& e : fs::directory_iterator(dir, ec)) { (void)e; ++n; }
        return n;
    };

    // A local server is not one of our release addresses; DownloadUpdate allows it only in a test
    // (NSMBW_UPDATE_URL set). First check that it refuses without that.
    _putenv_s("NSMBW_UPDATE_URL", "");
    {
        std::string error;
        Expect(!run(base, "ok", error), "foreign download address refused (" + error + ")");
    }
    _putenv_s("NSMBW_UPDATE_URL", "test");
    {
        std::string error;
        const bool ok = run(base, "ok", error);
        const fs::path zip = dir / base.zipName;
        Expect(ok && fs::exists(zip) && fs::file_size(zip) == base.zipSize && leftovers() == 1,
               "good download: verified zip in place, no .part left" + (ok ? std::string() : " (" + error + ")"));
        fs::remove(zip, ec);
    }
    {
        UpdateInfo info = base;
        info.zipSha256 = std::string(64, '0');
        std::string error;
        Expect(!run(info, "ok", error) && error.find("SHA-256 mismatch") == 0 && leftovers() == 0,
               "wrong SHA-256 rejected, nothing left (" + error.substr(0, 40) + "...)");
    }
    {
        UpdateInfo info = base;
        for (char& c : info.zipSha256) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        std::string error;
        Expect(run(info, "ok", error), "upper-case SHA-256 in the release accepted");
        fs::remove(dir / base.zipName, ec);
    }
    {
        std::string error;
        Expect(!run(base, "short", error) && leftovers() == 0, "connection cut halfway rejected (" + error + ")");
    }
    {
        std::string error;
        Expect(!run(base, "extra", error) && leftovers() == 0, "more bytes than the release lists rejected (" + error + ")");
    }
    {
        std::string error;
        Expect(!run(base, "missing", error) && error == "HTTP 404" && leftovers() == 0, "404 rejected (" + error + ")");
    }
    {
        std::string error;
        const auto start = std::chrono::steady_clock::now();
        const bool ok = run(base, "slow", error, 400);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        Expect(!ok && error == "cancelled" && leftovers() == 0 && ms < 2000,
               "cancel stops in " + std::to_string(ms) + " ms, nothing left (" + error + ")");
    }
    {
        UpdateInfo info = base;
        info.zipName = "..\\evil.zip";
        std::string error;
        Expect(!run(info, "ok", error), "file name with a folder in it refused (" + error + ")");
    }
    {
        UpdateInfo info = base;
        info.zipSha256.clear();
        std::string error;
        Expect(!run(info, "ok", error), "release without a SHA-256 refused (" + error + ")");
    }
    _putenv_s("NSMBW_UPDATE_URL", "");
    fs::remove_all(dir, ec);
}

}  // namespace

int main(int argc, char** argv) {
    // Versions.
    Expect(CompareVersions("0.3.2", "0.3.1") > 0, "0.3.2 > 0.3.1");
    Expect(CompareVersions("0.10.0", "0.9.9") > 0, "0.10.0 > 0.9.9 (numeric, not text)");
    Expect(CompareVersions("0.3.1", "0.3.1") == 0, "0.3.1 == 0.3.1");
    Expect(CompareVersions("0.4", "0.4.0") == 0, "0.4 == 0.4.0");
    Expect(CompareVersions("0.3.0", "0.3.1") < 0, "0.3.0 < 0.3.1");
    Expect(CompareVersions("1.0.0", "0.99.99") > 0, "1.0.0 > 0.99.99");

    // A newer release, with an unrelated asset listed first.
    {
        const auto info = RunCheck(WriteTemp("nsmbw_upd_newer.json",
            Release("v0.4.0", false, "    {\"name\": \"source.tar.gz\", \"size\": 5, \"browser_download_url\": \"https://x/y\"},\n")));
        Expect(info.checked && info.newer, "v0.4.0 is newer than " NSMBW_VERSION);
        Expect(info.latestVersion == "0.4.0", "tag v0.4.0 -> 0.4.0");
        Expect(info.zipSize == 286017583, "zip size read");
        Expect(info.zipUrl.find("/v0.4.0/") != std::string::npos, "zip URL is the package, not source.tar.gz");
        Expect(info.zipSha256 == "faa54adad26ac853bf58b5c2a897f1706f8743d2f4c3e99807523bfdea8f6ba4", "digest read");
        Expect(info.notes == "Fixes \"quotes\", a tab\there, caf\xC3\xA9 and \xF0\x9F\x8D\x84\r\n- item",
               "notes: escapes, \\u00e9 and a surrogate pair decoded to UTF-8");
    }
    // A UTF-8 byte-order mark in front (PowerShell 5.1 writes one) and the release page URL.
    {
        const auto info = RunCheck(WriteTemp("nsmbw_upd_bom.json", "\xEF\xBB\xBF" + Release("v0.4.0", false)));
        Expect(info.checked && info.newer, "file with a UTF-8 byte-order mark still reads");
        Expect(info.releaseUrl == "https://github.com/ral1009/NSMBWiicompiled/releases/latest",
               "no html_url -> our latest-release page");
    }
    {
        std::string j = Release("v0.4.0", false);
        j.insert(2, "\"html_url\": \"https://evil.example/releases/x\",\n");
        const auto info = RunCheck(WriteTemp("nsmbw_upd_evil.json", j));
        Expect(info.releaseUrl == "https://github.com/ral1009/NSMBWiicompiled/releases/latest",
               "a foreign html_url is replaced by ours");
    }
    // Same version.
    {
        const auto info = RunCheck(WriteTemp("nsmbw_upd_same.json", Release("v" NSMBW_VERSION, false)));
        Expect(info.checked && !info.newer, "same version is not an update");
    }
    // Older release (e.g. the tag was deleted and an old one became latest).
    {
        const auto info = RunCheck(WriteTemp("nsmbw_upd_old.json", Release("v0.2.2", false)));
        Expect(info.checked && !info.newer, "older version is not an update");
    }
    // Prerelease is refused.
    {
        const auto info = RunCheck(WriteTemp("nsmbw_upd_pre.json", Release("v9.0.0", true)));
        Expect(!info.checked && !info.newer, "prerelease ignored (" + info.error + ")");
    }
    // Broken JSON, cut-off JSON, a JSON array, and GitHub's error object.
    for (const auto& [name, text] : {std::pair<const char*, std::string>{"broken", "{\"tag_name\": \"v9.0.0\","},
                                     {"truncated", Release("v9.0.0", false).substr(0, 200)},
                                     {"array", "[1, 2, 3]"},
                                     {"rate-limit", "{\"message\": \"API rate limit exceeded\", \"documentation_url\": \"x\"}"},
                                     {"deep", std::string(1000, '[') + std::string(1000, ']')}}) {
        const auto info = RunCheck(WriteTemp("nsmbw_upd_bad.json", text));
        Expect(!info.checked && !info.newer, std::string(name) + " -> no update (" + info.error + ")");
    }
    // Missing file.
    {
        const auto info = RunCheck("C:\\does\\not\\exist.json");
        Expect(!info.checked, "missing file -> no update (" + info.error + ")");
    }
    // Unreachable host: must fail, and fail within the timeouts (not hang).
    {
        const auto start = std::chrono::steady_clock::now();
        const auto info = RunCheck("https://nonexistent.invalid/releases/latest");
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        Expect(!info.checked && ms < 6000, "unresolvable host fails in " + std::to_string(ms) + " ms (" + info.error + ")");
    }

    for (int a = 1; a < argc; ++a) {
        const std::string arg = argv[a];
        if (arg == "--online") {
            const auto info = RunCheck(kLatestReleaseUrl);
            Expect(info.checked, "GitHub: latest " + info.latestVersion + ", zip " + std::to_string(info.zipSize) +
                                     " bytes, sha256 " + info.zipSha256 + (info.checked ? "" : " error: " + info.error));
        } else if (arg == "--server" && a + 3 < argc) {
            TestDownloads(argv[a + 1], argv[a + 2], argv[a + 3]);
            a += 3;
        }
    }

    std::printf("%s (%d failed)\n", g_failures ? "FAILED" : "all passed", g_failures);
    return g_failures ? 1 : 0;
}
