#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <toml.hpp>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#else
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#endif

struct RuntimeUserConfig {
    std::optional<bool> widescreen;
    std::optional<std::string> aspectRatio; // [video] aspect_ratio = "16:9" | "4:3" | "21:9" | "<w>:<h>" (wider than 16:9)
    std::optional<int32_t> windowPosX;
    std::optional<int32_t> windowPosY;
    std::optional<uint32_t> windowWidth;
    std::optional<uint32_t> windowHeight;
    std::optional<float> resolutionMultiplier;
    std::optional<std::string> graphicsApi;
    std::optional<std::string> displayMode;
    std::optional<uint32_t> frameInterpolationFps;
    std::optional<bool> skipUnreadyPipelines;
    std::optional<bool> disableCopyFilter;
    std::optional<bool> textureReplacements;
    std::optional<std::string> textureFilter; // NSMBW: [video] texture_filter, "original" | "smooth" | "upscaled"
    std::optional<uint32_t> antiAliasing;      // NSMBW: [video] anti_aliasing, MSAA samples: 0 (off) or 4
    std::optional<bool> textureDumps;
    std::optional<bool> showFps;
    std::optional<float> audioVolume;
    std::optional<float> audioMusicVolume;
    std::optional<float> audioSoundEffectsVolume;
    std::optional<float> audioUiVolume;
    std::optional<float> audioVoicesVolume;
    std::optional<bool> audioMuted;
    std::optional<bool> audioMixWorker;
    // NSMBW: [gameplay] power_up_freeze - false skips the freeze while a player changes size
    // (projects/nsmbw/native/nsmbw_power_up_freeze.cpp).
    std::optional<bool> powerUpFreeze;
    // NSMBW: [gameplay] infinite_lives - true stops a death from taking a life
    // (projects/nsmbw/native/nsmbw_infinite_lives.cpp); death_counter - true shows the deaths on the
    // current course (runtime/src/product/nsmbw_death_counter.cpp); death_counter_all_levels - true
    // counts across every course since the game started instead (2026-12-20).
    std::optional<bool> infiniteLives;
    std::optional<bool> deathCounter;
    std::optional<bool> deathCounterAllLevels;
    // NSMBW: [gameplay] map_course_deaths / map_best_time - true shows that row for the course under
    // the player on the world map (runtime/src/product/nsmbw_course_records.cpp, 2026-12-20).
    std::optional<bool> mapCourseDeaths;
    std::optional<bool> mapBestTime;
    // NSMBW: [gameplay] player_collision - false lets co-op players pass through each other
    // (nsmbw_player_collision.cpp); level_timer - true shows a game-frame timer in a course
    // (runtime/src/product/nsmbw_level_timer.cpp).
    std::optional<bool> playerCollision;
    std::optional<bool> levelTimer;
    // NSMBW: [gameplay] unlimited_time - true stops the course clock (nsmbw_unlimited_time.cpp) and
    // removes it from the HUD; hud_coins / hud_star_coins / hud_score - false removes that part of
    // the course HUD (nsmbw_hud_live.cpp, at once).
    std::optional<bool> unlimitedTime;
    std::optional<bool> hudCoins;
    std::optional<bool> hudStarCoins;
    std::optional<bool> hudScore;
    // NSMBW: [game] language = "en" | "fr" | "de" | "es" | "it" | "auto" (the Windows display
    // language). Answers the game's SCGetLanguage (runtime/src/hle/sc.cpp); applies after a restart.
    std::optional<std::string> language;
    // NSMBW: [game] title_biome = "grass" | "desert" | "snow" | "beach" | "forest" | "mountain" |
    // "sky" | "lava" | "underground" | "underwater" | "random" (the default) - the title screen's
    // level (nsmbw_title_biome.cpp).
    std::optional<std::string> titleBiome;
    std::optional<bool> attenuateMusicWhenMediaPlays;
    std::optional<bool> networkEnabled;
    std::optional<std::string> nandRoot;
    std::optional<std::string> dvdRoot;
    // The one canonical Retro Rewind installation, owned and updated by the frontend. Setup records
    // it here instead of copying the pack, so an asset-only update is visible on the next launch.
    std::optional<std::string> retroRewindRoot;
    std::vector<std::string> overlayRoots;
    // Controller mappings use Wii/GameCube button names as keys and up to two
    // comma-separated SDL-style physical button names ("south", or
    // "dpad_up,left_shoulder") as values; pressing either bound button counts.
    std::array<std::optional<std::string>, 12> controllerButtons;
    // NSMBW button prompt icons: "auto" (follow the last-used device), "wii", "xbox",
    // "playstation", "switch" or "keyboard".
    std::optional<std::string> buttonIcons;
#ifdef _WIN32
    // One-based physical WUP-028 adapter port assigned to each game port.
    // Zero or a missing value means the adapter does not own that game port.
    std::array<uint32_t, 4> gameCubeAdapterPorts{};
#endif
};

namespace RuntimeConfigFile {

// Narrow path strings are UTF-8 everywhere in the runtime; string() and the
// char path constructor would use the ANSI codepage on Windows, which drops
// characters the codepage cannot represent.
inline std::string PathToUtf8(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

inline std::filesystem::path PathFromUtf8(std::string_view text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

inline constexpr const char* kConfigFileName = "Config.toml";
inline constexpr const char* kApplicationDirectoryName = "WiiCompiled";

// Portable layout. A directory holding kPortableMarkerFileName is a portable root; every piece of
// runtime user state (Config.toml, NAND, Cache, Logs) lives in <root>/UserData instead of
// %LOCALAPPDATA%. The marker is searched for from the executable's directory upwards, which is what
// makes an installation survive being moved or carried on removable media.
inline constexpr const char* kPortableMarkerFileName = "portable.txt";
inline constexpr const char* kPortableUserDataDirectoryName = "UserData";

// The installed layout puts products two levels below the root (<root>/Install/Base/game.exe). The
// bound is deliberately small so an unrelated marker far up a drive can never capture an ordinary
// installation.
inline constexpr int kPortableSearchDepth = 4;

inline std::string Trim(std::string_view text) {
    size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }
    size_t end = text.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

inline std::string RemoveComment(std::string_view line) {
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (inDouble && ch == '\\' && !escaped) {
            escaped = true;
            continue;
        }
        if (ch == '\'' && !inDouble) {
            inSingle = !inSingle;
        } else if (ch == '"' && !inSingle && !escaped) {
            inDouble = !inDouble;
        } else if (ch == '#' && !inSingle && !inDouble) {
            return std::string(line.substr(0, i));
        }
        escaped = false;
    }
    return std::string(line);
}

// 0 = Auto (match the window); otherwise any scale from 1 (native 528 rows) to 8. This was a fixed
// list (0, 1, 1.5, 2, 3, 4, 6, 8) until 2026-11-15: the F10 presets became heights on 2026-11-07
// (1080p = 1080 / 528 = 2.0455, 4K = 4.0909, ...), so every preset but Auto and native was saved and
// then rejected on the next launch, which fell back to 1.0.
inline bool IsSupportedResolutionMultiplier(float value) {
    return value == 0.0f || (std::isfinite(value) && value >= 1.0f && value <= 8.0f);
}

// Must stay in step with the backend table in main.cpp, which is what actually
// maps these to AuroraBackend.
inline bool IsSupportedGraphicsApi(std::string_view value) {
    static constexpr std::array<std::string_view, 3> values{"auto", "d3d12", "vulkan"};
    return std::find(values.begin(), values.end(), value) != values.end();
}

inline bool IsSupportedDisplayMode(std::string_view value) {
    static constexpr std::array<std::string_view, 3> values{
        "windowed", "borderless", "exclusive",
    };
    return std::find(values.begin(), values.end(), value) != values.end();
}

inline bool IsSupportedFrameInterpolationFps(uint32_t value) {
    // 1 = "Match display" (settings_overlay.cpp kMatchDisplayConfigValue): the rate follows the
    // display's refresh. 240 was migrated to 180 by upstream; offered again since 2026-11-15.
    return value == 0 || value == 1 || value == 120 || value == 180 || value == 240;
}

inline std::optional<std::filesystem::path> ExecutableDirectory() {
#ifdef _WIN32
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            return std::nullopt;
        }
        if (length < buffer.size() - 1) {
            buffer.resize(length);
            return std::filesystem::path(buffer).parent_path();
        }
        buffer.resize(buffer.size() * 2);
    }
#else
    // /proc/self/exe is a Linux-specific magic symlink to the running executable; readlink()
    // does not NUL-terminate and silently truncates if the buffer is too small, so this grows
    // the buffer until the result no longer fills it completely, the same doubling strategy as
    // the Windows branch above uses for GetModuleFileNameW.
    std::string buffer(256, '\0');
    for (;;) {
        const ssize_t length = readlink("/proc/self/exe", buffer.data(), buffer.size());
        if (length < 0) {
            return std::nullopt;
        }
        if (static_cast<size_t>(length) < buffer.size()) {
            buffer.resize(static_cast<size_t>(length));
            return std::filesystem::path(buffer).parent_path();
        }
        buffer.resize(buffer.size() * 2);
    }
#endif
}

