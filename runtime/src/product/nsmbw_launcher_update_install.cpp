// Installing a downloaded update (docs/futureplans.md section 7e, step (e)).
//
// The launcher runs this before any game DLL is loaded, with a zip DownloadUpdate has already
// checked against the release's SHA-256:
//   1. Unpack it into update\new\ with Windows' own tar.exe (System32; it reads zip and refuses
//      entries with ".." or absolute paths). Our zips hold one folder, NSMBWCompiled\.
//   2. Write update\installing.txt: the version, then every file the zip brings.
//   3. For each file: rename the current one to <name>.old, then move the new one in. Windows will
//      not let a running exe or a loaded DLL (this launcher, libc++.dll, libunwind.dll) be
//      overwritten or deleted, but it does let it be renamed, which is why it is done this way.
//   4. Rename installing.txt to installed.txt, start the new NSMBWCompiled.exe and exit.
// On the next start (whichever version that is), FinishPendingUpdate deletes the .old files and
// the update\ folder.
//
// Only files that are in the zip are touched. Saves and settings are not in it
// (%LOCALAPPDATA%\WiiCompiled, or UserData\ when portable), nor is nsmbw_data\ or disc\. Paths under
// UserData\ or update\, and portable.txt, are refused even if a zip ever contained them.
//
// If a step fails (a file locked by another program, no write access), every file done so far is put
// back from its .old copy. If the process dies mid-way (power loss, killed), installing.txt is still
// there at the next start, and FinishPendingUpdate completes the install: each file's step only
// looks at which of new / current / .old exist, so it can be repeated after stopping anywhere.
#include "nsmbw_launcher_update.h"

