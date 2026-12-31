#include "settings_overlay.h"
#ifdef _WIN32
#include "wup028_adapter.h"
#endif
#include "audio_backend.h"
#include "controller_mapping_wizard.h"
#include "music_attenuation.h"
#include "runtime_config.h"
#include "runtime_log.h"

#include <imgui.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>

#include <array>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#endif

#include <dolphin/pad.h>
#include <dolphin/vi.h>
#include <aurora/aurora.h>
#include <aurora/gfx.h>

void VI_HLE_SetMatchDisplayRate(bool enabled); // hle/vi.cpp

extern "C" int g_gxFrameCount;

// Defined in runtime/src/hle/audio/ax_mix.cpp. That header is private to the HLE
// directory and is not on this target's include path.
namespace AxDspHle {
void SetMixWorkerEnabled(bool enabled);
}

namespace settings_overlay {

// Product hooks (NSMBW: button glyphs), set once at startup.
void (*g_productEventHook)(const AuroraEvent* events) noexcept = nullptr;

void SetProductEventHook(void (*hook)(const AuroraEvent* events) noexcept) noexcept { g_productEventHook = hook; }

void (*g_productControllerMenuHook)() noexcept = nullptr;

void SetProductControllerMenuHook(void (*hook)() noexcept) noexcept { g_productControllerMenuHook = hook; }

namespace {

const char* GraphicsApiDisplayName() {
    switch (aurora_get_backend()) {
    case BACKEND_D3D11: return "Direct3D 11";
    case BACKEND_D3D12: return "Direct3D 12";
    case BACKEND_METAL: return "Metal";
    case BACKEND_VULKAN: return "Vulkan";
    case BACKEND_OPENGL: return "OpenGL";
    case BACKEND_OPENGLES: return "OpenGL ES";
    case BACKEND_WEBGPU: return "WebGPU";
    case BACKEND_NULL: return "Null";
    case BACKEND_AUTO: return "Automatic";
    }
    return "Unknown";
}

bool g_topBarVisible = false;
int g_controllerPort = 0;
float g_resolutionScale = RuntimeConfigFile::ResolutionMultiplier(1.0f);
int g_audioVolumePercent = static_cast<int>(std::lround(RuntimeConfigFile::AudioVolume(1.0f) * 100.0f));
int g_musicVolumePercent = static_cast<int>(std::lround(RuntimeConfigFile::MusicVolume(1.0f) * 100.0f));
int g_soundEffectsVolumePercent =
    static_cast<int>(std::lround(RuntimeConfigFile::SoundEffectsVolume(1.0f) * 100.0f));
int g_uiVolumePercent = static_cast<int>(std::lround(RuntimeConfigFile::UiVolume(1.0f) * 100.0f));
int g_voicesVolumePercent = static_cast<int>(std::lround(RuntimeConfigFile::VoicesVolume(1.0f) * 100.0f));
bool g_audioMuted = RuntimeConfigFile::AudioMuted(false);
bool g_audioMixWorker = RuntimeConfigFile::AudioMixWorkerEnabled(true);
bool g_attenuateMusicWhenMediaPlays = RuntimeConfigFile::AttenuateMusicWhenMediaPlays(false);
int g_frameInterpolationMode = [] {
    switch (RuntimeConfigFile::FrameInterpolationFps(0)) {
    case 120:
        return 1;
    case 180:
        return 2;
    case 240:
        return 3;
    case 1: // kMatchDisplayConfigValue
        return 4;
    default:
        return 0;
    }
}();
int g_displayMode = [] {
    const std::string mode = RuntimeConfigFile::DisplayMode("windowed");
    if (mode == "borderless") {
        return static_cast<int>(AURORA_DISPLAY_MODE_BORDERLESS);
    }
    if (mode == "exclusive") {
        return static_cast<int>(AURORA_DISPLAY_MODE_EXCLUSIVE);
    }
    return static_cast<int>(AURORA_DISPLAY_MODE_WINDOWED);
}();
bool g_skipUnreadyPipelines = RuntimeConfigFile::SkipUnreadyPipelines(true);
bool g_disableCopyFilter = RuntimeConfigFile::DisableCopyFilter(true);
bool g_showFps = RuntimeConfigFile::ShowFps(true);
// Read by the game thread every power change (nsmbw_power_up_freeze.cpp); written by the F10
// menu, which also runs on the game thread (inside the VI retrace), so a plain bool is enough.
bool g_powerUpFreeze = RuntimeConfigFile::PowerUpFreeze(true);
// Read by the game thread at each death (nsmbw_infinite_lives.cpp) and by the overlay draw; written
// by the F10 menu. A torn read is impossible for a bool, and a one-frame-late value is harmless.
std::atomic<bool> g_infiniteLives = RuntimeConfigFile::InfiniteLives(false);
std::atomic<bool> g_deathCounter = RuntimeConfigFile::DeathCounter(false);
std::atomic<bool> g_deathCounterAllLevels = RuntimeConfigFile::DeathCounterAllLevels(false);
std::atomic<bool> g_mapCourseDeaths = RuntimeConfigFile::MapCourseDeaths(false);
std::atomic<bool> g_mapBestTime = RuntimeConfigFile::MapBestTime(false);
// Read by the game thread in every player-player collision (nsmbw_player_collision.cpp).
std::atomic<bool> g_playerCollision = RuntimeConfigFile::PlayerCollision(true);
std::atomic<bool> g_levelTimer = RuntimeConfigFile::LevelTimer(false);
// Read by the game thread every frame in a course (nsmbw_unlimited_time.cpp).
std::atomic<bool> g_unlimitedTime = RuntimeConfigFile::UnlimitedTime(false);
// Read when a course loads, to pick the HUD layout (nsmbw_layout_patch.cpp).
std::atomic<bool> g_hudCoins = RuntimeConfigFile::HudCoins(true);
std::atomic<bool> g_hudStarCoins = RuntimeConfigFile::HudStarCoins(true);
std::atomic<bool> g_hudScore = RuntimeConfigFile::HudScore(true);
bool g_textureReplacements = RuntimeConfigFile::TextureReplacements(false);
std::array<int32_t, PAD_MAX_CONTROLLERS> g_configuredControllerIndices = [] {
    std::array<int32_t, PAD_MAX_CONTROLLERS> indices{};
    indices.fill(std::numeric_limits<int32_t>::min());
    return indices;
}();

struct ControllerButtonItem {
    const char* configKey;
    const char* label;
    PADButton padButton;
};

#if defined(MKW_RUNTIME_PRODUCT_NSMBW)
// NSMBW reads a sideways Wii Remote, not a GameCube pad. The PAD slots below are only an
// intermediate: projects/nsmbw/native/nsmbw_kpad_overrides.cpp (TranslatePadToWpad) turns each one
// into a Wii Remote input, so the menu names the slot after that input. Config keys are unchanged,
// so existing bindings keep their meaning.
constexpr std::array<ControllerButtonItem, PAD_BUTTON_COUNT> kControllerButtons = {{
    {"a", "A (menus)", PAD_BUTTON_A},
    {"b", "B", PAD_BUTTON_B},
    {"x", "1 (run / carry / back)", PAD_BUTTON_X},
    {"y", "2 (jump / confirm)", PAD_BUTTON_Y},
    {"start", "+ (pause)", PAD_BUTTON_START},
    {"z", "- (-)", PAD_TRIGGER_Z},
    {"l", "Shake (spin jump)", PAD_TRIGGER_L},
    {"r", "Shake (spin jump), alt", PAD_TRIGGER_R},
    {"up", "Up", PAD_BUTTON_UP},
    {"down", "Down", PAD_BUTTON_DOWN},
    {"left", "Left", PAD_BUTTON_LEFT},
    {"right", "Right", PAD_BUTTON_RIGHT},
}};
#else
constexpr std::array<ControllerButtonItem, PAD_BUTTON_COUNT> kControllerButtons = {{
    {"a", "A", PAD_BUTTON_A},
    {"b", "B", PAD_BUTTON_B},
    {"x", "X", PAD_BUTTON_X},
    {"y", "Y", PAD_BUTTON_Y},
    {"start", "Start", PAD_BUTTON_START},
    {"z", "Z", PAD_TRIGGER_Z},
    {"l", "L", PAD_TRIGGER_L},
    {"r", "R", PAD_TRIGGER_R},
    {"up", "D-pad Up", PAD_BUTTON_UP},
    {"down", "D-pad Down", PAD_BUTTON_DOWN},
    {"left", "D-pad Left", PAD_BUTTON_LEFT},
    {"right", "D-pad Right", PAD_BUTTON_RIGHT},
}};
#endif

struct NativeButtonItem {
    const char* configName;
    const char* label;
    uint32_t nativeButton;
};

constexpr std::array<NativeButtonItem, SDL_GAMEPAD_BUTTON_COUNT + 1> kNativeButtons = {{
    {"unmapped", "Unmapped / analog trigger", PAD_NATIVE_BUTTON_INVALID},
    {"south", "South (A / Cross)", SDL_GAMEPAD_BUTTON_SOUTH},
    {"east", "East (B / Circle)", SDL_GAMEPAD_BUTTON_EAST},
    {"west", "West (X / Square)", SDL_GAMEPAD_BUTTON_WEST},
    {"north", "North (Y / Triangle)", SDL_GAMEPAD_BUTTON_NORTH},
    {"back", "Back / Select", SDL_GAMEPAD_BUTTON_BACK},
    {"guide", "Guide / Home", SDL_GAMEPAD_BUTTON_GUIDE},
    {"start", "Start / Options", SDL_GAMEPAD_BUTTON_START},
    {"left_stick", "Left stick click", SDL_GAMEPAD_BUTTON_LEFT_STICK},
    {"right_stick", "Right stick click", SDL_GAMEPAD_BUTTON_RIGHT_STICK},
    {"left_shoulder", "Left shoulder", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
    {"right_shoulder", "Right shoulder", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
    {"dpad_up", "D-pad Up", SDL_GAMEPAD_BUTTON_DPAD_UP},
    {"dpad_down", "D-pad Down", SDL_GAMEPAD_BUTTON_DPAD_DOWN},
    {"dpad_left", "D-pad Left", SDL_GAMEPAD_BUTTON_DPAD_LEFT},
    {"dpad_right", "D-pad Right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
    {"misc1", "Misc 1 / Share", SDL_GAMEPAD_BUTTON_MISC1},
    {"right_paddle1", "Right paddle 1", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1},
    {"left_paddle1", "Left paddle 1", SDL_GAMEPAD_BUTTON_LEFT_PADDLE1},
    {"right_paddle2", "Right paddle 2", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2},
    {"left_paddle2", "Left paddle 2", SDL_GAMEPAD_BUTTON_LEFT_PADDLE2},
    {"touchpad", "Touchpad", SDL_GAMEPAD_BUTTON_TOUCHPAD},
    {"misc2", "Misc 2", SDL_GAMEPAD_BUTTON_MISC2},
    {"misc3", "Misc 3 / GC L click", SDL_GAMEPAD_BUTTON_MISC3},
    {"misc4", "Misc 4 / GC R click", SDL_GAMEPAD_BUTTON_MISC4},
    {"misc5", "Misc 5", SDL_GAMEPAD_BUTTON_MISC5},
    {"misc6", "Misc 6", SDL_GAMEPAD_BUTTON_MISC6},
}};

// Classic Controller Pro layout, indexed like kControllerButtons: the SNES-style
// diamond (A right, B bottom, X top, Y left) with digital bumpers driving the GC
// triggers and Z on Back/Select (the same home the NSO GC default gives it).
constexpr std::array<const char*, PAD_BUTTON_COUNT> kClassicProPreset = {
    "east",           // A
    "south",          // B
    "north",          // X
    "west",           // Y
    "start",          // Start
    "back",           // Z
    "left_shoulder",  // L
    "right_shoulder", // R
    "dpad_up", "dpad_down", "dpad_left", "dpad_right",
};

struct ResolutionItem {
    const char* label;
    float scale;
};

using Clock = std::chrono::steady_clock;

constexpr auto kCursorAutoHideDelay = std::chrono::seconds(3);
Clock::time_point g_lastMouseActivity{Clock::now()};
bool g_cursorHidden = false;

constexpr std::array<std::string_view, 3> kDisplayModeConfigNames = {
    "windowed", "borderless", "exclusive",
};

uint64_t g_presentedFrame = 0;
std::atomic_bool g_strapInputAccepted = false;
std::atomic_uint64_t g_startupDismissFrame = UINT64_MAX;
// Set by settings_overlay::DisableStartupScreen() for products (currently NSMBW) whose own
// boot sequence draws its own full-screen content immediately - MKW's black "WiiCompiled" title
// card exists to cover the brief gap before its guest code starts drawing, but NSMBW's Wii
// Remote strap warning is itself the first thing the guest draws, so this card was instead
// covering that real content and then vanishing over it. Left as an opt-out rather than
// deleting DrawStartupScreen()/the Draw() call site, since MKW still wants this screen.
std::atomic_bool g_startupScreenDisabled = false;
constexpr uint64_t kStrapTransitionCoverFrames = 60;

// Presets are named by internal render height, because that is what a player compares against a
// display. The game's framebuffer is 640x528 at scale 1 (aurora logs "Using framebuffer size
// 640x528 scale 1"), so a preset of H rows is the scale H/528; Config.toml still stores the scale
// (video.resolution_multiplier), so old files keep working: a saved value that is not one of these
// shows as "Custom" until a preset is picked. 480p is not offered: it is below native, and scales
// under 1 are clamped. 8K is not offered (decision 2026-11-07). Auto picks the scale that fits the
// window, so on a 1080-row window it renders about 1080 rows.
constexpr float kNativeFramebufferHeight = 528.0f;
constexpr float ScaleForHeight(int rows) { return static_cast<float>(rows) / kNativeFramebufferHeight; }

constexpr std::array<ResolutionItem, 8> kResolutions = {{
    {"Auto (match window)", 0.0f}, {"528p (native)", 1.0f},    {"720p", ScaleForHeight(720)},
    {"1080p", ScaleForHeight(1080)},   {"1440p", ScaleForHeight(1440)}, {"4K (2160p)", ScaleForHeight(2160)},
    {"5K (2880p)", ScaleForHeight(2880)}, {"6K (3456p)", ScaleForHeight(3456)},
}};

// Config.toml frame_interpolation_fps value for "Match display" (mode 4): not a frame rate, the VI
// picks the rate from the display's refresh (VI_HLE_SetMatchDisplayRate in hle/vi.cpp).
constexpr uint32_t kMatchDisplayConfigValue = 1;
constexpr int kMatchDisplayMode = 4;
constexpr std::array<uint32_t, 5> kFrameInterpolationTargetFps{0, 120, 180, 240, kMatchDisplayConfigValue};

// Scales above 4K (5K and 6K, and the old 6x / 8x values that may still be saved) are refused while
// frame interpolation is on: greyed out in the menus, and a saved value that high is lowered to 4K
// at startup or when interpolation is turned on. Inherited from WiiCompiled as "6x and 8x";
// removed on 2026-10-29 and restored the same day after 8x at 180 fps "ran horribly" on the
// developer's machine. Now defined by height so the new 5K and 6K presets are covered too.
bool IsHighResolutionScale(float scale) {
    return scale > ScaleForHeight(2160) + 0.05f;
}

bool IsHighFrameRateMode() {
    return g_frameInterpolationMode == kMatchDisplayMode ||
           kFrameInterpolationTargetFps[static_cast<size_t>(g_frameInterpolationMode)] > 60;
}

// Applies the saved interpolation mode: a fixed target, or hands the choice to the VI's
// match-display logic (which sets aurora's target itself on the next paced frame).
void ApplyFrameInterpolationMode() {
    const bool match = g_frameInterpolationMode == kMatchDisplayMode;
    VI_HLE_SetMatchDisplayRate(match);
    if (!match) {
        aurora_set_frame_interpolation_fps(kFrameInterpolationTargetFps[static_cast<size_t>(g_frameInterpolationMode)]);
    }
}

void SetResolutionScale(float scale) {
    g_resolutionScale = scale;
    VISetFrameBufferScale(scale);
    RuntimeConfigFile::SetResolutionMultiplier(scale);
}

void LimitResolutionForFrameRate() {
    if (IsHighFrameRateMode() && IsHighResolutionScale(g_resolutionScale)) {
        SetResolutionScale(ScaleForHeight(2160));
    }
}

ProductMenu g_productMenu{};
bool ProductMenuOpen() { return g_productMenu.isOpen != nullptr && g_productMenu.isOpen(); }

const NativeButtonItem* FindNativeButton(std::string value) {
    const auto it = std::find_if(kNativeButtons.begin(), kNativeButtons.end(), [&](const NativeButtonItem& item) {
        return value == item.configName;
    });
    return it == kNativeButtons.end() ? nullptr : &*it;
}

struct ControllerBindingPair {
    std::string primary;
    std::string secondary;
};

std::string TrimBindingToken(const std::string& token) {
    const size_t begin = token.find_first_not_of(" \t");
    if (begin == std::string::npos) {
        return {};
    }
    const size_t end = token.find_last_not_of(" \t");
    return token.substr(begin, end - begin + 1);
}

// Config values hold up to two comma-separated button names ("dpad_up" or
// "dpad_up,left_shoulder"); pressing either one counts as the GC button.
ControllerBindingPair SplitControllerBinding(const std::string& value) {
    const size_t comma = value.find(',');
    if (comma == std::string::npos) {
        return {TrimBindingToken(value), {}};
    }
    return {TrimBindingToken(value.substr(0, comma)), TrimBindingToken(value.substr(comma + 1))};
}

const NativeButtonItem& NativeButtonForValue(uint32_t nativeButton) {
    const auto it = std::find_if(kNativeButtons.begin(), kNativeButtons.end(), [&](const NativeButtonItem& item) {
        return nativeButton == item.nativeButton;
    });
    return it == kNativeButtons.end() ? kNativeButtons.front() : *it;
}

void SetTopBarVisible(bool visible) {
    if (g_topBarVisible == visible) {
        return;
    }
    g_topBarVisible = visible;
    PADBlockInput(visible);
}

void ApplyConfiguredMappings() {
    for (uint32_t port = 0; port < PAD_MAX_CONTROLLERS; ++port) {
        const int32_t controllerIndex = PADGetIndexForPort(port);
        if (controllerIndex == g_configuredControllerIndices[port]) {
            continue;
        }
        g_configuredControllerIndices[port] = controllerIndex;
        if (controllerIndex < 0) {
            continue;
        }

        uint32_t count = 0;
        if (PADGetButtonMappings(port, &count) == nullptr || count != PAD_BUTTON_COUNT) {
            continue;
        }
        for (size_t i = 0; i < kControllerButtons.size(); ++i) {
            const auto& configured = RuntimeConfigFile::ControllerButton(i);
            if (!configured) {
                continue;
            }
            const ControllerBindingPair binding = SplitControllerBinding(*configured);
            if (const NativeButtonItem* native = FindNativeButton(binding.primary)) {
                PADSetButtonMapping(port, PADButtonMapping{native->nativeButton, kControllerButtons[i].padButton});
            } else {
                RT_LOG(RT_TAG_CONFIG) << "Unknown controller." << kControllerButtons[i].configKey
                          << " button '" << binding.primary << "'" << std::endl;
            }
            uint32_t altNative = PAD_NATIVE_BUTTON_INVALID;
            if (!binding.secondary.empty()) {
                if (const NativeButtonItem* native = FindNativeButton(binding.secondary)) {
                    altNative = native->nativeButton;
                } else {
                    RT_LOG(RT_TAG_CONFIG) << "Unknown controller." << kControllerButtons[i].configKey
                              << " secondary button '" << binding.secondary << "'" << std::endl;
                }
            }
            PADSetAltButtonMapping(port, PADButtonMapping{altNative, kControllerButtons[i].padButton});
        }
    }
}

void DrawGameCubeAdapterInfo() {
    // The official GameCube adapter is Windows-only (see wup028_adapter.cpp); on Linux/macOS,
    // Wup028Adapter is a permanently-disconnected stub, and SDL3 already exposes the same
    // hardware as a normal joystick, so this menu would only ever show "Searching" and four
    // perpetually-empty adapter ports - confusing clutter for a feature that can't do anything
    // on this platform. Skip it entirely rather than render a menu that never has content.
#if defined(_WIN32)
    ImGui::Separator();
    if (!ImGui::BeginMenu("GameCube adapter info")) return;

    const auto adapter = Wup028Adapter::GetInfo();
    const char* state = adapter.state == Wup028Adapter::ConnectionState::Connected
                            ? "Connected"
                            : adapter.state == Wup028Adapter::ConnectionState::DriverError ? "Driver error"
                                                                                           : "Searching";
    ImGui::Text("Status: %s", state);
    if (!adapter.deviceName.empty()) {
        ImGui::Text("Device: %s", adapter.deviceName.c_str());
    }
    ImGui::TextWrapped("%s", adapter.detail.c_str());
    if (adapter.state == Wup028Adapter::ConnectionState::Connected) {
        ImGui::Text("Poll rate: %.1f reports/s", adapter.pollRateHz);
        ImGui::Text("Endpoints: IN 0x%02X, OUT 0x%02X", adapter.inputEndpoint, adapter.outputEndpoint);
        for (size_t port = 0; port < adapter.ports.size(); ++port) {
            const uint8_t type = adapter.portStatus[port] & 0x30;
            const char* typeName = type == 0x10 ? "wired" : type == 0x20 ? "wireless" : "none";
            ImGui::Text("Adapter port %u: %s (type %s, raw 0x%02X)", static_cast<unsigned>(port + 1),
                        adapter.ports[port] ? "Controller connected" : "Empty", typeName,
                        adapter.portStatus[port]);
        }
    }
    ImGui::EndMenu();
#endif
}

void DrawControllerSettings() {
    for (int port = 0; port < PAD_MAX_CONTROLLERS; ++port) {
        const std::string label = "Port " + std::to_string(port + 1);
        ImGui::RadioButton(label.c_str(), &g_controllerPort, port);
        if (port + 1 < PAD_MAX_CONTROLLERS) {
            ImGui::SameLine();
        }
    }

    ImGui::Separator();
    const uint32_t selectedGamePort = static_cast<uint32_t>(g_controllerPort);
#if defined(_WIN32)
    const int adapterAssignment = Wup028Adapter::GetPortAssignment(selectedGamePort);
    if (adapterAssignment >= 0) {
        ImGui::Text("Assigned: GameCube adapter port %d", adapterAssignment + 1);
    } else
#endif
    {
        const char* currentName = PADGetName(selectedGamePort);
        ImGui::Text("Assigned: %s", currentName != nullptr ? currentName : "None");
    }
#if defined(_WIN32)
    // Windows-only, same reasoning as DrawGameCubeAdapterInfo() above: on other platforms
    // adapterAssignment is always -1 and every port would always read "(empty)", so this submenu
    // would never have anything real to offer.
    if (ImGui::BeginMenu("Assign GameCube adapter port")) {
        if (ImGui::MenuItem("None", nullptr, adapterAssignment < 0)) {
            Wup028Adapter::SetPortAssignment(selectedGamePort, -1);
            RuntimeConfigFile::SetGameCubeAdapterPort(selectedGamePort, -1);
        }
        const auto adapter = Wup028Adapter::GetInfo();
        for (int physicalPort = 0; physicalPort < PAD_CHANMAX; ++physicalPort) {
            const std::string label = "Adapter port " + std::to_string(physicalPort + 1) +
                (adapter.ports[static_cast<size_t>(physicalPort)] ? " (connected)" : " (empty)");
            if (ImGui::MenuItem(label.c_str(), nullptr, adapterAssignment == physicalPort)) {
                for (uint32_t gamePort = 0; gamePort < PAD_CHANMAX; ++gamePort) {
                    if (gamePort != selectedGamePort && Wup028Adapter::GetPortAssignment(gamePort) == physicalPort) {
                        RuntimeConfigFile::SetGameCubeAdapterPort(gamePort, -1);
                    }
                }
                PADClearPort(selectedGamePort);
                Wup028Adapter::SetPortAssignment(selectedGamePort, physicalPort);
                RuntimeConfigFile::SetGameCubeAdapterPort(selectedGamePort, physicalPort);
                g_configuredControllerIndices.fill(std::numeric_limits<int32_t>::min());
            }
        }
        ImGui::EndMenu();
    }
#endif
    if (ImGui::MenuItem("Unassign controller")) {
        PADClearPort(selectedGamePort);
#if defined(_WIN32)
        Wup028Adapter::SetPortAssignment(selectedGamePort, -1);
        RuntimeConfigFile::SetGameCubeAdapterPort(selectedGamePort, -1);
#endif
        g_configuredControllerIndices.fill(std::numeric_limits<int32_t>::min());
    }
    ImGui::Separator();
    controller_mapping_wizard::DrawSetupList();
    const uint32_t controllerCount = PADCount();
    if (controllerCount == 0) {
        ImGui::TextDisabled("No controller connected");
#if defined(_WIN32)
        DrawGameCubeAdapterInfo();
#endif
        return;
    }

    if (ImGui::BeginMenu("Assign connected controller")) {
        for (uint32_t index = 0; index < controllerCount; ++index) {
            const char* name = PADGetNameForControllerIndex(index);
            ImGui::PushID(static_cast<int>(index));
            if (ImGui::MenuItem(name != nullptr ? name : "Unknown controller")) {
#if defined(_WIN32)
                Wup028Adapter::SetPortAssignment(selectedGamePort, -1);
                RuntimeConfigFile::SetGameCubeAdapterPort(selectedGamePort, -1);
#endif
                PADSetPortForIndex(index, selectedGamePort);
                g_configuredControllerIndices.fill(std::numeric_limits<int32_t>::min());
                ApplyConfiguredMappings();
            }
            ImGui::PopID();
        }
        ImGui::EndMenu();
    }

    uint32_t mappingCount = 0;
    PADButtonMapping* mappings = PADGetButtonMappings(static_cast<uint32_t>(g_controllerPort), &mappingCount);
    if (mappings == nullptr || mappingCount != PAD_BUTTON_COUNT) {
        ImGui::TextDisabled("Assign a controller to edit its buttons");
#if defined(_WIN32)
        DrawGameCubeAdapterInfo();
#endif
        return;
    }

    uint32_t altMappingCount = 0;
    PADButtonMapping* altMappings =
        PADGetAltButtonMappings(static_cast<uint32_t>(g_controllerPort), &altMappingCount);

    const auto writeBinding = [](size_t index, uint32_t primaryNative, uint32_t altNative) {
        std::string value = NativeButtonForValue(primaryNative).configName;
        if (altNative != PAD_NATIVE_BUTTON_INVALID) {
            value += ',';
            value += NativeButtonForValue(altNative).configName;
        }
        RuntimeConfigFile::SetControllerButton(index, value);
    };

    // Which rows show the second-binding combo without one being bound yet;
    // reset when the user switches ports so a stale "+" click doesn't linger.
    static std::array<bool, PAD_BUTTON_COUNT> altRowExpanded{};
    static int altRowExpandedPort = -1;
    if (altRowExpandedPort != g_controllerPort) {
        altRowExpandedPort = g_controllerPort;
        altRowExpanded.fill(false);
    }

    // A product with its own control scheme (NSMBW: per-context action bindings) replaces the
    // GameCube presets and button mapping below, which it no longer reads.
    if (g_productControllerMenuHook != nullptr) {
        ImGui::SeparatorText("Controls");
        g_productControllerMenuHook();
#if defined(_WIN32)
        DrawGameCubeAdapterInfo();
#endif
        return;
    }

    ImGui::SeparatorText("Presets");
    if (ImGui::Button("GameCube")) {
        const uint32_t port = static_cast<uint32_t>(g_controllerPort);
        PADRestoreDefaultMapping(port);
        uint32_t restoredCount = 0;
        if (PADButtonMapping* restored = PADGetButtonMappings(port, &restoredCount)) {
            for (size_t i = 0; i < kControllerButtons.size(); ++i) {
                const auto it = std::find_if(restored, restored + restoredCount, [&](const PADButtonMapping& mapping) {
                    return mapping.padButton == kControllerButtons[i].padButton;
                });
                if (it != restored + restoredCount) {
                    RuntimeConfigFile::SetControllerButton(i, NativeButtonForValue(it->nativeButton).configName);
                }
            }
        }
        altRowExpanded.fill(false);
        PADSerializeMappings();
        mappings = PADGetButtonMappings(port, &mappingCount);
    }
    ImGui::SameLine();
    if (ImGui::Button("Classic Controller Pro")) {
        const uint32_t port = static_cast<uint32_t>(g_controllerPort);
        for (size_t i = 0; i < kControllerButtons.size(); ++i) {
            if (const NativeButtonItem* native = FindNativeButton(kClassicProPreset[i])) {
                PADSetButtonMapping(port, PADButtonMapping{native->nativeButton, kControllerButtons[i].padButton});
                PADSetAltButtonMapping(port,
                                       PADButtonMapping{PAD_NATIVE_BUTTON_INVALID, kControllerButtons[i].padButton});
                RuntimeConfigFile::SetControllerButton(i, kClassicProPreset[i]);
            }
        }
        altRowExpanded.fill(false);
        PADSerializeMappings();
        mappings = PADGetButtonMappings(port, &mappingCount);
    }

    ImGui::SeparatorText("Button mapping");
    for (size_t i = 0; i < kControllerButtons.size(); ++i) {
        auto mappingIt = std::find_if(mappings, mappings + mappingCount, [&](const PADButtonMapping& mapping) {
            return mapping.padButton == kControllerButtons[i].padButton;
        });
        if (mappingIt == mappings + mappingCount) {
            continue;
        }
        PADButtonMapping* altIt = nullptr;
        if (altMappings != nullptr && altMappingCount == PAD_BUTTON_COUNT) {
            const auto it = std::find_if(altMappings, altMappings + altMappingCount, [&](const PADButtonMapping& mapping) {
                return mapping.padButton == kControllerButtons[i].padButton;
            });
            if (it != altMappings + altMappingCount) {
                altIt = it;
            }
        }

        const NativeButtonItem& current = NativeButtonForValue(mappingIt->nativeButton);
        ImGui::PushID(static_cast<int>(i));
        ImGui::SetNextItemWidth(190.0f);
        if (ImGui::BeginCombo("##primary", current.label)) {
            for (const auto& candidate : kNativeButtons) {
                const bool selected = candidate.nativeButton == mappingIt->nativeButton;
                if (ImGui::Selectable(candidate.label, selected)) {
                    const uint32_t port = static_cast<uint32_t>(g_controllerPort);
                    PADSetButtonMapping(port, PADButtonMapping{candidate.nativeButton, kControllerButtons[i].padButton});
                    writeBinding(i, candidate.nativeButton,
                                 altIt != nullptr ? altIt->nativeButton : PAD_NATIVE_BUTTON_INVALID);
                    PADSerializeMappings();
                    mappings = PADGetButtonMappings(port, &mappingCount);
                }
                if (selected) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        if (altIt != nullptr) {
            const bool altBound = altIt->nativeButton != PAD_NATIVE_BUTTON_INVALID;
            if (!altBound && !altRowExpanded[i]) {
                ImGui::SameLine();
                if (ImGui::SmallButton("+")) {
                    altRowExpanded[i] = true;
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Add a second binding; pressing either one works");
                }
            } else {
                ImGui::SameLine();
                ImGui::TextUnformatted("or");
                ImGui::SameLine();
                const char* altLabel = altBound ? NativeButtonForValue(altIt->nativeButton).label : "None";
                ImGui::SetNextItemWidth(190.0f);
                if (ImGui::BeginCombo("##alt", altLabel)) {
                    for (const auto& candidate : kNativeButtons) {
                        const bool isNone = candidate.nativeButton == PAD_NATIVE_BUTTON_INVALID;
                        const bool selected = candidate.nativeButton == altIt->nativeButton;
                        if (ImGui::Selectable(isNone ? "None" : candidate.label, selected)) {
                            const uint32_t port = static_cast<uint32_t>(g_controllerPort);
                            PADSetAltButtonMapping(
                                port, PADButtonMapping{candidate.nativeButton, kControllerButtons[i].padButton});
                            writeBinding(i, mappingIt->nativeButton, candidate.nativeButton);
                            if (isNone) {
                                altRowExpanded[i] = false;
                            }
                        }
                        if (selected) {
                            ImGui::SetItemDefaultFocus();
                        }
                    }
                    ImGui::EndCombo();
                }
            }
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(kControllerButtons[i].label);
        ImGui::PopID();
    }
#if defined(_WIN32)
    DrawGameCubeAdapterInfo();
#endif
}

void DrawAudioSettings() {
    ImGui::SetNextItemWidth(220.0f);
    using settings::Volume;
    for (const auto& [volume, label] : {std::pair{Volume::Master, "Master"}, std::pair{Volume::Music, "Music"},
                                        std::pair{Volume::SoundEffects, "Sound Effects"}, std::pair{Volume::Ui, "UI"},
                                        std::pair{Volume::Voices, "Voices"}}) {
        int percent = settings::GetVolume(volume);
        if (ImGui::SliderInt(label, &percent, 0, 100, "%d%%")) {
            settings::SetVolume(volume, percent);
        }
    }
    bool muted = g_audioMuted;
    if (ImGui::Checkbox("Mute", &muted)) {
        settings::SetMuted(muted);
    }
    ImGui::Separator();
    bool mixWorker = g_audioMixWorker;
    if (ImGui::Checkbox("Mix audio on a worker thread", &mixWorker)) {
        settings::SetAudioMixWorker(mixWorker);
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Runs the AX/DSP voice mix off the game thread. Turn this off if you "
            "suspect an audio problem; the mix then runs inline as it used to.");
    }
    ImGui::Separator();
    bool attenuate = g_attenuateMusicWhenMediaPlays;
    if (ImGui::Checkbox("Mute game music while external media is playing", &attenuate)) {
        settings::SetMuteMusicForMedia(attenuate);
    }
    if (g_attenuateMusicWhenMediaPlays) {
        if (MusicAttenuation::IsExternalMediaPlaying()) {
            ImGui::TextDisabled("External media is playing; game music is muted.");
        } else if (!MusicAttenuation::IsMediaControlInitializationComplete()) {
            ImGui::TextDisabled("Waiting for Windows Media Control...");
        } else if (!MusicAttenuation::IsMediaControlAvailable()) {
            ImGui::TextDisabled("Windows Media Control is unavailable.");
        } else {
            ImGui::TextDisabled("No external media is currently playing.");
        }
    }
}

void DrawGraphicsSettings() {
    g_displayMode = static_cast<int>(aurora_get_display_mode());
    static constexpr const char* kDisplayModes[] = {
        "Windowed",
        "Borderless fullscreen",
        "Exclusive fullscreen",
    };
    int displayMode = g_displayMode;
    if (ImGui::Combo("Display mode", &displayMode, kDisplayModes, static_cast<int>(std::size(kDisplayModes)))) {
        settings::SetDisplayMode(displayMode);
    }
    if (g_displayMode == AURORA_DISPLAY_MODE_EXCLUSIVE) {
        ImGui::TextDisabled(
            "Requests the closest native-resolution display mode to the output frame "
            "rate (60 Hz, or the frame interpolation target).");
    }
    constexpr std::array<const char*, 5> kFrameInterpolationModes{
        "Off", "120 FPS", "180 FPS", "240 FPS", "Match display",
    };
    const char* currentFrameInterpolationMode =
        kFrameInterpolationModes[static_cast<size_t>(g_frameInterpolationMode)];
    if (ImGui::BeginCombo("Frame interpolation (experimental)", currentFrameInterpolationMode)) {
        for (int mode = 0; mode < static_cast<int>(kFrameInterpolationModes.size()); ++mode) {
            const bool selected = g_frameInterpolationMode == mode;
            if (ImGui::Selectable(kFrameInterpolationModes[static_cast<size_t>(mode)], selected)) {
                settings::SetFrameInterpolation(mode);
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 380.0f);
    ImGui::TextDisabled("Frame interpolation is experimental, you might find visual artifacts");
    ImGui::PopTextWrapPos();
    bool copyFilterDisabled = g_disableCopyFilter;
    if (ImGui::Checkbox("Disable copy filter", &copyFilterDisabled)) {
        settings::SetCopyFilterDisabled(copyFilterDisabled);
    }
    bool skipUnready = g_skipUnreadyPipelines;
    if (ImGui::Checkbox("Skip draws while shaders compile", &skipUnready)) {
        settings::SetSkipUnreadyPipelines(skipUnready);
    }
    bool showFps = g_showFps;
    if (ImGui::Checkbox("Show FPS", &showFps)) {
        settings::SetShowFps(showFps);
    }
    bool hdTextures = g_textureReplacements;
    if (ImGui::Checkbox("HD texture pack", &hdTextures)) {
        settings::SetHdTextures(hdTextures);
    }
    if (!aurora_texture_replacements_available()) {
        ImGui::TextDisabled("Takes effect after a restart.");
    } else {
        ImGui::TextDisabled("Loads packs from texture_replacements/ (Dolphin format).");
    }
    ImGui::Separator();
    ImGui::Text("Graphics API: %s", GraphicsApiDisplayName());
}

void DrawFpsOverlay() {
    AuroraPresentTiming presentTiming{};
    aurora_get_present_timing(&presentTiming);
    if (!g_showFps) {
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    constexpr float kMargin = 10.0f;
    const float top = g_topBarVisible ? ImGui::GetFrameHeight() + kMargin : kMargin;
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - kMargin, top), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.55f);
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_AlwaysAutoResize |
                                         ImGuiWindowFlags_NoDecoration |
                                         ImGuiWindowFlags_NoFocusOnAppearing |
                                         ImGuiWindowFlags_NoInputs |
                                         ImGuiWindowFlags_NoMove |
                                         ImGuiWindowFlags_NoNav |
                                         ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::Begin("FPS Overlay", nullptr, kFlags)) {
        if (presentTiming.sampleCount == 0) {
            ImGui::TextUnformatted("FPS: --");
        } else {
            // Present timing includes the additional frames produced by
            // interpolation, so this remains the actual displayed FPS.
            ImGui::Text("FPS: %.1f", presentTiming.framesPerSecond);
            // Replay-unsafe frames hold the presented cadence with duplicated
            // slots, so the counter alone reads 180 while the motion on screen
            // is 60 Hz. Surface the divergence instead of hiding it.
            if (presentTiming.effectiveFramesPerSecond <
                presentTiming.framesPerSecond * 0.95) {
                ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.25f, 1.0f), "Motion: %.1f",
                                   presentTiming.effectiveFramesPerSecond);
            }
        }
    }
    ImGui::End();
}

void DrawShaderCompilationStatus() {
    const uint32_t queuedPipelines = aurora_get_queued_pipeline_count();
    if (queuedPipelines == 0) {
        return;
    }

    constexpr float kMargin = 10.0f;
    const float top = g_topBarVisible ? ImGui::GetFrameHeight() + kMargin : kMargin;
    ImGui::SetNextWindowPos(ImVec2(kMargin, top), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.55f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(7.0f, 4.0f));
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_AlwaysAutoResize |
                                        ImGuiWindowFlags_NoDecoration |
                                        ImGuiWindowFlags_NoFocusOnAppearing |
                                        ImGuiWindowFlags_NoInputs |
                                        ImGuiWindowFlags_NoMove |
                                        ImGuiWindowFlags_NoNav |
                                        ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::Begin("Shader Compilation Status", nullptr, kFlags)) {
        ImGui::SetWindowFontScale(0.85f);
        ImGui::Text("%u shader%s compiling", queuedPipelines, queuedPipelines == 1 ? "" : "s");
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void DrawStartupScreen() {
    if (!StartupScreenVisible()) {
        return;
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(viewport->Size, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(1.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 255));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration |
                                        ImGuiWindowFlags_NoFocusOnAppearing |
                                        ImGuiWindowFlags_NoInputs |
                                        ImGuiWindowFlags_NoMove |
                                        ImGuiWindowFlags_NoNav |
                                        ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoBringToFrontOnFocus;
    if (ImGui::Begin("Wiicompiled Startup", nullptr, kFlags)) {
        ImGui::SetWindowFontScale(1.25f);
        constexpr const char* kTitle = "WiiCompiled";
        const ImVec2 titleSize = ImGui::CalcTextSize(kTitle);
        const float titleX = std::max(0.0f, (viewport->Size.x - titleSize.x) * 0.5f);
        const float startY = std::max(0.0f, (viewport->Size.y - titleSize.y) * 0.5f);
        ImGui::SetCursorPos(ImVec2(titleX, startY));
        ImGui::TextUnformatted(kTitle);
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void DrawTopBar() {
    if (!g_topBarVisible || !ImGui::BeginMainMenuBar()) {
        return;
    }

    ImGui::TextUnformatted("WiiCompiled");
    ImGui::Separator();
    const auto resolutionIt = std::find_if(kResolutions.begin(), kResolutions.end(), [](const ResolutionItem& item) {
        return std::fabs(item.scale - g_resolutionScale) < 0.001f;
    });
    const char* resolutionLabel = resolutionIt != kResolutions.end() ? resolutionIt->label : "Custom";
    const std::string resolutionMenuLabel = std::string("Resolution: ") + resolutionLabel;
    if (ImGui::BeginMenu(resolutionMenuLabel.c_str())) {
        for (const auto& resolution : kResolutions) {
            const bool selected = std::fabs(resolution.scale - g_resolutionScale) < 0.001f;
            const bool disabled = IsHighFrameRateMode() && IsHighResolutionScale(resolution.scale);
            ImGui::BeginDisabled(disabled);
            const bool clicked = ImGui::MenuItem(resolution.label, nullptr, selected);
            ImGui::EndDisabled();
            if (clicked) {
                SetResolutionScale(resolution.scale);
            }
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Graphics")) {
        DrawGraphicsSettings();
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Controller settings")) {
        DrawControllerSettings();
        ImGui::EndMenu();
    }

    const std::string audioLabel = g_audioMuted
        ? "Audio: Muted"
        : "Audio: " + std::to_string(g_audioVolumePercent) + "%";
    // Keep the popup ID stable while the Master slider changes the visible
    // label. Without the ### suffix, ImGui treats every new percentage as a
    // different menu and closes the popup on the first drag update.
    const std::string audioMenuLabel = audioLabel + "###AudioSettingsMenu";
    if (ImGui::BeginMenu(audioMenuLabel.c_str())) {
        DrawAudioSettings();
        ImGui::EndMenu();
    }

    const float hideWidth = ImGui::CalcTextSize("Hide (F10)").x + ImGui::GetStyle().FramePadding.x * 2.0f;
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - hideWidth - 8.0f));
    if (ImGui::MenuItem("Hide (F10)")) {
        SetTopBarVisible(false);
    }
    ImGui::EndMainMenuBar();
}

bool IsToggleKey(const SDL_Event& event, SDL_Scancode code) {
    return event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.scancode == code;
}

bool IsMouseActivity(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
        return true;
    default:
        return false;
    }
}

// Runs on the thread that pumps SDL events (the same one that calls Draw), so
// the SDL cursor calls are safe here.
void UpdateCursorAutoHide() {
    // NSMBW_LOG_CURSOR=moving: as if the mouse never rests, to test hiding during a course.
    static const bool kMouseAlwaysMoving = [] {
        const char* env = std::getenv("NSMBW_LOG_CURSOR");
        return env != nullptr && std::string_view(env) == "moving";
    }();
    const bool shouldHide =
        !g_topBarVisible &&
        ((!kMouseAlwaysMoving && Clock::now() - g_lastMouseActivity >= kCursorAutoHideDelay) ||
         // In a course the mouse points at nothing: hidden even while it moves (GitHub issue 43).
         (!InputBlocked() && g_productMenu.pointerUnused != nullptr && g_productMenu.pointerUnused()));
    if (shouldHide == g_cursorHidden) {
        return;
    }
    g_cursorHidden = shouldHide;
    static const bool log = std::getenv("NSMBW_LOG_CURSOR") != nullptr;
    if (log) std::fprintf(stderr, "[overlay] cursor %s\n", shouldHide ? "hidden" : "shown");
    if (shouldHide) {
        SDL_HideCursor();
    } else {
        SDL_ShowCursor();
    }
}

// Alt+Enter toggles the display mode inside aurora without going through the
// F10 combo, so the active mode is compared against the last persisted one
// every frame and written back on change.
void PersistDisplayModeIfChanged() {
    const int active = static_cast<int>(aurora_get_display_mode());
    if (active == g_displayMode) {
        return;
    }
    g_displayMode = active;
    RuntimeConfigFile::SetDisplayMode(std::string(kDisplayModeConfigNames[static_cast<size_t>(active)]));
}
} // namespace

void SetProductMenu(const ProductMenu& menu) noexcept { g_productMenu = menu; }

namespace settings {
namespace {
int* VolumeStorage(Volume volume) {
    switch (volume) {
    case Volume::Music: return &g_musicVolumePercent;
    case Volume::SoundEffects: return &g_soundEffectsVolumePercent;
    case Volume::Ui: return &g_uiVolumePercent;
    case Volume::Voices: return &g_voicesVolumePercent;
    default: return &g_audioVolumePercent;
    }
}
} // namespace

int GetVolume(Volume volume) noexcept { return *VolumeStorage(volume); }

void SetVolume(Volume volume, int percent) noexcept {
    percent = std::clamp(percent, 0, 100);
    *VolumeStorage(volume) = percent;
    const float value = static_cast<float>(percent) / 100.0f;
    switch (volume) {
    case Volume::Master:
        AudioBackend::Instance().SetMasterVolume(value);
        RuntimeConfigFile::SetAudioVolume(value);
        break;
    case Volume::Music:
        MusicAttenuation::SetMusicVolume(value);
        RuntimeConfigFile::SetMusicVolume(value);
        break;
    case Volume::SoundEffects:
        MusicAttenuation::SetSoundEffectsVolume(value);
        RuntimeConfigFile::SetSoundEffectsVolume(value);
        break;
    case Volume::Ui:
        MusicAttenuation::SetUiVolume(value);
        RuntimeConfigFile::SetUiVolume(value);
        break;
    case Volume::Voices:
        MusicAttenuation::SetVoicesVolume(value);
        RuntimeConfigFile::SetVoicesVolume(value);
        break;
    }
}

bool Muted() noexcept { return g_audioMuted; }
void SetMuted(bool muted) noexcept {
    g_audioMuted = muted;
    AudioBackend::Instance().SetMuted(muted);
    RuntimeConfigFile::SetAudioMuted(muted);
}

bool MuteMusicForMedia() noexcept { return g_attenuateMusicWhenMediaPlays; }
void SetMuteMusicForMedia(bool enabled) noexcept {
    g_attenuateMusicWhenMediaPlays = enabled;
    MusicAttenuation::SetEnabled(enabled);
    RuntimeConfigFile::SetAttenuateMusicWhenMediaPlays(enabled);
}

bool AudioMixWorker() noexcept { return g_audioMixWorker; }
void SetAudioMixWorker(bool enabled) noexcept {
    g_audioMixWorker = enabled;
    // Applies immediately: SetMixWorkerEnabled joins any in-flight mix before switching, so the
    // change never lands mid-frame.
    AxDspHle::SetMixWorkerEnabled(enabled);
    RuntimeConfigFile::SetAudioMixWorker(enabled);
}

int DisplayMode() noexcept { return static_cast<int>(aurora_get_display_mode()); }
void SetDisplayMode(int mode) noexcept {
    mode = std::clamp(mode, 0, static_cast<int>(kDisplayModeConfigNames.size()) - 1);
    aurora_set_display_mode(static_cast<AuroraDisplayMode>(mode));
    // aurora can refuse a mode (exclusive fullscreen with no matching display mode); keep what it chose.
    g_displayMode = static_cast<int>(aurora_get_display_mode());
    if (g_displayMode == mode) {
        RuntimeConfigFile::SetDisplayMode(std::string(kDisplayModeConfigNames[static_cast<size_t>(mode)]));
    }
}

int FrameInterpolation() noexcept { return g_frameInterpolationMode; }
void SetFrameInterpolation(int mode) noexcept {
    g_frameInterpolationMode = std::clamp(mode, 0, static_cast<int>(kFrameInterpolationTargetFps.size()) - 1);
    ApplyFrameInterpolationMode();
    RuntimeConfigFile::SetFrameInterpolationFps(
        kFrameInterpolationTargetFps[static_cast<size_t>(g_frameInterpolationMode)]);
    LimitResolutionForFrameRate();
    if (aurora_get_display_mode() == AURORA_DISPLAY_MODE_EXCLUSIVE) {
        // Re-apply exclusive mode so the display refresh tracks the new target.
        aurora_set_display_mode(AURORA_DISPLAY_MODE_EXCLUSIVE);
    }
}

int ResolutionCount() noexcept { return static_cast<int>(kResolutions.size()); }
const char* ResolutionLabel(int index) noexcept {
    return index >= 0 && index < ResolutionCount() ? kResolutions[static_cast<size_t>(index)].label : "Custom";
}
bool ResolutionAllowed(int index) noexcept {
    return index >= 0 && index < ResolutionCount() &&
           !(IsHighFrameRateMode() && IsHighResolutionScale(kResolutions[static_cast<size_t>(index)].scale));
}
int ResolutionIndex() noexcept {
    for (int i = 0; i < ResolutionCount(); ++i) {
        if (std::fabs(kResolutions[static_cast<size_t>(i)].scale - g_resolutionScale) < 0.001f) return i;
    }
    return -1;
}
void SetResolutionIndex(int index) noexcept {
    if (ResolutionAllowed(index)) SetResolutionScale(kResolutions[static_cast<size_t>(index)].scale);
}


bool PowerUpFreeze() noexcept { return g_powerUpFreeze; }
void SetPowerUpFreeze(bool enabled) noexcept {
    g_powerUpFreeze = enabled;
    RuntimeConfigFile::SetPowerUpFreeze(enabled);
}

bool InfiniteLives() noexcept { return g_infiniteLives; }
void SetInfiniteLives(bool enabled) noexcept {
    g_infiniteLives = enabled;
    RuntimeConfigFile::SetInfiniteLives(enabled);
}

bool DeathCounter() noexcept { return g_deathCounter; }
void SetDeathCounter(bool enabled) noexcept {
    g_deathCounter = enabled;
    RuntimeConfigFile::SetDeathCounter(enabled);
}
bool MapCourseDeaths() noexcept { return g_mapCourseDeaths; }
void SetMapCourseDeaths(bool enabled) noexcept {
    g_mapCourseDeaths = enabled;
    RuntimeConfigFile::SetMapCourseDeaths(enabled);
}
bool MapBestTime() noexcept { return g_mapBestTime; }
void SetMapBestTime(bool enabled) noexcept {
    g_mapBestTime = enabled;
    RuntimeConfigFile::SetMapBestTime(enabled);
}
bool DeathCounterAllLevels() noexcept { return g_deathCounterAllLevels; }
void SetDeathCounterAllLevels(bool allLevels) noexcept {
    g_deathCounterAllLevels = allLevels;
    RuntimeConfigFile::SetDeathCounterAllLevels(allLevels);
}

bool PlayerCollision() noexcept { return g_playerCollision; }
void SetPlayerCollision(bool enabled) noexcept {
    g_playerCollision = enabled;
    RuntimeConfigFile::SetPlayerCollision(enabled);
}

bool LevelTimer() noexcept { return g_levelTimer; }
void SetLevelTimer(bool enabled) noexcept {
    g_levelTimer = enabled;
    RuntimeConfigFile::SetLevelTimer(enabled);
}

bool UnlimitedTime() noexcept { return g_unlimitedTime; }
void SetUnlimitedTime(bool enabled) noexcept {
    g_unlimitedTime = enabled;
    RuntimeConfigFile::SetUnlimitedTime(enabled);
}

bool HudCoins() noexcept { return g_hudCoins; }
void SetHudCoins(bool shown) noexcept {
    g_hudCoins = shown;
    RuntimeConfigFile::SetHudCoins(shown);
}

bool HudStarCoins() noexcept { return g_hudStarCoins; }
void SetHudStarCoins(bool shown) noexcept {
    g_hudStarCoins = shown;
    RuntimeConfigFile::SetHudStarCoins(shown);
}

bool HudScore() noexcept { return g_hudScore; }
void SetHudScore(bool shown) noexcept {
    g_hudScore = shown;
    RuntimeConfigFile::SetHudScore(shown);
}

bool ShowFps() noexcept { return g_showFps; }
void SetShowFps(bool show) noexcept {
    g_showFps = show;
    RuntimeConfigFile::SetShowFps(show);
}

namespace {
struct AspectChoice {
    const char* label;
    const char* text;
};
// No 16:10 preset: narrower than 16:9 is not supported yet (see ParseAspect). 21:9 widens the
// view (more of the level, HUD at the screen edges, nothing stretched).
constexpr std::array<AspectChoice, 3> kAspects = {{
    {"16:9", "16:9"}, {"21:9 (experimental)", "21:9"}, {"4:3 (letterboxed)", "4:3"},
}};
} // namespace

int AspectCount() noexcept { return static_cast<int>(kAspects.size()); }
const char* AspectLabel(int index) noexcept {
    return index >= 0 && index < AspectCount() ? kAspects[static_cast<size_t>(index)].label : "Custom";
}
int AspectIndex() noexcept {
    const std::string saved = RuntimeConfigFile::ParseAspect(RuntimeConfigFile::AspectText()).text;
    for (int i = 0; i < AspectCount(); ++i) {
        if (saved == RuntimeConfigFile::ParseAspect(kAspects[static_cast<size_t>(i)].text).text) return i;
    }
    return -1;
}
void SetAspectIndex(int index) noexcept {
    if (index >= 0 && index < AspectCount()) RuntimeConfigFile::SetAspectRatio(kAspects[static_cast<size_t>(index)].text);
}
bool AspectNeedsRestart() noexcept {
    // RunningAspect() (runtime_config.h) is what this run started with.
    return RuntimeConfigFile::ParseAspect(RuntimeConfigFile::AspectText()).text != RuntimeConfigFile::RunningAspect().text;
}

// The entries are the disc's languages (RuntimeConfigFile::DiscLanguages, English first) and, when
// there is a choice, "Auto (system)" last. ASCII labels: the menu is drawn with the game's own font.
int LanguageCount() noexcept {
    const size_t discLanguages = RuntimeConfigFile::DiscLanguages().size();
    return static_cast<int>(discLanguages > 1 ? discLanguages + 1 : discLanguages);
}
const char* LanguageLabel(int index) noexcept {
    const auto& languages = RuntimeConfigFile::DiscLanguages();
    if (index >= 0 && static_cast<size_t>(index) < languages.size()) {
        return RuntimeConfigFile::LanguageName(languages[static_cast<size_t>(index)]);
    }
    return index == static_cast<int>(languages.size()) && languages.size() > 1 ? "Auto (system)" : "English";
}
int LanguageIndex() noexcept {
    const auto& languages = RuntimeConfigFile::DiscLanguages();
    const std::string saved = RuntimeConfigFile::SavedLanguageText();
    if (languages.size() > 1 && RuntimeConfigFile::IsAutoLanguage(saved)) return static_cast<int>(languages.size());
    const uint8_t code = RuntimeConfigFile::ParseLanguageCode(saved);
    for (size_t i = 0; i < languages.size(); ++i) {
        if (languages[i] == code) return static_cast<int>(i);
    }
    return 0;
}
void SetLanguageIndex(int index) noexcept {
    const auto& languages = RuntimeConfigFile::DiscLanguages();
    if (index >= 0 && static_cast<size_t>(index) < languages.size()) {
        RuntimeConfigFile::SetLanguage(RuntimeConfigFile::LanguageTag(languages[static_cast<size_t>(index)]));
    } else if (index == static_cast<int>(languages.size()) && languages.size() > 1) {
        RuntimeConfigFile::SetLanguage("auto");
    }
}

bool HdTextures() noexcept { return g_textureReplacements; }
void SetHdTextures(bool enabled) noexcept {
    g_textureReplacements = enabled;
    aurora_set_texture_replacements_enabled(enabled);
    RuntimeConfigFile::SetTextureReplacements(enabled);
}
bool HdTexturesNeedRestart() noexcept { return !aurora_texture_replacements_available(); }

int TextureFilter() noexcept { return RuntimeConfigFile::TextureFilter(); }
void SetTextureFilter(int mode) noexcept {
    aurora_set_texture_mode(uint32_t(mode));
    RuntimeConfigFile::SetTextureFilter(mode);
}
bool AntiAliasing() noexcept { return RuntimeConfigFile::AntiAliasing() > 1; }
void SetAntiAliasing(bool on) noexcept { RuntimeConfigFile::SetAntiAliasing(on ? 4 : 0); }

bool CopyFilterDisabled() noexcept { return g_disableCopyFilter; }
void SetCopyFilterDisabled(bool disabled) noexcept {
    g_disableCopyFilter = disabled;
    aurora_set_disable_copy_filter(disabled);
    RuntimeConfigFile::SetDisableCopyFilter(disabled);
}

bool SkipUnreadyPipelines() noexcept { return g_skipUnreadyPipelines; }
void SetSkipUnreadyPipelines(bool skip) noexcept {
    g_skipUnreadyPipelines = skip;
    aurora_set_skip_unready_pipelines(skip);
    RuntimeConfigFile::SetSkipUnreadyPipelines(skip);
}
} // namespace settings

void InitializeRuntimeSettings() noexcept {
    controller_mapping_wizard::LoadPersistedMappings();
    ApplyConfiguredMappings();
    AudioBackend::Instance().SetMasterVolume(static_cast<float>(g_audioVolumePercent) / 100.0f);
    AudioBackend::Instance().SetMuted(g_audioMuted);
    MusicAttenuation::SetMusicVolume(static_cast<float>(g_musicVolumePercent) / 100.0f);
    MusicAttenuation::SetSoundEffectsVolume(static_cast<float>(g_soundEffectsVolumePercent) / 100.0f);
    MusicAttenuation::SetUiVolume(static_cast<float>(g_uiVolumePercent) / 100.0f);
    MusicAttenuation::SetVoicesVolume(static_cast<float>(g_voicesVolumePercent) / 100.0f);
    MusicAttenuation::SetEnabled(g_attenuateMusicWhenMediaPlays);
    LimitResolutionForFrameRate();
    ApplyFrameInterpolationMode();
    aurora_set_display_mode(static_cast<AuroraDisplayMode>(g_displayMode));
    g_displayMode = static_cast<int>(aurora_get_display_mode());
    aurora_set_disable_copy_filter(g_disableCopyFilter);
    aurora_set_skip_unready_pipelines(g_skipUnreadyPipelines);
    g_strapInputAccepted.store(false, std::memory_order_relaxed);
    g_startupDismissFrame.store(UINT64_MAX, std::memory_order_relaxed);
    PADBlockInput(g_topBarVisible);
}

void HandleEvents(const AuroraEvent* events) noexcept {
    if (!events) {
        return;
    }
    if (g_productEventHook != nullptr) {
        g_productEventHook(events);
    }
    if (g_productMenu.handleEvents != nullptr) {
        g_productMenu.handleEvents(events);
    }
    for (const AuroraEvent* ev = events; ev->type != AURORA_NONE; ++ev) {
        if (ev->type == AURORA_CONTROLLER_ADDED || ev->type == AURORA_CONTROLLER_REMOVED) {
            g_configuredControllerIndices.fill(std::numeric_limits<int32_t>::min());
        }
        if (ev->type != AURORA_SDL_EVENT) {
            continue;
        }
        controller_mapping_wizard::HandleSdlEvent(ev->sdl);
        if (IsToggleKey(ev->sdl, SDL_SCANCODE_F10)) {
            // With a product menu, Shift+F10 opens the bar; plain F10 is left to the product, which
            // opens its menu with its own (rebindable) key. One at a time.
            const bool shift = (ev->sdl.key.mod & SDL_KMOD_SHIFT) != 0;
            if (g_productMenu.setOpen != nullptr && !shift) {
                // NSMBW's "open options" binding (default F10, nsmbw_controls.cpp) opens the menu.
                SetTopBarVisible(false);
            } else {
                if (g_productMenu.setOpen != nullptr) g_productMenu.setOpen(false);
                SetTopBarVisible(!g_topBarVisible);
            }
        }
        if (IsMouseActivity(ev->sdl)) {
            g_lastMouseActivity = Clock::now();
        }
    }
}

bool InputBlocked() noexcept { return g_topBarVisible || ProductMenuOpen(); }

void Draw() noexcept {
    // Wait for the frame worker's DONE phase: it has replayed the previous frame's ImGui draw lists
    // and started the next ImGui frame, so all overlay callers can now safely issue ImGui commands.
    aurora_wait_for_frame_worker();
    ApplyConfiguredMappings();
    PersistDisplayModeIfChanged();
    UpdateCursorAutoHide();
    if (!StartupScreenVisible()) {
        DrawShaderCompilationStatus();
    }
    DrawFpsOverlay();
    DrawTopBar();
    if (g_productMenu.draw != nullptr) {
        g_productMenu.draw();
    }
    controller_mapping_wizard::Draw();
    // The wizard captures raw presses; keep them out of the game even when the
    // top bar is hidden mid-setup.
    PADBlockInput(InputBlocked() || controller_mapping_wizard::IsActive());
    DrawStartupScreen();
}

bool StartupScreenVisible() noexcept {
    if (g_startupScreenDisabled.load(std::memory_order_relaxed)) {
        return false;
    }
    return !g_strapInputAccepted.load(std::memory_order_acquire) ||
           g_presentedFrame < g_startupDismissFrame.load(std::memory_order_relaxed);
}

void DisableStartupScreen() noexcept {
    g_startupScreenDisabled.store(true, std::memory_order_relaxed);
}

void NotifyStrapInputAccepted() noexcept {
    bool expected = false;
    if (g_strapInputAccepted.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        g_startupDismissFrame.store(g_presentedFrame + kStrapTransitionCoverFrames,
                                    std::memory_order_release);
    }
}

void AdvancePresentedFrame() noexcept { ++g_presentedFrame; }
} // namespace settings_overlay