// The portable root this executable lives under, or nullopt for a normal installation. The answer
// cannot change while the process runs, so it is resolved exactly once: every user-state path
// derives from it and they must not disagree with each other.
inline const std::optional<std::filesystem::path>& PortableRootDirectory() {
    static const std::optional<std::filesystem::path> root = []() -> std::optional<std::filesystem::path> {
        const auto executableDirectory = ExecutableDirectory();
        if (!executableDirectory) {
            return std::nullopt;
        }
        std::filesystem::path current = *executableDirectory;
        for (int level = 0; level <= kPortableSearchDepth; ++level) {
            std::error_code ec;
            if (std::filesystem::is_regular_file(current / kPortableMarkerFileName, ec)) {
                return current;
            }
            const auto parent = current.parent_path();
            if (parent.empty() || parent == current) {
                break;
            }
            current = parent;
        }
        return std::nullopt;
    }();
    return root;
}

inline std::filesystem::path ApplicationDataDirectory() {
    // RecompLauncher (https://recomplauncher.com) sets this to the folder it keeps, backs up and moves
    // with the game (recomplauncher.json's {data}). It wins over portable.txt, as that launcher asks.
    // Read as wide text on Windows: the game's folder can hold characters the ANSI codepage lacks.
#ifdef _WIN32
    if (const wchar_t* data = _wgetenv(L"RECOMPLAUNCHER_DATA"); data && *data) {
        return std::filesystem::path(data);
    }
#else
    if (const char* data = std::getenv("RECOMPLAUNCHER_DATA"); data && *data) {
        return std::filesystem::path(data);
    }
#endif
    if (const auto& portableRoot = PortableRootDirectory()) {
        return *portableRoot / kPortableUserDataDirectoryName;
    }
#ifdef _WIN32
    PWSTR rawPath = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &rawPath)) && rawPath) {
        const std::filesystem::path directory = std::filesystem::path(rawPath) / kApplicationDirectoryName;
        CoTaskMemFree(rawPath);
        return directory;
    }
#else
    // XDG Base Directory paths must be absolute. Ignore relative values rather than
    // resolving them against the working directory (which differs between desktop
    // launchers, AppImages and terminal launches).
    if (const char* xdgDataHome = std::getenv("XDG_DATA_HOME"); xdgDataHome && *xdgDataHome) {
        const std::filesystem::path directory(xdgDataHome);
        if (directory.is_absolute()) return directory / kApplicationDirectoryName;
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        const std::filesystem::path directory(home);
        if (directory.is_absolute()) return directory / ".local" / "share" / kApplicationDirectoryName;
    }
#endif
    return std::filesystem::current_path() / kApplicationDirectoryName;
}

inline std::filesystem::path ResolveConfigPath() {
    return ApplicationDataDirectory() / kConfigFileName;
}

inline void EnsureConfigFile() {
    const std::filesystem::path path = ResolveConfigPath();
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec || std::filesystem::exists(path, ec)) {
        return;
    }

    std::ofstream output(path);
    if (!output) {
        return;
    }
#if defined(MKW_RUNTIME_PRODUCT_NSMBW)
    output << "# NSMBWCompiled user configuration\n"
              "# Set paths.dvd_root to an extracted New Super Mario Bros. Wii disc folder (sys + files).\n\n"
#else
    output << "# WiiCompiled user configuration\n"
              "# Set paths.dvd_root to an extracted Mario Kart Wii DATA directory.\n\n"
#endif
              "[video]\n"
              "widescreen = true\n"
              "resolution_multiplier = 1.0\n"
              "# 0 off, 120, 180, 240, or 1 = match the display's refresh rate.\n"
              "frame_interpolation_fps = 0\n"
              "display_mode = \"windowed\"\n"
              "graphics_api = \"auto\"\n"
              "skip_unready_pipelines = true\n"
              "disable_copy_filter = true\n"
              "show_fps = true\n"
              "# Dolphin-style custom textures. When enabled, the renderer indexes\n"
              "# texture_replacements/ next to this file at startup and substitutes\n"
              "# any tex1_<W>x<H>_<hash>[_<tlut hash>]_<format>.dds or .png it finds\n"
              "# there for the matching game texture. texture_dumps writes every\n"
              "# unmatched texture to Cache/texture_dumps under the name a\n"
              "# replacement would need. Both are read once, at startup.\n"
              "texture_replacements = false\n"
              "texture_dumps = false\n\n"
              "[audio]\n"
              "volume = 1.0\n"
              "music_volume = 1.0\n"
              "sound_effects_volume = 1.0\n"
              "ui_volume = 1.0\n"
              "voices_volume = 1.0\n"
              "muted = false\n"
              "attenuate_music_when_media_plays = false\n"
              "# Runs the AX/DSP voice mix on its own thread, joined before the\n"
              "# guest can observe it. Set to false to mix inline on the guest\n"
              "# thread exactly as the runtime did before.\n"
              "mix_worker = true\n\n"
              "[network]\n"
              "enabled = true\n\n"
              "[paths]\n"
#if defined(MKW_RUNTIME_PRODUCT_NSMBW)
              "# dvd_root = 'D:\\NSMBW-Disc'\n";
#else
              "# dvd_root = \"D:\\\\MarioKartWii\\\\DATA\"\n"
              "# nand_root = \"D:\\\\WiiNand\"\n"
              "# retro_rewind_root = \"D:\\\\RetroRewind\\\\RetroRewind6\"\n"
              "# overlay_roots = [\"D:\\\\RetroRewind\"]\n";
#endif
}

