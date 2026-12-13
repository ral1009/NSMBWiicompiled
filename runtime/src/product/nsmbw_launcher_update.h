#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>

namespace nsmbw_launcher {

// What the update check found (docs/futureplans.md section 7e). Step (b) of that plan only logs it;
// the prompt, download and install come later and read the same struct.
struct UpdateInfo {
    bool checked = false;        // the release list was fetched and parsed
    bool newer = false;          // latestVersion > the running NSMBW_VERSION
    std::string latestVersion;   // "0.3.2" (tag without the leading v)
    std::string notes;           // release body (Markdown), UTF-8
    std::string releaseUrl;      // html_url: the release's page on github.com
    std::string zipName;         // the asset's file name, NSMBWCompiled-v<version>-<commit>.zip
    std::string zipUrl;          // browser_download_url of that asset
    std::string zipSha256;       // hex digest from the API ("sha256:..." with the prefix removed)
    uint64_t zipSize = 0;
    std::string error;           // why checked is false, for the log
};

// Started by RecompLauncher (https://recomplauncher.com), which installs our releases itself: a
// self-update would replace files under it, so StartUpdateCheck and FinishPendingUpdate do nothing.
bool ManagedByRecompLauncher();

// Starts the check on a background thread, so it overlaps the CPU check and the setup screen.
// Does nothing in test runs (NSMBW_AUTO_PRESS_SELFTEST) or with NSMBW_NO_UPDATE_CHECK=1, unless
// NSMBW_UPDATE_URL is set: that replaces the GitHub address, and a value not starting with http
// is read as a local file (a fake release JSON for testing).
void StartUpdateCheck();

// Waits at most `timeoutMs` for the check and returns its result (checked=false if it is still
// running, was skipped, or failed). Logs one "[updater]" line the first time it is called.
UpdateInfo FinishUpdateCheck(unsigned timeoutMs);

// Shared between the download thread and the progress dialog.
struct DownloadProgress {
    std::atomic<uint64_t> received{0};
    std::atomic<bool> cancel{false};  // set by the dialog's Cancel; the download stops at its next piece
};

// Step (d): downloads info.zipUrl into `dir` as <zipName>.part, hashing it as it arrives, and renames
// it to <zipName> only when its size and SHA-256 match the release. Anything else deletes the part
// file and returns false with `error` set ("cancelled" for a cancel).
bool DownloadUpdate(const UpdateInfo& info, const std::filesystem::path& dir, DownloadProgress& progress,
                    std::filesystem::path& zipPath, std::string& error);

// Step (e), nsmbw_launcher_update_install.cpp. InstallUpdate unpacks a verified zip and swaps its
// files in (old ones kept as <name>.old, all put back on failure). RestartGame starts the new
// NSMBWCompiled.exe. FinishPendingUpdate runs first thing at every start: it completes an install
// that was interrupted (and then restarts into the new version: returns true, the caller exits),
// deletes the .old files of a finished one, and removes update\.
bool InstallUpdate(const std::filesystem::path& zip, const std::string& version, std::string& error);
bool RestartGame(const std::string& installedVersion);
bool FinishPendingUpdate();

// The update prompt (nsmbw_launcher_update_prompt.cpp). Kept out of nsmbw_launcher_update.cpp so
// that file still builds alone for test_launcher_update.cpp, without the config headers.
enum class UpdateChoice {
    StartGame,  // no prompt shown, or "Not now", or "Skip this version": go on and load the game
    Quit,       // "Download" opened the release page: close, so the files can be replaced
};
UpdateChoice OfferUpdate(const UpdateInfo& info);

// Exposed for testing: compares "0.10.0" > "0.9.1" numerically. Returns <0, 0, >0.
int CompareVersions(const std::string& a, const std::string& b);

}  // namespace nsmbw_launcher
