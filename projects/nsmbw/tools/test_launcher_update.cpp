// Tests the launcher's update check (runtime/src/product/nsmbw_launcher_update.cpp) without
// starting the game: version comparison, the JSON reader, and the release-JSON handling, using
// fake release files written to a temp folder. Pass --online to also query the real GitHub API.
//
//   clang++ -std=c++20 -O1 -DNSMBW_VERSION=\"0.3.1\" -I runtime/src/product
//       projects/nsmbw/tools/test_launcher_update.cpp -lwinhttp -o build/test_launcher_update.exe
//   build/test_launcher_update.exe [--online]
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

    if (argc > 1 && std::string(argv[1]) == "--online") {
        const auto info = RunCheck(kLatestReleaseUrl);
        Expect(info.checked, "GitHub: latest " + info.latestVersion + ", zip " + std::to_string(info.zipSize) +
                                 " bytes, sha256 " + info.zipSha256 + (info.checked ? "" : " error: " + info.error));
    }

    std::printf("%s (%d failed)\n", g_failures ? "FAILED" : "all passed", g_failures);
    return g_failures ? 1 : 0;
}