template <typename T>
inline std::optional<T> FindConfigValue(
    const toml::value& document, std::string_view section, std::string_view key) {
    try {
        return toml::find<T>(document, std::string(section), std::string(key));
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

inline std::optional<uint32_t> FindConfigUint(
    const toml::value& document, std::string_view section, std::string_view key) {
    const auto value = FindConfigValue<int64_t>(document, section, key);
    if (!value || *value < 0 || static_cast<uint64_t>(*value) > UINT32_MAX) {
        return std::nullopt;
    }
    return static_cast<uint32_t>(*value);
}

inline std::optional<int32_t> FindConfigInt(
    const toml::value& document, std::string_view section, std::string_view key) {
    const auto value = FindConfigValue<int64_t>(document, section, key);
    if (!value || *value < INT32_MIN || *value > INT32_MAX) {
        return std::nullopt;
    }
    return static_cast<int32_t>(*value);
}

inline std::optional<float> FindConfigFloat(
    const toml::value& document, std::string_view section, std::string_view key) {
    std::optional<double> value = FindConfigValue<double>(document, section, key);
    if (!value) {
        if (const auto integer = FindConfigValue<int64_t>(document, section, key)) {
            value = static_cast<double>(*integer);
        }
    }
    if (!value || !std::isfinite(*value) ||
        *value < -static_cast<double>(std::numeric_limits<float>::max()) ||
        *value > static_cast<double>(std::numeric_limits<float>::max())) {
        return std::nullopt;
    }
    return static_cast<float>(*value);
}

inline void AppendOverlayRoots(RuntimeUserConfig& config, const std::string& roots) {
    size_t begin = 0;
    while (begin < roots.size()) {
        const size_t end = roots.find(';', begin);
        std::string root = Trim(std::string_view(roots).substr(begin, end - begin));
        if (!root.empty()) {
            config.overlayRoots.push_back(std::move(root));
        }
        if (end == std::string::npos) {
            break;
        }
        begin = end + 1;
    }
}

inline RuntimeUserConfig ParseConfigDocument(const toml::value& document) {
    RuntimeUserConfig config;

    static constexpr std::array<std::string_view, 12> buttonKeys = {
        "a", "b", "x", "y", "start", "z", "l", "r", "up", "down", "left", "right",
    };
    for (size_t index = 0; index < buttonKeys.size(); ++index) {
        config.controllerButtons[index] =
            FindConfigValue<std::string>(document, "controller", buttonKeys[index]);
    }
#ifdef _WIN32
    for (size_t index = 0; index < config.gameCubeAdapterPorts.size(); ++index) {
        const std::string key = "adapter_port_" + std::to_string(index + 1);
        if (auto value = FindConfigUint(document, "controller", key); value && *value <= 4) {
            config.gameCubeAdapterPorts[index] = *value;
        }
    }
#endif

    config.widescreen = FindConfigValue<bool>(document, "video", "widescreen");
    config.aspectRatio = FindConfigValue<std::string>(document, "video", "aspect_ratio");
    config.windowPosX = FindConfigInt(document, "video", "window_x");
    config.windowPosY = FindConfigInt(document, "video", "window_y");
    if (auto value = FindConfigUint(document, "video", "window_width"); value && *value != 0) {
        config.windowWidth = *value;
    }
    if (auto value = FindConfigUint(document, "video", "window_height"); value && *value != 0) {
        config.windowHeight = *value;
    }
    if (auto value = FindConfigFloat(document, "video", "resolution_multiplier");
        value && IsSupportedResolutionMultiplier(*value)) {
        config.resolutionMultiplier = *value;
    }
    if (auto value = FindConfigValue<std::string>(document, "video", "graphics_api")) {
        if (IsSupportedGraphicsApi(*value)) {
            config.graphicsApi = *value;
        } else {
            std::cerr << "[runtime] Unknown video.graphics_api=\"" << *value
                      << "\", using the automatic backend" << std::endl;
        }
    }
    if (auto value = FindConfigValue<std::string>(document, "video", "display_mode");
        value && IsSupportedDisplayMode(*value)) {
        config.displayMode = *value;
    }
    if (auto value = FindConfigUint(document, "video", "frame_interpolation_fps")) {
        if (IsSupportedFrameInterpolationFps(*value)) {
            config.frameInterpolationFps = *value;
        }
    }
    config.skipUnreadyPipelines = FindConfigValue<bool>(document, "video", "skip_unready_pipelines");
    config.disableCopyFilter = FindConfigValue<bool>(document, "video", "disable_copy_filter");
    config.showFps = FindConfigValue<bool>(document, "video", "show_fps");
    config.buttonIcons = FindConfigValue<std::string>(document, "controller", "button_icons");
    config.textureReplacements = FindConfigValue<bool>(document, "video", "texture_replacements");
    config.textureFilter = FindConfigValue<std::string>(document, "video", "texture_filter");
    config.antiAliasing = FindConfigUint(document, "video", "anti_aliasing");
    config.textureDumps = FindConfigValue<bool>(document, "video", "texture_dumps");

    auto readVolume = [&](std::string_view key) -> std::optional<float> {
        auto value = FindConfigFloat(document, "audio", key);
        return value && *value >= 0.0f && *value <= 1.0f ? value : std::nullopt;
    };
    config.audioVolume = readVolume("volume");
    config.audioMusicVolume = readVolume("music_volume");
    config.audioSoundEffectsVolume = readVolume("sound_effects_volume");
    config.audioUiVolume = readVolume("ui_volume");
    config.audioVoicesVolume = readVolume("voices_volume");
    config.audioMuted = FindConfigValue<bool>(document, "audio", "muted");
    config.audioMixWorker = FindConfigValue<bool>(document, "audio", "mix_worker");
    config.powerUpFreeze = FindConfigValue<bool>(document, "gameplay", "power_up_freeze");
    config.infiniteLives = FindConfigValue<bool>(document, "gameplay", "infinite_lives");
    config.deathCounter = FindConfigValue<bool>(document, "gameplay", "death_counter");
    config.deathCounterAllLevels = FindConfigValue<bool>(document, "gameplay", "death_counter_all_levels");
    config.mapCourseDeaths = FindConfigValue<bool>(document, "gameplay", "map_course_deaths");
    config.mapBestTime = FindConfigValue<bool>(document, "gameplay", "map_best_time");
    config.playerCollision = FindConfigValue<bool>(document, "gameplay", "player_collision");
    config.levelTimer = FindConfigValue<bool>(document, "gameplay", "level_timer");
    config.unlimitedTime = FindConfigValue<bool>(document, "gameplay", "unlimited_time");
    config.hudCoins = FindConfigValue<bool>(document, "gameplay", "hud_coins");
    config.hudStarCoins = FindConfigValue<bool>(document, "gameplay", "hud_star_coins");
    config.hudScore = FindConfigValue<bool>(document, "gameplay", "hud_score");
    config.language = FindConfigValue<std::string>(document, "game", "language");
    config.titleBiome = FindConfigValue<std::string>(document, "game", "title_biome");
    config.attenuateMusicWhenMediaPlays =
        FindConfigValue<bool>(document, "audio", "attenuate_music_when_media_plays");
    config.networkEnabled = FindConfigValue<bool>(document, "network", "enabled");

    config.nandRoot = FindConfigValue<std::string>(document, "paths", "nand_root");
    config.dvdRoot = FindConfigValue<std::string>(document, "paths", "dvd_root");
    config.retroRewindRoot = FindConfigValue<std::string>(document, "paths", "retro_rewind_root");
    if (auto roots = FindConfigValue<std::vector<std::string>>(document, "paths", "overlay_roots")) {
        for (auto& root : *roots) {
            root = Trim(root);
            if (!root.empty()) {
                config.overlayRoots.push_back(std::move(root));
            }
        }
    } else if (auto roots = FindConfigValue<std::string>(document, "paths", "overlay_roots")) {
        AppendOverlayRoots(config, *roots);
    }

    return config;
}

inline RuntimeUserConfig ParseConfig(std::istream& input, std::string sourceName = "Config.toml") {
    try {
        return ParseConfigDocument(toml::parse(input, std::move(sourceName)));
    } catch (const std::exception& exception) {
        std::cerr << "[runtime-config] Invalid TOML; using built-in defaults: "
                  << exception.what() << std::endl;
        return {};
    }
}

// The TOML parser's message when Config.toml exists but cannot be parsed; nothing when it parses
// (or does not exist). ParseConfig only logs this and falls back to defaults, which a player
// never sees: a `dvd_root = "C:\Games"` typo ("\G" is an escape in a double-quoted string) reset
// every setting on every launch, and the F10 menu's line-by-line writes kept the broken line.
// The launcher calls this before anything reads the file (nsmbw_launcher_setup.cpp).
inline std::optional<std::string> ConfigParseError() {
    std::ifstream file(ResolveConfigPath(), std::ios::binary);
    if (!file) {
        return std::nullopt;
    }
    try {
        (void)toml::parse(file, PathToUtf8(ResolveConfigPath()));
    } catch (const std::exception& exception) {
        return std::string(exception.what());
    }
    return std::nullopt;
}

inline RuntimeUserConfig LoadConfigFile() {
    EnsureConfigFile();
    std::ifstream file(ResolveConfigPath(), std::ios::binary);
    return file ? ParseConfig(file, PathToUtf8(ResolveConfigPath())) : RuntimeUserConfig{};
}

inline const RuntimeUserConfig& Get() {
    static RuntimeUserConfig config = LoadConfigFile();
    return config;
}

inline RuntimeUserConfig& Mutable() {
    return const_cast<RuntimeUserConfig&>(Get());
}

inline constexpr std::array<std::string_view, 12> kControllerButtonKeys = {
    "a", "b", "x", "y", "start", "z", "l", "r", "up", "down", "left", "right",
};

inline const std::optional<std::string>& ControllerButton(size_t index) {
    static const std::optional<std::string> empty;
    return index < Get().controllerButtons.size() ? Get().controllerButtons[index] : empty;
}

// Update one TOML value without discarding comments, unrelated settings, or
// user-specific paths. This is used by the in-game F10 settings bar.
inline bool WriteSetting(std::string_view section, std::string_view key, std::string_view value) {
    const auto path = ResolveConfigPath();
    std::ifstream input(path);
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(std::move(line));
    }

    const std::string normalizedSection = Trim(section);
    const std::string normalizedKey = Trim(key);
    size_t sectionStart = lines.size();
    size_t sectionEnd = lines.size();
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string trimmed = Trim(RemoveComment(lines[i]));
        if (trimmed.size() >= 2 && trimmed.front() == '[' && trimmed.back() == ']') {
            const std::string found = Trim(std::string_view(trimmed).substr(1, trimmed.size() - 2));
            if (sectionStart != lines.size()) {
                sectionEnd = i;
                break;
            }
            if (found == normalizedSection) {
                sectionStart = i;
            }
        }
    }

    const std::string replacement = normalizedKey + " = " + std::string(value);
    if (sectionStart == lines.size()) {
        if (!lines.empty() && !lines.back().empty()) {
            lines.emplace_back();
        }
        lines.emplace_back("[" + normalizedSection + "]");
        lines.push_back(replacement);
    } else {
        bool replaced = false;
        for (size_t i = sectionStart + 1; i < sectionEnd; ++i) {
            const std::string uncommented = Trim(RemoveComment(lines[i]));
            const size_t equals = uncommented.find('=');
            if (equals != std::string::npos && Trim(std::string_view(uncommented).substr(0, equals)) == normalizedKey) {
                lines[i] = replacement;
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            // Append after the section's last real line rather than after the blank line that
            // separates it from the next header: this file is edited by hand and by the host
            // installer as well, and a key parked below the separator reads as if it belonged to
            // the next section. The host writer (Launcher/WiiCompiled.Setup/RuntimeConfiguration.cs)
            // applies exactly this rule.
            size_t insertAt = sectionEnd;
            while (insertAt > sectionStart + 1 && Trim(lines[insertAt - 1]).empty()) {
                --insertAt;
            }
            lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(insertAt), replacement);
        }
    }

    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::ofstream output(path, std::ios::trunc);
    if (!output) {
        std::cerr << "[runtime-config] Unable to write " << PathToUtf8(path) << std::endl;
        return false;
    }
    for (const auto& outputLine : lines) {
        output << outputLine << '\n';
    }
    return static_cast<bool>(output);
}

