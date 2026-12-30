// The last lines of a crash log (2026-12-30).
//
// Why at the end: RecompLauncher's automatic reports hold only the last few KB of the log, and the
// enabled mods are named near its start. GitHub issues 37 and 42 were read as crashes of the plain
// game until the player attached the whole file, which showed a mod whose code patches are skipped.
#include "nsmbw_crash_summary.h"

#include "hle/storage/riivolution.h"
#include "runtime_config.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#ifndef NSMBW_VERSION
#define NSMBW_VERSION "?"
#endif
#ifndef NSMBW_GAME_TAG
#define NSMBW_GAME_TAG "?"
#endif

extern "C" uint32_t g_nsmbwCurrentSceneProfile;

namespace nsmbw_crash_summary {
namespace {

// Filled by Prepare. A plain buffer: Print runs in a crashing process and must not allocate.
char g_mods[1024] = "not read yet (crashed while starting)";
std::atomic_bool g_printed{false};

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
}

void Print() noexcept {
    if (g_printed.exchange(true)) return;
    std::fprintf(stderr, "[nsmbw] ---- summary ----\n[nsmbw] version %s, game %s, scene %u (%s)\n[nsmbw] mods: %s\n",
                 NSMBW_VERSION, NSMBW_GAME_TAG, g_nsmbwCurrentSceneProfile, SceneName(g_nsmbwCurrentSceneProfile),
                 g_mods);
    std::fflush(stderr);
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