#include "nsmbw_launcher_setup.h"
#include "runtime_config.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace nsmbw_launcher {
namespace {

namespace fs = std::filesystem;

const char* Env(const char* name) {
    const char* v = std::getenv(name);
    return (v != nullptr && *v != '\0') ? v : nullptr;
}

fs::path GameDir() { return RuntimeConfigFile::ExecutableDirectory().value_or(fs::current_path()); }
fs::path UpdateDir() { return GameDir() / "update"; }
fs::path OldName(const fs::path& p) {
    fs::path old = p;
    old += L".old";
    return old;
}

std::string Utf8(const fs::path& p) {
    const std::u8string s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}
fs::path FromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

// update\installing.txt and update\installed.txt: line 1 the version, line 2 the folder the new files
// are in (relative to update\), then one game-relative path per line ('/' separators, UTF-8).
struct Journal {
    std::string version;
    fs::path sourceRoot;
    std::vector<fs::path> files;
};

bool WriteJournal(const fs::path& path, const Journal& j) {
    std::ofstream out(path.c_str(), std::ios::trunc);
    out << j.version << "\n" << Utf8(j.sourceRoot) << "\n";
    for (const auto& f : j.files) out << Utf8(f) << "\n";
    out.flush();
    return static_cast<bool>(out);
}

bool ReadJournal(const fs::path& path, Journal& j) {
    std::ifstream in(path.c_str());
    std::string line;
    if (!std::getline(in, j.version) || !std::getline(in, line)) return false;
    j.sourceRoot = FromUtf8(line);
    while (std::getline(in, line))
        if (!line.empty()) j.files.push_back(FromUtf8(line));
    return true;
}

std::string LastError(const char* what, const fs::path& p) {
    return std::string(what) + " " + Utf8(p) + " (Windows error " + std::to_string(GetLastError()) + ")";
}

// Puts one new file in place. Repeatable: it decides from which files exist, so running it again
// after stopping anywhere finishes the job. src = the new file, dst = where it goes.
bool SwapOne(const fs::path& src, const fs::path& dst, std::string& error) {
    std::error_code ec;
    if (!fs::exists(src, ec)) return true;  // moved in already
    fs::create_directories(dst.parent_path(), ec);
    if (fs::exists(dst, ec)) {
        // dst is still the old file. A .old next to it can only be left from an earlier update.
        const fs::path old = OldName(dst);
        if (fs::exists(old, ec) && !DeleteFileW(old.c_str())) { error = LastError("cannot delete", old); return false; }
        if (!MoveFileExW(dst.c_str(), old.c_str(), MOVEFILE_WRITE_THROUGH)) { error = LastError("cannot rename", dst); return false; }
    }
    if (!MoveFileExW(src.c_str(), dst.c_str(), MOVEFILE_WRITE_THROUGH)) { error = LastError("cannot move in", dst); return false; }
    return true;
}

// Undoes SwapOne for `files` (an install that failed part-way): the new file goes, the .old comes
// back. A file without a .old was new in this version and is just removed. Best effort: a failure
// here is logged, and the files stay as they are.
void RollBack(const fs::path& game, const std::vector<fs::path>& files) {
    std::error_code ec;
    for (auto it = files.rbegin(); it != files.rend(); ++it) {
        const fs::path dst = game / *it;
        const fs::path old = OldName(dst);
        if (fs::exists(old, ec)) {
            if (fs::exists(dst, ec) && !DeleteFileW(dst.c_str()))
                std::fprintf(stderr, "[updater] rollback: %s\n", LastError("cannot delete", dst).c_str());
            if (!MoveFileExW(old.c_str(), dst.c_str(), MOVEFILE_WRITE_THROUGH))
                std::fprintf(stderr, "[updater] rollback: %s\n", LastError("cannot restore", dst).c_str());
        } else if (fs::exists(dst, ec)) {
            fs::remove(dst, ec);
        }
    }
}

// A path the update may never write, whatever the zip says: the player's data and our own work folder.
bool Protected(const fs::path& rel) {
    const std::wstring first = rel.begin() == rel.end() ? std::wstring() : rel.begin()->wstring();
    return _wcsicmp(first.c_str(), L"UserData") == 0 || _wcsicmp(first.c_str(), L"update") == 0 ||
           _wcsicmp(rel.wstring().c_str(), L"portable.txt") == 0;
}

// Swaps every journal file in. On failure, rolls back what it did and returns false.
bool SwapAll(const Journal& j, std::string& error) {
    const fs::path game = GameDir();
    const fs::path source = UpdateDir() / j.sourceRoot;
    // Test hook: NSMBW_UPDATE_CRASH_TEST=<n> ends the process after n files, like a power cut.
    const int crashAfter = Env("NSMBW_UPDATE_CRASH_TEST") ? std::atoi(Env("NSMBW_UPDATE_CRASH_TEST")) : -1;
    std::vector<fs::path> done;
    for (const auto& rel : j.files) {
        if (crashAfter >= 0 && static_cast<int>(done.size()) == crashAfter) {
            std::fprintf(stderr, "[updater] test: stopping the process after %d files\n", crashAfter);
            std::fflush(stderr);
            TerminateProcess(GetCurrentProcess(), 3);
        }
        done.push_back(rel);
        if (!SwapOne(source / rel, game / rel, error)) {
            RollBack(game, done);
            return false;
        }
    }
    return true;
}

// Deletes the .old files of a finished install, then update\. The old launcher may still be closing
// when the new one starts, so its .old exe is retried for a few seconds before giving up until the
// next start.
bool CleanUpFinished(const Journal& j) {
    const fs::path game = GameDir();
    bool all = true;
    std::error_code ec;
    for (const auto& rel : j.files) {
        const fs::path old = OldName(game / rel);
        if (!fs::exists(old, ec)) continue;
        bool gone = false;
        for (int attempt = 0; attempt < 30 && !gone; ++attempt) {
            gone = DeleteFileW(old.c_str()) != 0;
            if (!gone) Sleep(100);
        }
        if (!gone) {
            std::fprintf(stderr, "[updater] %s; will retry next start\n", LastError("cannot delete", old).c_str());
            all = false;
        }
    }
    return all;
}

}  // namespace

bool FinishPendingUpdate() {
    if (ManagedByRecompLauncher()) return false;
    const fs::path upd = UpdateDir();
    std::error_code ec;
    if (!fs::exists(upd, ec)) return false;
    const fs::path installing = upd / "installing.txt";
    const fs::path installed = upd / "installed.txt";
    Journal j;
    if (fs::exists(installing, ec)) {
        if (!ReadJournal(installing, j)) {
            std::fprintf(stderr, "[updater] update\\installing.txt is unreadable; leaving the files as they are\n");
            return false;
        }
        std::fprintf(stderr, "[updater] finishing an interrupted install of %s\n", j.version.c_str());
        std::string error;
        if (!SwapAll(j, error)) {
            std::fprintf(stderr, "[updater] could not finish it (%s); the old files were put back\n", error.c_str());
            fs::remove_all(upd, ec);
            return false;
        }
        fs::rename(installing, installed, ec);
        // This process is still the old launcher, with the old libc++.dll and libunwind.dll loaded
        // (now renamed to .old). Loading the new game DLL on top of them could mix versions, so
        // start the new launcher, exactly as after a normal install; it does the cleanup below.
        // Found by test_update_install.ps1's crash case (2026-11-29).
        if (RestartGame(j.version)) return true;
    }
    if (fs::exists(installed, ec)) {
        if (j.files.empty() && !ReadJournal(installed, j)) return false;
        if (!CleanUpFinished(j)) return false;
        std::fprintf(stderr, "[updater] cleaned up after installing %s\n", j.version.c_str());
    }
    // Also clears what a cancelled or failed download left (an empty folder, a .part file).
    fs::remove_all(upd, ec);
    return false;
}