inline std::string FormatString(std::string_view value) {
    return toml::format(toml::value(std::string(value)));
}

inline bool SetResolutionMultiplier(float value) {
    Mutable().resolutionMultiplier = value;
    std::ostringstream formatted;
    formatted << value;
    return WriteSetting("video", "resolution_multiplier", formatted.str());
}

inline bool SetWindowSize(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0) {
        return false;
    }
    Mutable().windowWidth = width;
    Mutable().windowHeight = height;
    const bool wroteWidth = WriteSetting("video", "window_width", std::to_string(width));
    const bool wroteHeight = WriteSetting("video", "window_height", std::to_string(height));
    return wroteWidth && wroteHeight;
}

inline bool SetWindowPosition(int32_t x, int32_t y) {
    Mutable().windowPosX = x;
    Mutable().windowPosY = y;
    const bool wroteX = WriteSetting("video", "window_x", std::to_string(x));
    const bool wroteY = WriteSetting("video", "window_y", std::to_string(y));
    return wroteX && wroteY;
}

inline bool SetFrameInterpolationFps(uint32_t value) {
    if (!IsSupportedFrameInterpolationFps(value)) {
        return false;
    }
    Mutable().frameInterpolationFps = value;
    return WriteSetting("video", "frame_interpolation_fps", std::to_string(value));
}

inline bool SetDisplayMode(std::string value) {
    if (!IsSupportedDisplayMode(value)) {
        return false;
    }
    Mutable().displayMode = value;
    return WriteSetting("video", "display_mode", FormatString(value));
}

inline bool SetSkipUnreadyPipelines(bool value) {
    Mutable().skipUnreadyPipelines = value;
    return WriteSetting("video", "skip_unready_pipelines", value ? "true" : "false");
}

inline bool SetDisableCopyFilter(bool value) {
    Mutable().disableCopyFilter = value;
    return WriteSetting("video", "disable_copy_filter", value ? "true" : "false");
}

inline bool SetTextureReplacements(bool value) {
    Mutable().textureReplacements = value;
    return WriteSetting("video", "texture_replacements", value ? "true" : "false");
}

inline constexpr const char* kTextureFilterNames[] = {"original", "smooth", "upscaled"};
inline bool SetTextureFilter(int mode) {
    const char* name = kTextureFilterNames[mode < 0 || mode > 2 ? 0 : mode];
    Mutable().textureFilter = name;
    return WriteSetting("video", "texture_filter", std::string("\"") + name + "\"");
}
inline bool SetAntiAliasing(uint32_t samples) {
    Mutable().antiAliasing = samples;
    return WriteSetting("video", "anti_aliasing", std::to_string(samples));
}

