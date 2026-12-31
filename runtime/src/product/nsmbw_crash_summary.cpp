// The last lines of a crash log, and the window that tells the player what went wrong (2026-12-30).
//
// Why at the end: RecompLauncher's automatic reports hold only the last few KB of the log, and the
// enabled mods are named near its start. GitHub issues 37 and 42 were read as crashes of the plain
// game until the player attached the whole file, which showed a mod whose code patches are skipped.
#include "nsmbw_crash_summary.h"

#include "nsmbw_file_check.h"

#include "hle/storage/riivolution.h"
#include "runtime_config.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

#ifndef NSMBW_VERSION
#define NSMBW_VERSION "?"
#endif
#ifndef NSMBW_GAME_TAG
#define NSMBW_GAME_TAG "?"
#endif

extern "C" uint32_t g_nsmbwCurrentSceneProfile;

std::filesystem::path NsmbwDataDirPath();  // nsmbw_product.cpp

namespace nsmbw_crash_summary {
namespace {

// Filled by Prepare. A plain buffer: Print runs in a crashing process and must not allocate.
char g_mods[1024] = "not read yet (crashed while starting)";
bool g_haveMods = false;
char g_damagedFile[128] = "";  // set in Report
std::atomic_bool g_reported{false};
char g_exceptionText[512] = "";

// The last screen file the game did not find, and when. A healthy run can miss one too, so it is only
// blamed when the crash follows at once: the game uses the result in the same frame.
char g_missingFile[64] = "";
std::chrono::steady_clock::time_point g_missingAt;
constexpr auto kMissingFileWindow = std::chrono::seconds(1);

bool MissingFileJustNow() noexcept {
    return g_missingFile[0] != '\0' && std::chrono::steady_clock::now() - g_missingAt < kMissingFileWindow;
}

const char* SceneName(uint32_t profile) noexcept {
    switch (profile) {
    case 0: return "boot";
    case 3: return "world map";
    case 5: return "title screen or level";
    case 6: case 7: return "course intro";
    case 8: return "movie";
    case 10: return "file select / game setup";
    default: return "other";
    }
}

std::string ModList() {
    std::string out;
    for (const auto& name : RuntimeRiivolution::ActiveModNames()) out += (out.empty() ? "" : ", ") + name;
    return out;
}

}  // namespace

void Prepare() {
    std::string text = ModList();
    if (text.empty()) {
        text = "none";
    } else if (const size_t skipped = RuntimeRiivolution::SkippedCodeParts(); skipped > 0) {
        text += " (" + std::to_string(skipped) + " part(s) that change game code were left out)";
    }
    std::snprintf(g_mods, sizeof(g_mods), "%s", text.c_str());
    g_haveMods = !ModList().empty();
}

void NoteMissingFile(const char* name) noexcept {
    static const bool log = std::getenv("NSMBW_LOG_MISSING_FILES") != nullptr;
    if (log) std::fprintf(stderr, "[nsmbw] screen file not found: %s\n", name);
    // A screen's layout (.brlyt) is asked for first and its animations after it; keep the layout's
    // name, which says more to the player and to us than its last animation's.
    if (MissingFileJustNow() && std::string_view(g_missingFile).ends_with(".brlyt") &&
        !std::string_view(name).ends_with(".brlyt")) {
        return;
    }
    std::snprintf(g_missingFile, sizeof(g_missingFile), "%s", name);
    g_missingAt = std::chrono::steady_clock::now();
}

namespace {

void PrintSummary(bool missingFile) noexcept {
    std::fprintf(stderr, "[nsmbw] ---- summary ----\n");
    if (g_damagedFile[0] != '\0') std::fprintf(stderr, "[nsmbw] DAMAGED FILE: %s (differs from checksums.txt)\n", g_damagedFile);
    if (missingFile) std::fprintf(stderr, "[nsmbw] missing screen file just before: %s\n", g_missingFile);
    std::fprintf(stderr, "[nsmbw] version %s, game %s, scene %u (%s)\n[nsmbw] mods: %s\n", NSMBW_VERSION,
                 NSMBW_GAME_TAG, g_nsmbwCurrentSceneProfile, SceneName(g_nsmbwCurrentSceneProfile), g_mods);
    std::fflush(nullptr);
}

#ifdef _WIN32
// Static: the crashed thread may have very little stack left (guest threads run on small fibers).
char g_windowText[3072];
wchar_t g_windowTextWide[3072];

DWORD WINAPI ShowWindowThread(void*) {
    MultiByteToWideChar(CP_UTF8, 0, g_windowText, -1, g_windowTextWide, int(std::size(g_windowTextWide)) - 1);
    if (MessageBoxW(nullptr, g_windowTextWide, L"NSMBWCompiled stopped",
                    MB_YESNO | MB_DEFBUTTON2 | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST) == IDYES) {
        const std::wstring log = L"/select,\"" + (NsmbwDataDirPath() / "NSMBWCompiled.log").wstring() + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", log.c_str(), nullptr, SW_SHOWNORMAL);
    }
    return 0;
}

bool ShowWindow(std::string_view category, std::string_view details, bool missingFile) noexcept {
    // Scripted runs have nobody to close it; NSMBW_CRASH_WINDOW=1 shows it to them anyway.
    if (std::getenv("NSMBW_AUTO_PRESS_SELFTEST") != nullptr && std::getenv("NSMBW_CRASH_WINDOW") == nullptr) return false;
    char reason[1024];
    if (g_damagedFile[0] != '\0') {
        std::snprintf(reason, sizeof(reason),
                      "The game's file \"%s\" is damaged: it's no longer the same as when it was downloaded. That can "
                      "crash the game anywhere.\n\nRestart the PC, then extract the download again over this folder. If a "
                      "file gets damaged again, check the PC's memory and drive.", g_damagedFile);
    } else if (missingFile) {
        std::snprintf(reason, sizeof(reason), "The game needed the screen file \"%s\", and it isn't in the game's files.%s",
                      g_missingFile, g_haveMods ? " A mod has probably replaced the file that should contain it." : "");
    } else if (category.empty() && details.empty()) {
        std::snprintf(reason, sizeof(reason), "The cause isn't known. The log may show more.");
    } else {
        std::snprintf(reason, sizeof(reason), "%.*s%s%.*s\n\nThis is where it stopped; what led to it isn't known.",
                      int(std::min<size_t>(category.size(), 200)), category.data(),
                      category.empty() || details.empty() ? "" : ":\n", int(std::min<size_t>(details.size(), 600)),
                      details.data());
    }
    std::snprintf(g_windowText, sizeof(g_windowText),
                  "The game had to stop.\n\nWhat went wrong:\n%s\n\nWhere: %s\nMods: %s\n\n%s\n\n"
                  "Show the log file? (Attach it if you report this.)",
                  reason, SceneName(g_nsmbwCurrentSceneProfile), g_mods,
                  g_damagedFile[0] != '\0' ? "Your save is kept separately and isn't affected."
                  : g_haveMods ? "Try again with the mods off: hold Shift while starting the game and choose Mods..."
                             : "If it happens again at the same place, please report it on the project's GitHub page.");
    // On its own thread: a message box needs more stack than a guest fiber has, and the crashed thread
    // may own the game window, which would then have to answer the box's messages.
    if (const HANDLE thread = CreateThread(nullptr, 0, ShowWindowThread, nullptr, 0, nullptr)) {
        WaitForSingleObject(thread, INFINITE);
        CloseHandle(thread);
    }
    return true;
}
#endif

}  // namespace

void Report(std::string_view category, std::string_view details) noexcept {
    if (g_reported.exchange(true)) return;
    const bool missingFile = MissingFileJustNow();  // before the window: it waits for the player
    PrintSummary(missingFile);  // before the check below too, in case that one fails
    std::snprintf(g_damagedFile, sizeof(g_damagedFile), "%s", nsmbw_file_check::DamagedFile().c_str());
    if (g_damagedFile[0] != '\0') PrintSummary(missingFile);
#ifdef _WIN32
    if (ShowWindow(category, details, missingFile)) {
        PrintSummary(missingFile);  // again: other threads kept logging while the window was open
    }
#endif
}

void InstallHandlers() {
    // An uncaught exception: keep its text for the window. The previous handler prints it and aborts.
    static std::terminate_handler previousTerminate = nullptr;
    previousTerminate = std::set_terminate(+[] {
        if (const std::exception_ptr current = std::current_exception()) {
            try {
                std::rethrow_exception(current);
            } catch (const std::exception& e) {
                std::snprintf(g_exceptionText, sizeof(g_exceptionText), "%s", e.what());
            } catch (...) {
            }
        }
        if (previousTerminate != nullptr) previousTerminate();
        std::abort();
    });
    std::signal(SIGABRT, +[](int) { Report("", g_exceptionText); });
#ifdef _WIN32
    // A native fault nobody handled. nsmbw_product.cpp's vectored handler also sees the faults the
    // guest-memory handler then repairs, so it can't report. The previous filter still runs.
    static LPTOP_LEVEL_EXCEPTION_FILTER previousFilter = nullptr;
    previousFilter = SetUnhandledExceptionFilter(+[](EXCEPTION_POINTERS* info) -> LONG {
        const DWORD code = info->ExceptionRecord->ExceptionCode;
        // An uncaught C++ exception passes here first, as libunwind's own code ("GCC" | 0x20000000).
        // Continuing returns to the throw, which then calls std::terminate (above), where its text is.
        if ((code & 0x20FFFFFFu) == 0x20474343u &&
            (info->ExceptionRecord->ExceptionFlags & EXCEPTION_NONCONTINUABLE) == 0) {
            return EXCEPTION_CONTINUE_EXECUTION;
        }
        static char text[128];
        std::snprintf(text, sizeof(text), "%s (Windows error 0x%08lX).",
                      code == EXCEPTION_ACCESS_VIOLATION ? "The program used a memory address that isn't valid"
                                                         : "The program itself failed",
                      static_cast<unsigned long>(code));
        Report("", text);
        return previousFilter != nullptr ? previousFilter(info) : EXCEPTION_CONTINUE_SEARCH;
    });
#endif
    // Test hook: crash on purpose 20 s after start, each way that does not go through the runtime's
    // own fatal-error call.
    if (const char* kind = std::getenv("NSMBW_DEBUG_CRASH")) {
        std::thread([fault = std::string_view(kind) == "fault"] {
            std::this_thread::sleep_for(std::chrono::seconds(20));
            if (fault) *reinterpret_cast<volatile int*>(uintptr_t{16}) = 1;
            throw std::runtime_error("NSMBW_DEBUG_CRASH test exception");
        }).detach();
    }
}

bool ConfirmModsWithSkippedCode() {
#ifdef _WIN32
    const size_t skipped = RuntimeRiivolution::SkippedCodeParts();
    if (skipped == 0) return true;
    // Scripted runs have nobody to press the button; NSMBW_MOD_CODE_WARNING=1 shows it to them anyway.
    if (std::getenv("NSMBW_AUTO_PRESS_SELFTEST") != nullptr && std::getenv("NSMBW_MOD_CODE_WARNING") == nullptr) {
        return true;
    }
    // Asked once per set of mods: the marker holds what the player last said yes to.
    const std::string mods = ModList();
    const std::string key = std::to_string(skipped) + "\n" + mods;
    const auto marker = RuntimeConfigFile::ApplicationDataDirectory() / "mod_code_warning_shown";
    {
        std::ifstream in(marker, std::ios::binary);
        if (in && std::string(std::istreambuf_iterator<char>(in), {}) == key) return true;
    }
    const std::string text = "Enabled mods: " + mods + "\n\n" + std::to_string(skipped) +
                             " part(s) of these mods change the game's code. This port can't use those parts and leaves "
                             "them out, so the game may crash or behave wrongly.\n\nTo turn a mod off, press F9 in the "
                             "game, or hold Shift while starting it and choose Mods...\n\nStart the game anyway?";
    std::wstring wide(size_t(MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, wide.data(), int(wide.size()));
    const int answer = MessageBoxW(nullptr, wide.c_str(), L"NSMBWCompiled - mods",
                                   MB_OKCANCEL | MB_ICONWARNING | MB_SETFOREGROUND);
    std::fprintf(stderr, "[nsmbw] mod code warning: %s\n", answer == IDOK ? "start anyway" : "not started");
    if (answer != IDOK) return false;
    std::error_code ec;
    std::filesystem::create_directories(marker.parent_path(), ec);
    std::ofstream(marker, std::ios::binary) << key;
#endif
    return true;
}

}  // namespace nsmbw_crash_summary