bool InstallUpdate(const fs::path& zip, const std::string& version, std::string& error) {
    const fs::path upd = UpdateDir();
    const fs::path unpacked = upd / "new";
    std::error_code ec;
    fs::remove_all(unpacked, ec);
    fs::create_directories(unpacked, ec);

    // System32's tar.exe by full path, so no other tar.exe on PATH can be picked up.
    wchar_t system[MAX_PATH] = {};
    GetSystemDirectoryW(system, MAX_PATH);
    const fs::path tar = fs::path(system) / L"tar.exe";
    if (!fs::exists(tar, ec)) { error = "Windows' tar.exe is missing (needs Windows 10 1803 or newer)"; return false; }
    const int code = RunWithWaitWindow(L"\"" + tar.wstring() + L"\" -xf \"" + zip.wstring() + L"\" -C \"" + unpacked.wstring() + L"\"",
                                       L"\r\n  Installing the update - this takes a few seconds.");
    if (code != 0) {
        error = "unpacking the zip failed (tar exit code " + std::to_string(code) + ")";
        fs::remove_all(upd, ec);  // the zip too: nothing in update\ is of use now
        return false;
    }

    // The zip's files sit in one folder (NSMBWCompiled\), or at its top level.
    Journal j;
    j.version = version;
    if (fs::exists(unpacked / L"NSMBWCompiled.exe", ec)) {
        j.sourceRoot = L"new";
    } else {
        for (const auto& e : fs::directory_iterator(unpacked, ec))
            if (e.is_directory() && fs::exists(e.path() / L"NSMBWCompiled.exe")) j.sourceRoot = fs::path(L"new") / e.path().filename();
    }
    if (j.sourceRoot.empty()) {
        error = "the zip has no NSMBWCompiled.exe";
        fs::remove_all(upd, ec);
        return false;
    }
    const fs::path source = upd / j.sourceRoot;
    for (const auto& e : fs::recursive_directory_iterator(source, ec)) {
        if (!e.is_regular_file()) continue;
        const fs::path rel = fs::relative(e.path(), source, ec);
        if (Protected(rel)) {
            std::fprintf(stderr, "[updater] not installing %s (player data)\n", Utf8(rel).c_str());
            continue;
        }
        j.files.push_back(rel);
    }
    // The zip is no longer needed; its space helps on a nearly full disk.
    fs::remove(zip, ec);

    const fs::path installing = upd / "installing.txt";
    if (!WriteJournal(installing, j)) { error = "cannot write " + Utf8(installing); return false; }
    if (!SwapAll(j, error)) {
        fs::remove_all(upd, ec);
        return false;
    }
    fs::rename(installing, upd / "installed.txt", ec);
    std::fprintf(stderr, "[updater] installed %s (%zu files)\n", version.c_str(), j.files.size());
    return true;
}

bool RestartGame(const std::string& installedVersion) {
    // The new launcher reads this to avoid offering the same version again, in case that build
    // reports an older version than its tag (a release built without bumping NSMBW_VERSION_DOT).
    SetEnvironmentVariableA("NSMBW_UPDATED_TO", installedVersion.c_str());
    const fs::path exe = GameDir() / L"NSMBWCompiled.exe";
    std::wstring cmd = L"\"" + exe.wstring() + L"\"";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    // Inherit handles: a test run's redirected log continues into the new process.
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, 0, nullptr, GameDir().c_str(), &si, &pi)) {
        std::fprintf(stderr, "[updater] could not start the new version (Windows error %lu)\n", GetLastError());
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    std::fprintf(stderr, "[updater] started the new version\n");
    return true;
}

}  // namespace nsmbw_launcher