inline bool SetWidescreen(bool value) {
    Mutable().widescreen = value;
    return WriteSetting("video", "widescreen", value ? "true" : "false");
}

// NSMBW's aspect ratio (2026-11-07). The saved text is [video] aspect_ratio ("16:9", "4:3",
// "16:10", "21:9", or any "<w>:<h>"); when it is absent the old `widescreen` flag decides (true =
// 16:9, false = 4:3), so existing config files keep working. NSMBW_ASPECT=<w>:<h> overrides it for
// a test run. "4:3" means the game's own 4:3 mode (a letterboxed 3D view); every other ratio is
// the game's 16:9 mode with its canvas widened or narrowed to that ratio.
struct AspectSetting {
    int num = 16;
    int den = 9;
    bool fourThree = false;
    std::string text = "16:9";
};

inline AspectSetting ParseAspect(const std::string& text) {
    AspectSetting out;
    int a = 0, b = 0;
    if (std::sscanf(text.c_str(), "%d:%d", &a, &b) != 2 || a <= 0 || b <= 0) {
        return out; // unreadable: keep 16:9
    }
    const double ratio = static_cast<double>(a) / b;
    const bool exactFourThree = (a * 3 == b * 4);
    // Wider than 16:9 widens the game's view (ApplyAspectSetting in nsmbw_product.cpp): the level's
    // view width, the 2D layouts' adjust factor, the fades, and the 16:9 canvas, plus aurora's wide
    // viewport squeeze. Checked at 21:9 (2026-11-07): world, HUD, pause menu and wipes keep their
    // shape. Up to 2.40 (a little past 21:9) is allowed; NSMBW_EXPERIMENTAL_ASPECT=1 lifts that to
    // 32:9 for testing, which has not been checked.
    // Narrower than 16:9 other than exactly 4:3 is not supported: shrinking the game's canvas below
    // 832 also shrinks its render viewport (16:10 = canvas 749 gave a viewport 576 wide in a
    // 640-wide frame, picture left-aligned with black on the right; seen 2026-11-07). It would need
    // its own (taller-view) handling, so 16:10 screens use 16:9 with thin bars.
    const double maxRatio = std::getenv("NSMBW_EXPERIMENTAL_ASPECT") != nullptr ? 3.60 : 2.40;
    if (!exactFourThree && (ratio < 16.0 / 9.0 - 0.01 || ratio > maxRatio)) {
        return out;
    }
    out.num = a;
    out.den = b;
    out.text = std::to_string(a) + ":" + std::to_string(b);
    out.fourThree = (a * 3 == b * 4);
    return out;
}

// The saved choice as text (what the F10 menu edits).
inline std::string AspectText() {
    if (const char* env = std::getenv("NSMBW_ASPECT"); env != nullptr && *env != '\0') {
        return env;
    }
    const auto& config = Get();
    if (config.aspectRatio && !config.aspectRatio->empty()) {
        return *config.aspectRatio;
    }
    return config.widescreen.value_or(true) ? "16:9" : "4:3";
}

// The choice this run started with: fixed at the first call (during boot), because the game reads
// the ratio at boot and as it builds objects, so a later change applies after a restart.
inline const AspectSetting& RunningAspect() {
    static const AspectSetting running = ParseAspect(AspectText());
    return running;
}

inline bool SetAspectRatio(const std::string& text) {
    const AspectSetting parsed = ParseAspect(text);
    Mutable().aspectRatio = parsed.text;
    Mutable().widescreen = !parsed.fourThree; // keeps the old flag meaningful for older builds
    const bool wroteAspect = WriteSetting("video", "aspect_ratio", FormatString(parsed.text));
    const bool wroteFlag = WriteSetting("video", "widescreen", parsed.fourThree ? "false" : "true");
    return wroteAspect && wroteFlag;
}

// NSMBW's language (2026-11-24). A real Wii keeps the language in SYSCONF (IPL.LNG) and the game
// asks the SDK's SCGetLanguage; this runtime has no SYSCONF (the SC buffer is never filled, see
// projects/nsmbw/native/nsmbw_sc_deferred_write_sync.cpp), so the lookup failed and the game fell
// back to English whatever the disc held. SCGetLanguage_HLE (runtime/src/hle/sc.cpp) now answers
// from here instead. The saved text is [game] language: "en", "fr", "de", "es", "it" (also the
// English names and locale tags such as "fr-FR") or "auto" (the Windows display language).
// NSMBW_LANGUAGE=<text> overrides it for a test run.
// The codes are the SDK's SCLanguage values. Which of them can be played depends on the disc: the
// game's language folders (EngEU, FraEU, ... or EngUS, FraUS, SpaUS) are looked up in the extracted
// disc, see DiscLanguages() below, and a choice the disc does not have falls back to English.
inline constexpr uint8_t kLanguageJapanese = 0;
inline constexpr uint8_t kLanguageUnknown = 255;
inline constexpr uint8_t kLanguageEnglish = 1;
inline constexpr uint8_t kLanguageGerman = 2;
inline constexpr uint8_t kLanguageFrench = 3;
inline constexpr uint8_t kLanguageSpanish = 4;
inline constexpr uint8_t kLanguageItalian = 5;
inline constexpr uint8_t kLanguageTraditionalChinese = 8; // Wii SDK SCLanguage
inline constexpr uint8_t kLanguageKorean = 9; // original Korean SDK language selector

// The English name (what the F10 menu shows) and the Config.toml spelling of a language code.
inline const char* LanguageName(uint8_t code) {
    switch (code) {
    case kLanguageJapanese: return "Japanese";
    case kLanguageGerman: return "German";
    case kLanguageFrench: return "French";
    case kLanguageSpanish: return "Spanish";
    case kLanguageItalian: return "Italian";
    case kLanguageTraditionalChinese: return "Traditional Chinese";
    case kLanguageKorean: return "Korean";
    default: return "English";
    }
}
inline const char* LanguageTag(uint8_t code) {
    switch (code) {
    case kLanguageJapanese: return "ja";
    case kLanguageGerman: return "de";
    case kLanguageFrench: return "fr";
    case kLanguageSpanish: return "es";
    case kLanguageItalian: return "it";
    case kLanguageTraditionalChinese: return "zh-TW";
    case kLanguageKorean: return "ko";
    default: return "en";
    }
}

inline std::string LowerTrim(std::string_view text) {
    std::string word = Trim(text);
    for (char& c : word) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return word;
}

inline bool IsAutoLanguage(std::string_view text) {
    return LowerTrim(text) == "auto";
}

// kLanguageUnknown when `text` names no supported language. Only the part before '-', '_' or '.' counts, so
// "fr-FR", "fr_CA.UTF-8" and "French" all work.
inline uint8_t ParseLanguageCode(std::string_view text) {
    std::string word = LowerTrim(text);
    const size_t cut = word.find_first_of("-_.");
    if (cut != std::string::npos) {
        word.resize(cut);
    }
    struct Name { const char* text; uint8_t code; };
    static constexpr Name kNames[] = {
        {"ja", kLanguageJapanese}, {"jpn", kLanguageJapanese}, {"japanese", kLanguageJapanese},
        {"en", kLanguageEnglish}, {"eng", kLanguageEnglish}, {"english", kLanguageEnglish},
        {"de", kLanguageGerman}, {"deu", kLanguageGerman}, {"ger", kLanguageGerman},
        {"german", kLanguageGerman}, {"deutsch", kLanguageGerman},
        {"fr", kLanguageFrench}, {"fra", kLanguageFrench}, {"fre", kLanguageFrench},
        {"french", kLanguageFrench}, {"francais", kLanguageFrench},
        {"es", kLanguageSpanish}, {"spa", kLanguageSpanish}, {"spanish", kLanguageSpanish},
        {"espanol", kLanguageSpanish},
        {"it", kLanguageItalian}, {"ita", kLanguageItalian}, {"italian", kLanguageItalian},
        {"italiano", kLanguageItalian},
        {"zh", kLanguageTraditionalChinese}, {"traditional chinese", kLanguageTraditionalChinese},
        {"ko", kLanguageKorean}, {"kor", kLanguageKorean}, {"korean", kLanguageKorean},
    };
    for (const Name& name : kNames) {
        if (word == name.text) {
            return name.code;
        }
    }
    return kLanguageUnknown;
}

// The language of the operating system's display settings, or English when it is not one the game has.
// Windows: the UI (display) language, not GetUserDefaultLocaleName - that is the regional format
// (dates, numbers), so an English Windows with French formats would have picked French.
inline uint8_t SystemLanguageCode() {
#ifdef _WIN32
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
    if (LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0) > 0) {
        std::string ascii;
        for (const wchar_t* c = name; *c != L'\0' && *c < 128; ++c) {
            ascii.push_back(static_cast<char>(*c));
        }
        if (const uint8_t code = ParseLanguageCode(ascii); code != kLanguageUnknown) {
            return code;
        }
    }
#else
    for (const char* variable : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        if (const char* value = std::getenv(variable); value != nullptr && *value != '\0') {
            if (const uint8_t code = ParseLanguageCode(value); code != kLanguageUnknown) {
                return code;
            }
        }
    }
#endif
    return kLanguageEnglish;
}

// The saved choice as text (what the F10 menu shows and edits); "en" when nothing is saved.
// Not NSMBW_LANGUAGE: with the test override set, the menu showed the override and a press
// seemed to do nothing although it was saved (2026-11-25).
inline std::string SavedLanguageText() {
    const auto& config = Get();
    if (config.language && !Trim(*config.language).empty()) {
        return Trim(*config.language);
    }
    return "en";
}

// The language this run plays in: NSMBW_LANGUAGE=<text> (test runs) or the saved choice.
inline std::string LanguageText() {
    if (const char* env = std::getenv("NSMBW_LANGUAGE"); env != nullptr && *env != '\0') {
        return env;
    }
    return SavedLanguageText();
}

inline bool SetLanguage(const std::string& text) {
    const std::string word = LowerTrim(text);
    if (word != "auto" && ParseLanguageCode(word) == kLanguageUnknown) {
        return false;
    }
    Mutable().language = word;
    return WriteSetting("game", "language", FormatString(word));
}

inline bool SetShowFps(bool value) {
    Mutable().showFps = value;
    return WriteSetting("video", "show_fps", value ? "true" : "false");
}

inline bool SetButtonIcons(std::string value) {
    Mutable().buttonIcons = value;
    return WriteSetting("controller", "button_icons", FormatString(value));
}

inline bool SetControllerButton(size_t index, std::string value) {
    if (index >= kControllerButtonKeys.size()) {
        return false;
    }
    Mutable().controllerButtons[index] = value;
    return WriteSetting("controller", kControllerButtonKeys[index], FormatString(value));
}

#ifdef _WIN32
inline int GameCubeAdapterPort(size_t gamePort) {
    if (gamePort >= Get().gameCubeAdapterPorts.size()) return -1;
    const uint32_t physicalPort = Get().gameCubeAdapterPorts[gamePort];
    return physicalPort >= 1 && physicalPort <= 4 ? static_cast<int>(physicalPort - 1) : -1;
}

inline bool SetGameCubeAdapterPort(size_t gamePort, int physicalPort) {
    if (gamePort >= Mutable().gameCubeAdapterPorts.size() || physicalPort < -1 || physicalPort >= 4) return false;
    const uint32_t storedPort = physicalPort < 0 ? 0u : static_cast<uint32_t>(physicalPort + 1);
    Mutable().gameCubeAdapterPorts[gamePort] = storedPort;
    return WriteSetting("controller", "adapter_port_" + std::to_string(gamePort + 1), std::to_string(storedPort));
}
#endif

inline bool SetAudioVolume(float value) {
    value = std::clamp(value, 0.0f, 1.0f);
    Mutable().audioVolume = value;
    std::ostringstream formatted;
    formatted << value;
    return WriteSetting("audio", "volume", formatted.str());
}

inline bool SetMusicVolume(float value) {
    value = std::clamp(value, 0.0f, 1.0f);
    Mutable().audioMusicVolume = value;
    std::ostringstream formatted;
    formatted << value;
    return WriteSetting("audio", "music_volume", formatted.str());
}

inline bool SetSoundEffectsVolume(float value) {
    value = std::clamp(value, 0.0f, 1.0f);
    Mutable().audioSoundEffectsVolume = value;
    std::ostringstream formatted;
    formatted << value;
    return WriteSetting("audio", "sound_effects_volume", formatted.str());
}

inline bool SetUiVolume(float value) {
    value = std::clamp(value, 0.0f, 1.0f);
    Mutable().audioUiVolume = value;
    std::ostringstream formatted;
    formatted << value;
    return WriteSetting("audio", "ui_volume", formatted.str());
}

inline bool SetVoicesVolume(float value) {
    value = std::clamp(value, 0.0f, 1.0f);
    Mutable().audioVoicesVolume = value;
    std::ostringstream formatted;
    formatted << value;
    return WriteSetting("audio", "voices_volume", formatted.str());
}

inline bool SetAudioMuted(bool value) {
    Mutable().audioMuted = value;
    return WriteSetting("audio", "muted", value ? "true" : "false");
}

inline bool SetAudioMixWorker(bool value) {
    Mutable().audioMixWorker = value;
    return WriteSetting("audio", "mix_worker", value ? "true" : "false");
}

inline bool SetPowerUpFreeze(bool value) {
    Mutable().powerUpFreeze = value;
    return WriteSetting("gameplay", "power_up_freeze", value ? "true" : "false");
}

inline bool SetInfiniteLives(bool value) {
    Mutable().infiniteLives = value;
    return WriteSetting("gameplay", "infinite_lives", value ? "true" : "false");
}

inline bool SetDeathCounter(bool value) {
    Mutable().deathCounter = value;
    return WriteSetting("gameplay", "death_counter", value ? "true" : "false");
}

inline bool SetMapCourseDeaths(bool value) {
    Mutable().mapCourseDeaths = value;
    return WriteSetting("gameplay", "map_course_deaths", value ? "true" : "false");
}

inline bool SetMapBestTime(bool value) {
    Mutable().mapBestTime = value;
    return WriteSetting("gameplay", "map_best_time", value ? "true" : "false");
}

inline bool SetDeathCounterAllLevels(bool value) {
    Mutable().deathCounterAllLevels = value;
    return WriteSetting("gameplay", "death_counter_all_levels", value ? "true" : "false");
}

inline bool SetPlayerCollision(bool value) {
    Mutable().playerCollision = value;
    return WriteSetting("gameplay", "player_collision", value ? "true" : "false");
}

inline bool SetLevelTimer(bool value) {
    Mutable().levelTimer = value;
    return WriteSetting("gameplay", "level_timer", value ? "true" : "false");
}

inline bool SetUnlimitedTime(bool value) {
    Mutable().unlimitedTime = value;
    return WriteSetting("gameplay", "unlimited_time", value ? "true" : "false");
}

inline bool SetHudCoins(bool value) {
    Mutable().hudCoins = value;
    return WriteSetting("gameplay", "hud_coins", value ? "true" : "false");
}

inline bool SetHudStarCoins(bool value) {
    Mutable().hudStarCoins = value;
    return WriteSetting("gameplay", "hud_star_coins", value ? "true" : "false");
}

inline bool SetHudScore(bool value) {
    Mutable().hudScore = value;
    return WriteSetting("gameplay", "hud_score", value ? "true" : "false");
}

inline bool SetAttenuateMusicWhenMediaPlays(bool value) {
    Mutable().attenuateMusicWhenMediaPlays = value;
    return WriteSetting("audio", "attenuate_music_when_media_plays", value ? "true" : "false");
}

inline bool WidescreenEnabled(bool fallback = false) {
    return Get().widescreen.value_or(fallback);
}

inline bool WindowPosition(int32_t& x, int32_t& y) {
    if (!Get().windowPosX || !Get().windowPosY) {
        return false;
    }
    x = *Get().windowPosX;
    y = *Get().windowPosY;
    return true;
}

inline uint32_t WindowWidth(uint32_t fallback) {
    return Get().windowWidth.value_or(fallback);
}

inline uint32_t WindowHeight(uint32_t fallback) {
    return Get().windowHeight.value_or(fallback);
}

inline float ResolutionMultiplier(float fallback = 1.0f) {
    return std::max(0.0f, Get().resolutionMultiplier.value_or(fallback));
}

inline float AudioVolume(float fallback = 1.0f) {
    return std::clamp(Get().audioVolume.value_or(fallback), 0.0f, 1.0f);
}

inline float MusicVolume(float fallback = 1.0f) {
    return std::clamp(Get().audioMusicVolume.value_or(fallback), 0.0f, 1.0f);
}

inline float SoundEffectsVolume(float fallback = 1.0f) {
    return std::clamp(Get().audioSoundEffectsVolume.value_or(fallback), 0.0f, 1.0f);
}

inline float UiVolume(float fallback = 1.0f) {
    return std::clamp(Get().audioUiVolume.value_or(fallback), 0.0f, 1.0f);
}

inline float VoicesVolume(float fallback = 1.0f) {
    return std::clamp(Get().audioVoicesVolume.value_or(fallback), 0.0f, 1.0f);
}

inline bool AudioMuted(bool fallback = false) {
    return Get().audioMuted.value_or(fallback);
}

// Off-thread AX/DSP mix. Default on; false restores the fully synchronous mix.
inline bool AudioMixWorkerEnabled(bool fallback = true) {
    return Get().audioMixWorker.value_or(fallback);
}

// Default on: the game's own behaviour.
inline std::string TitleBiome(const std::string& fallback = "random") { // default since 2026-11-29
    return Get().titleBiome.value_or(fallback);
}
inline bool SetTitleBiome(const std::string& value) {
    Mutable().titleBiome = value;
    return WriteSetting("game", "title_biome", FormatString(value));
}

inline bool PowerUpFreeze(bool fallback = true) {
    return Get().powerUpFreeze.value_or(fallback);
}

inline bool InfiniteLives(bool fallback = false) {
    return Get().infiniteLives.value_or(fallback);
}

inline bool DeathCounter(bool fallback = false) {
    return Get().deathCounter.value_or(fallback);
}

inline bool MapCourseDeaths(bool fallback = false) {
    return Get().mapCourseDeaths.value_or(fallback);
}

inline bool MapBestTime(bool fallback = false) {
    return Get().mapBestTime.value_or(fallback);
}

inline bool DeathCounterAllLevels(bool fallback = false) {
    return Get().deathCounterAllLevels.value_or(fallback);
}

inline bool PlayerCollision(bool fallback = true) {
    return Get().playerCollision.value_or(fallback);
}

inline bool LevelTimer(bool fallback = false) {
    return Get().levelTimer.value_or(fallback);
}

inline bool UnlimitedTime(bool fallback = false) {
    return Get().unlimitedTime.value_or(fallback);
}

inline bool HudCoins(bool fallback = true) {
    return Get().hudCoins.value_or(fallback);
}

inline bool HudStarCoins(bool fallback = true) {
    return Get().hudStarCoins.value_or(fallback);
}

inline bool HudScore(bool fallback = true) {
    return Get().hudScore.value_or(fallback);
}

inline bool AttenuateMusicWhenMediaPlays(bool fallback = false) {
    return Get().attenuateMusicWhenMediaPlays.value_or(fallback);
}

inline uint32_t FrameInterpolationFps(uint32_t fallback = 0) {
    return Get().frameInterpolationFps.value_or(fallback);
}

inline bool SkipUnreadyPipelines(bool fallback = true) {
    return Get().skipUnreadyPipelines.value_or(fallback);
}

inline bool DisableCopyFilter(bool fallback = true) {
    return Get().disableCopyFilter.value_or(fallback);
}

inline std::string ButtonIcons(std::string fallback = "auto") {
    return Get().buttonIcons.value_or(std::move(fallback));
}

inline bool ShowFps(bool fallback = true) {
    return Get().showFps.value_or(fallback);
}

// 0 original, 1 smooth, 2 upscaled (aurora_set_texture_mode). NSMBW_TEXTURE_FILTER=<0..2> overrides.
inline int TextureFilter() {
    if (const char* env = std::getenv("NSMBW_TEXTURE_FILTER")) return std::atoi(env);
    const std::string name = Get().textureFilter.value_or("original");
    return name == "upscaled" ? 2 : name == "smooth" ? 1 : 0;
}
// MSAA samples, 1 = off. Only 4 is offered: WebGPU guarantees no other count. NSMBW_MSAA overrides.
inline uint32_t AntiAliasing() {
    const char* env = std::getenv("NSMBW_MSAA");
    return (env ? uint32_t(std::atoi(env)) : Get().antiAliasing.value_or(0)) == 4 ? 4 : 1;
}

inline bool TextureReplacements(bool fallback = false) {
    return Get().textureReplacements.value_or(fallback);
}

// Dumping only produces the names a replacement would need, so main.cpp
// gates it on TextureReplacements() as well.
inline bool TextureDumps(bool fallback = false) {
    return Get().textureDumps.value_or(fallback);
}

inline std::string GraphicsApi(std::string fallback = "auto") {
    return Get().graphicsApi.value_or(std::move(fallback));
}

inline std::string DisplayMode(std::string fallback = "windowed") {
    return Get().displayMode.value_or(std::move(fallback));
}

inline bool NetworkEnabled(bool fallback = true) {
    return Get().networkEnabled.value_or(fallback);
}

inline std::string NandRoot(std::string fallback = "") {
    return Get().nandRoot.value_or(std::move(fallback));
}

inline std::string DvdRoot(std::string fallback = "") {
    return Get().dvdRoot.value_or(std::move(fallback));
}

// The one resolver for configured paths. A relative value means the same thing
// everywhere it can be configured: relative to the config file that named it,
// never to the process working directory (docs/WHEELWIZARD_CONTRACT.md).
inline std::filesystem::path ResolveRelativeTo(const std::filesystem::path& base,
                                               const std::string& value) {
    std::filesystem::path path = PathFromUtf8(value);
    if (path.is_relative()) {
        path = base / path;
    }
    return path.lexically_normal();
}

inline std::filesystem::path ResolveRelativeToConfig(const std::string& value) {
    return ResolveRelativeTo(ResolveConfigPath().parent_path(), value);
}

// The extracted DATA directory. Empty when nothing is configured.
inline std::filesystem::path ResolvedDvdRoot() {
    const std::string configured = DvdRoot();
    return configured.empty() ? std::filesystem::path{} : ResolveRelativeToConfig(configured);
}

// The languages the disc can play, found by looking for the game's own language folders in the
// extracted disc (the launcher extracts an .rvz/.iso/.wbfs into one; Config.toml's dvd_root names it).
// A language counts when `files/<EU|US>/<Eng|Fra|Ger|Spa|Ita><EU|US>/Message/Message.arc` exists:
// the PAL disc has English, French, German, Spanish and Italian (its NedEU folder holds only a
// strap-screen layout, and the game maps Dutch to English), the USA disc English, French and Spanish.
// In menu order (English first); never empty: English when nothing is found (a layout this does
// not know, or no disc configured yet).
inline std::vector<uint8_t> ScanDiscLanguages(const std::filesystem::path& dvdRoot) {
    struct Folder { const char* prefix; uint8_t code; };
    static constexpr Folder kFolders[] = {
        {"Eng", kLanguageEnglish}, {"Fra", kLanguageFrench}, {"Ger", kLanguageGerman},
        {"Spa", kLanguageSpanish}, {"Ita", kLanguageItalian},
    };
    std::vector<uint8_t> found;
    std::error_code ec;
    if (std::filesystem::is_regular_file(dvdRoot / "files/JP/Message/Message.arc", ec))
        found.push_back(kLanguageJapanese);
    if (std::filesystem::is_regular_file(dvdRoot / "files/KR/Message/Message.arc", ec))
        found.push_back(kLanguageKorean);
    if (std::filesystem::is_regular_file(dvdRoot / "files/TW/Message/Message.arc", ec))
        found.push_back(kLanguageTraditionalChinese);
    for (const char* region : {"EU", "US"}) {
        for (const Folder& folder : kFolders) {
            const std::filesystem::path message = dvdRoot / "files" / region /
                (std::string(folder.prefix) + region) / "Message" / "Message.arc";
            if (std::filesystem::is_regular_file(message, ec) &&
                std::find(found.begin(), found.end(), folder.code) == found.end()) {
                found.push_back(folder.code);
            }
        }
    }
    if (found.empty()) {
        found.push_back(kLanguageEnglish);
    }
    return found;
}

// Scanned once, at the first call.
inline const std::vector<uint8_t>& DiscLanguages() {
    static const std::vector<uint8_t> languages = ScanDiscLanguages(ResolvedDvdRoot());
    return languages;
}

inline bool DiscHasLanguage(uint8_t code) {
    const auto& languages = DiscLanguages();
    return std::find(languages.begin(), languages.end(), code) != languages.end();
}

// Text -> SDK language code the disc can play. "auto" follows the system; a language the disc does
// not have, or an unknown word, gives English (or the disc's first language when it has no English).
inline uint8_t ResolveLanguage(std::string_view text) {
    const bool automatic = IsAutoLanguage(text);
    uint8_t code = automatic ? SystemLanguageCode() : ParseLanguageCode(text);
    if (code == kLanguageUnknown) {
        std::cerr << "[runtime] Unknown game.language=\"" << text << "\", using English" << std::endl;
        code = kLanguageEnglish;
    }
    if (!DiscHasLanguage(code)) {
        const uint8_t fallback = DiscHasLanguage(kLanguageEnglish) ? kLanguageEnglish : DiscLanguages().front();
        if (!automatic) {
            std::cerr << "[runtime] game.language=\"" << text << "\" is not on this disc, using "
                      << LanguageName(fallback) << std::endl;
        }
        code = fallback;
    }
    return code;
}

// The language this run started with: fixed at the first call (during boot). The game builds its
// "/EU/<lang>EU/..." paths and loads each language's fonts and layouts as scenes start, so a later
// change would mix two languages; it applies after a restart instead (same rule as RunningAspect).
inline uint8_t RunningLanguage() {
    static const uint8_t running = ResolveLanguage(LanguageText());
    return running;
}

/// The canonical Retro Rewind installation the frontend owns, or "" when none is recorded.
inline std::string RetroRewindRoot(std::string fallback = "") {
    return Get().retroRewindRoot.value_or(std::move(fallback));
}

inline const std::vector<std::string>& OverlayRoots() {
    return Get().overlayRoots;
}

// The launcher's mod menu (nsmbw_launcher_mods.cpp): [paths] overlay_roots as a TOML array, first
// entry highest priority (riivolution.cpp applies them in reverse).
inline bool SetOverlayRoots(std::vector<std::string> roots) {
    std::string value = "[";
    for (size_t i = 0; i < roots.size(); ++i) {
        value += (i ? ", " : "") + FormatString(roots[i]);
    }
    value += "]";
    Mutable().overlayRoots = std::move(roots);
    return WriteSetting("paths", "overlay_roots", value);
}

inline void LogLoadedConfig() {
    static const bool logged = [] {
        const auto& config = Get();
        const auto configPath = ResolveConfigPath();
        std::cout << "[runtime-config] " << PathToUtf8(configPath);
        if (!std::filesystem::exists(configPath)) {
            std::cout << " not found; using built-in defaults";
        } else {
            std::cout << " loaded";
            if (config.widescreen) {
                std::cout << " widescreen=" << (*config.widescreen ? "true" : "false");
            }
            if (config.windowWidth || config.windowHeight) {
                std::cout << " window=" << config.windowWidth.value_or(0) << "x"
                          << config.windowHeight.value_or(0);
            }
            if (config.resolutionMultiplier) {
                std::cout << " resolution_multiplier=" << *config.resolutionMultiplier;
            }
            if (config.dvdRoot) {
                std::cout << " dvd_root=" << *config.dvdRoot;
            }
            if (config.graphicsApi) {
                std::cout << " graphics_api=" << *config.graphicsApi;
            }
            if (config.frameInterpolationFps) {
                std::cout << " frame_interpolation_fps=" << *config.frameInterpolationFps;
            }
            if (config.skipUnreadyPipelines) {
                std::cout << " skip_unready_pipelines=" << (*config.skipUnreadyPipelines ? "true" : "false");
            }
            if (config.disableCopyFilter) {
                std::cout << " disable_copy_filter=" << (*config.disableCopyFilter ? "true" : "false");
            }
            if (config.showFps) {
                std::cout << " show_fps=" << (*config.showFps ? "true" : "false");
            }
            if (config.textureReplacements) {
                std::cout << " texture_replacements=" << (*config.textureReplacements ? "true" : "false");
            }
            if (config.textureDumps) {
                std::cout << " texture_dumps=" << (*config.textureDumps ? "true" : "false");
            }
            if (config.audioVolume) {
                std::cout << " audio_volume=" << *config.audioVolume;
            }
            if (config.audioMuted) {
                std::cout << " audio_muted=" << (*config.audioMuted ? "true" : "false");
            }
            if (config.networkEnabled) {
                std::cout << " network_enabled=" << (*config.networkEnabled ? "true" : "false");
            }
            if (config.nandRoot) {
                std::cout << " nand_root=" << *config.nandRoot;
            }
            if (config.retroRewindRoot) {
                std::cout << " retro_rewind_root=" << *config.retroRewindRoot;
            }
        }
        std::cout << std::endl;
        return true;
    }();
    (void)logged;
}

} // namespace RuntimeConfigFile
