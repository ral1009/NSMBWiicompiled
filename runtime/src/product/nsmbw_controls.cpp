// Action-based controls for NSMBW.
//
// The game only knows Wii Remote buttons, and it gives the same button different meanings by
// context: 2 is Jump in a course, Confirm in menus and "enter course" on the world map; 1 is
// Run/Fireball in a course but Back in menus. With one fixed physical->Wii mapping (the old
// GC-PAD path, nsmbw_kpad_overrides.cpp TranslatePadToWpad), "Jump on South" forces "Confirm on
// South", and "Run on West" forces "Back on West". So here the player binds physical controls to
// *actions*, separately per context, and each action produces its Wii button:
//   physical control --(bindings for the current context)--> action --> WPAD bit
//
// Context (CurrentContext):
//   Menu      - any scene but the world map and courses; the title screen and its file select
//               (a STAGE scene with dInfo_c::m_startGameInfo.mGameMode TITLE/TITLE_REPLAY); any
//               course or map while the game is stopped for a pause/help menu (dGameCom
//               isGameStop, GAME_STOP_PAUSE | GAME_STOP_OTASUKE_PAUSE).
//   Map       - WORLD_MAP scene (profile 3).
//   Gameplay  - STAGE scene (profile 5) in any other game mode.
// Addresses: m_startGameInfo = 0x80315E90 (NSMBW-Decomp syms.txt), mGameMode at +8 (u32, 4 x u8
// before it; d_info.hpp). The game-stop word is read by isGameStop (func_800B3B50) as
// [r13 - 22360] with r13 = SDA base 0x8042F980 (nsmbw.yml) -> 0x8042A228.
//
// A binding is one control or a combination of up to three joined with '+' ("back+start",
// "left_shoulder+right_shoulder"), which is down while every part is. A control that is part of a
// combination is held back for kComboGraceFrames before it counts on its own, so pressing the
// combination's buttons a frame apart doesn't also send the first one alone (- a frame before +
// would open Select World on the map), and after a combination it stays silent until released.
//
// Options (Context::Options) holds the options menu's own actions: open / close it and switch its
// tabs. It is never the current context; the options menu asks for those actions by event.
//
// Gamepads are read straight from SDL (the pad assigned to port 0 in the overlay, or every
// connected pad when none is), and the keyboard from SDL's key state, so the overlay's GC-PAD
// button mapping no longer applies to NSMBW. Bindings are saved to nsmbw_controls.ini next to
// Config.toml as "<context>.<action>.pad = south,west" / ".key = z,enter".

#include "nsmbw_va.h"  // NSMBW_VA / NSMBW_FUNC: guest addresses are PAL rev 1, mapped per version
#include "nsmbw_controls.h"
#include "nsmbw_menu_text.h"

#include "memory.h"
#include "runtime_config.h"
#include "settings_overlay.h"

#include <dolphin/pad.h>
#include <imgui.h>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_guid.h>
#include <SDL3/SDL_joystick.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

extern "C" uint32_t g_nsmbwCurrentSceneProfile;
extern "C" uint32_t NsmbwMenuMouseBits(uint32_t chan);

namespace nsmbw_controls {
namespace {

// WPAD button bits (NSMBW-Decomp include/lib/revolution/WPAD/WPAD.h), same as the KPAD override.
constexpr uint32_t kWpadLeft = 1u << 0;
constexpr uint32_t kWpadRight = 1u << 1;
constexpr uint32_t kWpadDown = 1u << 2;
constexpr uint32_t kWpadUp = 1u << 3;
constexpr uint32_t kWpadPlus = 1u << 4;
constexpr uint32_t kWpad2 = 1u << 8;
constexpr uint32_t kWpad1 = 1u << 9;
constexpr uint32_t kWpadA = 1u << 11;
constexpr uint32_t kWpadMinus = 1u << 12;
constexpr uint32_t kHostShake = 1u << 31; // turned into an accelerometer burst by the KPAD override
// Tilt actions produce no button bit (wpad 0): the game reads tilt from the accelerometer, and a
// stick should tilt proportionally, so they are read as an amount by NsmbwControlsReadTilt.
constexpr uint32_t kNoWpadBit = 0;

// The remote is held sideways, so the game reads its d-pad rotated: screen-left is WPAD UP,
// screen-right DOWN, screen-up RIGHT, screen-down LEFT.
constexpr uint32_t kScreenLeft = kWpadUp;
constexpr uint32_t kScreenRight = kWpadDown;
constexpr uint32_t kScreenUp = kWpadRight;
constexpr uint32_t kScreenDown = kWpadLeft;

constexpr uint32_t kGameStopAddr = NSMBW_VA(0x8042A228u);
constexpr uint32_t kGameStopPauseMask = 0x1u | 0x4u; // GAME_STOP_PAUSE | GAME_STOP_OTASUKE_PAUSE
constexpr uint32_t kGameModeAddr = NSMBW_VA(0x80315E90u) + 8u;
constexpr uint32_t kGameModeTitle = 2, kGameModeTitleReplay = 3;
constexpr uint32_t kProfileWorldMap = 3, kProfileStage = 5;

// ---- Physical controls -------------------------------------------------------------------------

enum class PadKind { Button, AxisPositive, AxisNegative };
struct PadControl {
    const char* name;  // saved name, and (after GlyphName) the glyph file
    const char* label; // shown in the menu
    PadKind kind;
    int id;
};
constexpr PadControl kPadControls[] = {
    {"south", "South (A / Cross / B)", PadKind::Button, SDL_GAMEPAD_BUTTON_SOUTH},
    {"east", "East (B / Circle / A)", PadKind::Button, SDL_GAMEPAD_BUTTON_EAST},
    {"west", "West (X / Square / Y)", PadKind::Button, SDL_GAMEPAD_BUTTON_WEST},
    {"north", "North (Y / Triangle / X)", PadKind::Button, SDL_GAMEPAD_BUTTON_NORTH},
    {"back", "Back / Select", PadKind::Button, SDL_GAMEPAD_BUTTON_BACK},
    {"guide", "Guide / Home", PadKind::Button, SDL_GAMEPAD_BUTTON_GUIDE},
    {"start", "Start / Options", PadKind::Button, SDL_GAMEPAD_BUTTON_START},
    {"left_stick", "Left stick click", PadKind::Button, SDL_GAMEPAD_BUTTON_LEFT_STICK},
    {"right_stick", "Right stick click", PadKind::Button, SDL_GAMEPAD_BUTTON_RIGHT_STICK},
    {"left_shoulder", "Left shoulder", PadKind::Button, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
    {"right_shoulder", "Right shoulder", PadKind::Button, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
    {"dpad_up", "D-pad up", PadKind::Button, SDL_GAMEPAD_BUTTON_DPAD_UP},
    {"dpad_down", "D-pad down", PadKind::Button, SDL_GAMEPAD_BUTTON_DPAD_DOWN},
    {"dpad_left", "D-pad left", PadKind::Button, SDL_GAMEPAD_BUTTON_DPAD_LEFT},
    {"dpad_right", "D-pad right", PadKind::Button, SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
    {"misc1", "Share / Capture", PadKind::Button, SDL_GAMEPAD_BUTTON_MISC1},
    {"touchpad", "Touchpad", PadKind::Button, SDL_GAMEPAD_BUTTON_TOUCHPAD},
    {"left_trigger", "Left trigger", PadKind::AxisPositive, SDL_GAMEPAD_AXIS_LEFT_TRIGGER},
    {"right_trigger", "Right trigger", PadKind::AxisPositive, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER},
    {"lstick_up", "Left stick up", PadKind::AxisNegative, SDL_GAMEPAD_AXIS_LEFTY},
    {"lstick_down", "Left stick down", PadKind::AxisPositive, SDL_GAMEPAD_AXIS_LEFTY},
    {"lstick_left", "Left stick left", PadKind::AxisNegative, SDL_GAMEPAD_AXIS_LEFTX},
    {"lstick_right", "Left stick right", PadKind::AxisPositive, SDL_GAMEPAD_AXIS_LEFTX},
    {"rstick_up", "Right stick up", PadKind::AxisNegative, SDL_GAMEPAD_AXIS_RIGHTY},
    {"rstick_down", "Right stick down", PadKind::AxisPositive, SDL_GAMEPAD_AXIS_RIGHTY},
    {"rstick_left", "Right stick left", PadKind::AxisNegative, SDL_GAMEPAD_AXIS_RIGHTX},
    {"rstick_right", "Right stick right", PadKind::AxisPositive, SDL_GAMEPAD_AXIS_RIGHTX},
};
// Sticks count as pressed at about 40 % tilt (the old path's threshold, 50/127), triggers at 30 %.
constexpr int kStickThreshold = 13000;
constexpr int kTriggerThreshold = 10000;

const PadControl* FindPad(const std::string& name) {
    for (const auto& c : kPadControls) {
        if (name == c.name) return &c;
    }
    return nullptr;
}

struct KeyName {
    SDL_Scancode code;
    const char* name; // saved name, and the keyboard glyph file
};
constexpr KeyName kKeyNames[] = {
    {SDL_SCANCODE_RETURN, "enter"}, {SDL_SCANCODE_KP_ENTER, "enter"}, {SDL_SCANCODE_SPACE, "space"},
    {SDL_SCANCODE_TAB, "tab"}, {SDL_SCANCODE_ESCAPE, "escape"}, {SDL_SCANCODE_BACKSPACE, "backspace"},
    {SDL_SCANCODE_LSHIFT, "shift"}, {SDL_SCANCODE_RSHIFT, "shift"}, {SDL_SCANCODE_LCTRL, "ctrl"},
    {SDL_SCANCODE_RCTRL, "ctrl"}, {SDL_SCANCODE_LALT, "alt"}, {SDL_SCANCODE_RALT, "alt"},
    {SDL_SCANCODE_UP, "up"}, {SDL_SCANCODE_DOWN, "down"}, {SDL_SCANCODE_LEFT, "left"},
    {SDL_SCANCODE_RIGHT, "right"}, {SDL_SCANCODE_EQUALS, "equals"}, {SDL_SCANCODE_MINUS, "minus"},
    {SDL_SCANCODE_COMMA, "comma"}, {SDL_SCANCODE_PERIOD, "period"}, {SDL_SCANCODE_SEMICOLON, "semicolon"},
    {SDL_SCANCODE_APOSTROPHE, "apostrophe"}, {SDL_SCANCODE_SLASH, "slash"},
    {SDL_SCANCODE_BACKSLASH, "backslash"}, {SDL_SCANCODE_GRAVE, "grave"},
    {SDL_SCANCODE_LEFTBRACKET, "left_bracket"}, {SDL_SCANCODE_RIGHTBRACKET, "right_bracket"},
    {SDL_SCANCODE_DELETE, "delete"}, {SDL_SCANCODE_INSERT, "insert"}, {SDL_SCANCODE_HOME, "home"},
    {SDL_SCANCODE_END, "end"}, {SDL_SCANCODE_PAGEUP, "page_up"}, {SDL_SCANCODE_PAGEDOWN, "page_down"},
    {SDL_SCANCODE_F1, "f1"}, {SDL_SCANCODE_F2, "f2"}, {SDL_SCANCODE_F3, "f3"}, {SDL_SCANCODE_F4, "f4"},
    {SDL_SCANCODE_F5, "f5"}, {SDL_SCANCODE_F6, "f6"}, {SDL_SCANCODE_F7, "f7"}, {SDL_SCANCODE_F8, "f8"},
    {SDL_SCANCODE_F9, "f9"}, {SDL_SCANCODE_F10, "f10"}, {SDL_SCANCODE_F11, "f11"}, {SDL_SCANCODE_F12, "f12"},
};

// Mouse buttons as keyboard-side controls (2026-12-18, developer request): "mouse_left", "mouse_right",
// "mouse_middle", "mouse_x1", "mouse_x2" (the side buttons). They belong to whoever plays on the
// keyboard and combine with keys like any key. Their state is kept from SDL's button events
// (HandleEvents, the window's thread) and read by ReadWpad on the game thread, hence the atomic.
constexpr struct {
    uint8_t button; // SDL_BUTTON_*
    const char* name;
} kMouseNames[] = {{SDL_BUTTON_LEFT, "mouse_left"}, {SDL_BUTTON_RIGHT, "mouse_right"}, {SDL_BUTTON_MIDDLE, "mouse_middle"},
                   {SDL_BUTTON_X1, "mouse_x1"}, {SDL_BUTTON_X2, "mouse_x2"}};
std::atomic<uint32_t> g_mouseButtons{0}; // SDL_BUTTON_MASK bits of the buttons held

std::string MouseToName(uint8_t button) {
    for (const auto& m : kMouseNames) {
        if (m.button == button) return m.name;
    }
    return "";
}
int NameToMouse(const std::string& name) { // SDL button, or 0 when the name isn't a mouse button
    for (const auto& m : kMouseNames) {
        if (name == m.name) return m.button;
    }
    return 0;
}

std::string KeyToName(SDL_Scancode code) {
    if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z) return std::string(1, char('a' + (code - SDL_SCANCODE_A)));
    if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_9) return std::string(1, char('1' + (code - SDL_SCANCODE_1)));
    if (code == SDL_SCANCODE_0) return "0";
    for (const auto& k : kKeyNames) {
        if (k.code == code) return k.name;
    }
    return "sc" + std::to_string(static_cast<int>(code));
}

SDL_Scancode NameToKey(const std::string& name) {
    if (name.size() == 1 && name[0] >= 'a' && name[0] <= 'z') return SDL_Scancode(SDL_SCANCODE_A + (name[0] - 'a'));
    if (name.size() == 1 && name[0] >= '1' && name[0] <= '9') return SDL_Scancode(SDL_SCANCODE_1 + (name[0] - '1'));
    if (name == "0") return SDL_SCANCODE_0;
    for (const auto& k : kKeyNames) {
        if (name == k.name) return k.code;
    }
    if (name.rfind("sc", 0) == 0) return SDL_Scancode(std::atoi(name.c_str() + 2));
    return SDL_SCANCODE_UNKNOWN;
}

// ---- Actions -----------------------------------------------------------------------------------

constexpr size_t kMaxBinds = 2;
struct ActionDef {
    const char* id;
    const char* label;
    uint32_t wpad;
    std::array<const char*, kMaxBinds> pad;
    std::array<const char*, kMaxBinds> key;
};

// Defaults keep the old single mapping's feel (Jump on South, keyboard Z/X/C/Enter) but split
// Run and Back: West runs in a course, East goes back in menus.
const std::vector<ActionDef> kGameplayActions = {
    {"jump", "Jump (2)", kWpad2, {"south", nullptr}, {"z", "space"}},
    {"run", "Run / fireball (1)", kWpad1, {"west", "north"}, {"x", nullptr}},
    {"spin", "Spin jump (shake)", kHostShake, {"left_shoulder", "right_shoulder"}, {"c", nullptr}},
    {"bubble", "Bubble (A)", kWpadA, {"east", nullptr}, {"enter", nullptr}},
    {"pause", "Pause (+)", kWpadPlus, {"start", nullptr}, {"equals", "escape"}},
    {"minus", "- button", kWpadMinus, {"back", nullptr}, {"minus", nullptr}},
    {"up", "Up / enter door", kScreenUp, {"dpad_up", "lstick_up"}, {"up", nullptr}},
    {"down", "Crouch / pipe", kScreenDown, {"dpad_down", "lstick_down"}, {"down", nullptr}},
    {"left", "Left", kScreenLeft, {"dpad_left", "lstick_left"}, {"left", nullptr}},
    {"right", "Right", kScreenRight, {"dpad_right", "lstick_right"}, {"right", nullptr}},
    {"tilt_left", "Tilt remote left", kNoWpadBit, {"rstick_left", nullptr}, {"a", nullptr}},
    {"tilt_right", "Tilt remote right", kNoWpadBit, {"rstick_right", nullptr}, {"d", nullptr}},
};
const std::vector<ActionDef> kMapActions = {
    {"enter", "Enter course (2)", kWpad2, {"south", nullptr}, {"z", "enter"}},
    {"items", "Items (1)", kWpad1, {"west", nullptr}, {"x", nullptr}},
    {"look", "Look around (A)", kWpadA, {"north", nullptr}, {"space", nullptr}},
    {"menu", "Menu (+)", kWpadPlus, {"start", nullptr}, {"equals", "escape"}},
    {"minus", "- button", kWpadMinus, {"back", nullptr}, {"minus", nullptr}},
    {"spin", "Shake", kHostShake, {"left_shoulder", "right_shoulder"}, {"c", nullptr}},
    {"up", "Up", kScreenUp, {"dpad_up", "lstick_up"}, {"up", nullptr}},
    {"down", "Down", kScreenDown, {"dpad_down", "lstick_down"}, {"down", nullptr}},
    {"left", "Left", kScreenLeft, {"dpad_left", "lstick_left"}, {"left", nullptr}},
    {"right", "Right", kScreenRight, {"dpad_right", "lstick_right"}, {"right", nullptr}},
};
const std::vector<ActionDef> kMenuActions = {
    // Z / X first, as for 2 / 1 in a course and on the map, so the game's button prompts show the
    // same key everywhere (menus showed Backspace while the map showed X; 2026-10-29).
    {"confirm", "Confirm (2)", kWpad2, {"south", nullptr}, {"z", "enter"}},
    {"back", "Back (1)", kWpad1, {"east", nullptr}, {"x", "backspace"}},
    {"a", "A button", kWpadA, {"north", nullptr}, {"space", nullptr}},
    {"plus", "+ button", kWpadPlus, {"start", nullptr}, {"equals", "escape"}},
    {"minus", "- button", kWpadMinus, {"back", nullptr}, {"minus", nullptr}},
    {"up", "Up", kScreenUp, {"dpad_up", "lstick_up"}, {"up", nullptr}},
    {"down", "Down", kScreenDown, {"dpad_down", "lstick_down"}, {"down", nullptr}},
    {"left", "Left", kScreenLeft, {"dpad_left", "lstick_left"}, {"left", nullptr}},
    {"right", "Right", kScreenRight, {"dpad_right", "lstick_right"}, {"right", nullptr}},
};

// The options menu's own actions; they produce no Wii button. Back + Start (the - and + buttons)
// opens it from a gamepad: the game uses neither combination, and the combination grace keeps the
// two from reaching the game one at a time.
const std::vector<ActionDef> kOptionsActions = {
    {"open", "Open / close options", kNoWpadBit, {"back+start", nullptr}, {"f10", nullptr}},
    {"tab_prev", "Previous tab", kNoWpadBit, {"left_shoulder", nullptr}, {"q", nullptr}},
    {"tab_next", "Next tab", kNoWpadBit, {"right_shoulder", nullptr}, {"e", nullptr}},
    // The Mods menu (nsmbw_options_menu.cpp, 2026-11-30); no controller default, and it is also
    // reached through Options > System > Mods.
    {"mods", "Open / close mods", kNoWpadBit, {nullptr, nullptr}, {"f9", nullptr}},
};

constexpr std::array<Context, 4> kAllContexts = {Context::Gameplay, Context::Map, Context::Menu, Context::Options};

const std::vector<ActionDef>& ActionsFor(Context c) {
    switch (c) {
    case Context::Gameplay: return kGameplayActions;
    case Context::Map: return kMapActions;
    case Context::Options: return kOptionsActions;
    default: return kMenuActions;
    }
}

struct Binding {
    std::array<std::string, kMaxBinds> pad;
    std::array<std::string, kMaxBinds> key;
};

std::mutex g_mutex; // bindings are read on the guest thread, edited from the overlay
// Per player (Wii Remote channel 0..3), per context, per action. A player's keys are read when the
// keyboard is one of their devices (ResolveLocked); players 2-4 have no default keys, so several
// players can share the keyboard on keys of their own.
constexpr size_t kPlayers = 4;
std::array<std::array<std::vector<Binding>, kAllContexts.size()>, kPlayers> g_bindings;
// Each player's controller choice from the options menu: "auto", "keyboard", "none" or
// "pad:<SDL GUID>:<name>" (the name is kept so a disconnected pad can still be shown).
std::array<std::string, kPlayers> g_controller{"auto", "auto", "auto", "auto"};
// Each player's motion tilt: the controller roll, in degrees, that tilts the remote fully; 0 = off
// (the default). Saved as "gyro_tilt = off | <degrees>". See GyroTiltLocked.
std::array<int, kPlayers> g_gyroRange{};
constexpr int kGyroRangeMin = 10, kGyroRangeMax = 90;
// True for a few frames after GyroTiltLocked saw a shake (defined with it, below).
bool MotionShakeLocked(uint32_t chan);
bool g_loaded = false;

// A pending "press a button" from a menu.
struct Capture {
    bool active = false;
    Context context{};
    size_t action = 0;
    size_t slot = 0;
    bool key = false;
    uint32_t player = 0;
    // The options menu's capture: Esc cancels and Delete clears the slot, for keys and buttons alike,
    // and holding several controls binds the combination (it ends when all are released).
    // (The F10 bar's older capture takes the first press, binds Esc to the first slot and clears the
    // second with it.)
    bool optionsMenu = false;
    std::vector<std::string> pressed; // every control pressed so far, in press order
    std::set<std::string> held;       // those still down
} g_capture;

// Per player: how many frames each combination member has been down (ReadWpad runs once per frame
// per player), and the members a combination used, silent until released.
constexpr int kComboGraceFrames = 3; // 50 ms at 60 Hz
struct ComboState {
    std::map<std::string, int> downFrames;
    std::set<std::string> latched;
};
std::array<ComboState, kPlayers> g_combo;

std::filesystem::path SavePath() { return RuntimeConfigFile::ApplicationDataDirectory() / "nsmbw_controls.ini"; }

void SetDefaults(uint32_t player, Context c) {
    const auto& defs = ActionsFor(c);
    auto& b = g_bindings[player][size_t(c)];
    b.assign(defs.size(), Binding{});
    for (size_t i = 0; i < defs.size(); ++i) {
        for (size_t s = 0; s < kMaxBinds; ++s) {
            b[i].pad[s] = defs[i].pad[s] ? defs[i].pad[s] : "";
            b[i].key[s] = defs[i].key[s] && player == 0 ? defs[i].key[s] : "";
        }
    }
}

std::string Join(const std::array<std::string, kMaxBinds>& v) {
    std::string out;
    for (const auto& s : v) {
        if (s.empty()) continue;
        if (!out.empty()) out += ',';
        out += s;
    }
    return out;
}

void Save() {
    std::ofstream f(SavePath());
    if (!f) return;
    f << "# NSMBW controls, edited from the options menu. <context>.<action>.pad / .key = up to two\n";
    f << "# bindings, each a control name or a combination joined with + (back+start).\n";
    f << "# Player 1 has no prefix (the format before per-player bindings); players 2-4 use p2. .. p4.\n";
    f << "# controller = auto | keyboard | none | pad:<SDL GUID>:<name>\n";
    for (uint32_t p = 0; p < kPlayers; ++p) {
        const std::string prefix = p == 0 ? "" : "p" + std::to_string(p + 1) + ".";
        f << prefix << "controller = " << g_controller[p] << '\n';
        f << prefix << "gyro_tilt = " << (g_gyroRange[p] > 0 ? std::to_string(g_gyroRange[p]) : "off") << '\n';
        for (Context c : kAllContexts) {
            const auto& defs = ActionsFor(c);
            for (size_t i = 0; i < defs.size(); ++i) {
                const auto& b = g_bindings[p][size_t(c)][i];
                f << prefix << ContextName(c) << '.' << defs[i].id << ".pad = " << Join(b.pad) << '\n';
                f << prefix << ContextName(c) << '.' << defs[i].id << ".key = " << Join(b.key) << '\n';
            }
        }
    }
}

void LoadLocked() {
    if (g_loaded) return;
    g_loaded = true;
    for (uint32_t p = 0; p < kPlayers; ++p) {
        for (Context c : kAllContexts) SetDefaults(p, c);
    }
    std::array<bool, kPlayers> saved{}; // the file has lines for this player
    std::ifstream f(SavePath());
    std::string line;
    while (f && std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        auto trim = [](std::string s) {
            while (!s.empty() && (s.back() == ' ' || s.back() == '\r')) s.pop_back();
            while (!s.empty() && s.front() == ' ') s.erase(s.begin());
            return s;
        };
        std::string key = trim(line.substr(0, eq));
        const std::string value = trim(line.substr(eq + 1));
        uint32_t player = 0;
        if (key.size() > 3 && key[0] == 'p' && key[1] >= '2' && key[1] <= '4' && key[2] == '.') {
            player = uint32_t(key[1] - '1');
            key = key.substr(3);
        }
        if (key == "controller") {
            if (value == "auto" || value == "keyboard" || value == "none" || value.rfind("pad:", 0) == 0) {
                g_controller[player] = value;
            }
            continue;
        }
        if (key == "gyro_tilt") {
            const int degrees = std::atoi(value.c_str()); // "off" (or anything not a number) -> 0
            g_gyroRange[player] = degrees > 0 ? std::clamp(degrees, kGyroRangeMin, kGyroRangeMax) : 0;
            continue;
        }
        saved[player] = true;
        for (Context c : kAllContexts) {
            const auto& defs = ActionsFor(c);
            for (size_t i = 0; i < defs.size(); ++i) {
                const std::string base = std::string(ContextName(c)) + '.' + defs[i].id;
                const bool isPad = key == base + ".pad", isKey = key == base + ".key";
                if (!isPad && !isKey) continue;
                std::array<std::string, kMaxBinds> list{};
                size_t n = 0, start = 0;
                while (n < kMaxBinds && start <= value.size()) {
                    const size_t comma = value.find(',', start);
                    const std::string item = trim(value.substr(start, comma - start));
                    if (!item.empty()) list[n++] = item;
                    if (comma == std::string::npos) break;
                    start = comma + 1;
                }
                auto& b = g_bindings[player][size_t(c)][i];
                (isPad ? b.pad : b.key) = list;
            }
        }
    }
    // A file from before per-player bindings: players 2-4 start with player 1's buttons.
    for (uint32_t p = 1; p < kPlayers; ++p) {
        if (!saved[p]) g_bindings[p] = g_bindings[0];
    }
    // Until 2026-10-31 the keyboard was player 1's alone, and players 2-4 carried copies of player
    // 1's keys that nothing read. A key list identical to player 1's is such a copy: it is cleared,
    // or a player sharing the keyboard would move with player 1. (A player 2 deliberately bound to
    // exactly player 1's keys would also be cleared; sharing those keys can't work anyway.)
    for (uint32_t p = 1; p < kPlayers; ++p) {
        for (size_t c = 0; c < kAllContexts.size(); ++c) {
            for (size_t i = 0; i < g_bindings[p][c].size(); ++i) {
                if (g_bindings[p][c][i].key == g_bindings[0][c][i].key) g_bindings[p][c][i].key = {};
            }
        }
    }
    // Menu confirm / back keys still at the old default order (Enter / Backspace first) take the
    // new one; a list someone changed is left alone.
    bool migrated = false;
    for (auto& player : g_bindings) {
        for (auto& b : player[size_t(Context::Menu)]) {
            for (const auto& [oldFirst, oldSecond] : {std::pair{"enter", "z"}, std::pair{"backspace", "x"}}) {
                if (b.key[0] == oldFirst && b.key[1] == oldSecond) {
                    std::swap(b.key[0], b.key[1]);
                    migrated = true;
                }
            }
        }
    }
    if (migrated) Save();
}

// ---- Reading -----------------------------------------------------------------------------------

bool PadControlDown(SDL_Gamepad* pad, const PadControl& c) {
    if (c.kind == PadKind::Button) return SDL_GetGamepadButton(pad, SDL_GamepadButton(c.id));
    const int v = SDL_GetGamepadAxis(pad, SDL_GamepadAxis(c.id));
    const bool trigger = c.id == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || c.id == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
    const int threshold = trigger ? kTriggerThreshold : kStickThreshold;
    return c.kind == PadKind::AxisPositive ? v >= threshold : v <= -threshold;
}

std::vector<std::string> Parts(const std::string& binding) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= binding.size()) {
        const size_t plus = binding.find('+', start);
        out.push_back(binding.substr(start, plus - start));
        if (plus == std::string::npos) break;
        start = plus + 1;
    }
    return out;
}
bool IsCombo(const std::string& binding) { return binding.find('+') != std::string::npos; }

bool PadPartDown(SDL_Gamepad* pad, const std::string& part) {
    const PadControl* c = FindPad(part);
    return pad != nullptr && c != nullptr && PadControlDown(pad, *c);
}
bool KeyPartDown(const bool* keys, int numKeys, const std::string& part) {
    if (const int button = NameToMouse(part); button != 0) return (g_mouseButtons.load() & SDL_BUTTON_MASK(button)) != 0;
    const SDL_Scancode code = NameToKey(part);
    return keys != nullptr && code != SDL_SCANCODE_UNKNOWN && code < numKeys && keys[code];
}
// Every part down. An empty binding is never down.
bool PadBindingDown(SDL_Gamepad* pad, const std::string& binding) {
    if (binding.empty()) return false;
    for (const auto& part : Parts(binding)) {
        if (!PadPartDown(pad, part)) return false;
    }
    return true;
}
bool KeyBindingDown(const bool* keys, int numKeys, const std::string& binding) {
    if (binding.empty()) return false;
    for (const auto& part : Parts(binding)) {
        if (!KeyPartDown(keys, numKeys, part)) return false;
    }
    return true;
}

// A combination in one order, so "start+back" and "back+start" are the same binding: gamepad
// controls in kPadControls order, keys with Shift / Ctrl / Alt first and then by name.
std::string CanonicalCombo(std::vector<std::string> parts, bool key) {
    auto rank = [key](const std::string& part) {
        if (key) {
            if (part == "shift" || part == "ctrl" || part == "alt") return 0;
            return 1;
        }
        for (size_t i = 0; i < std::size(kPadControls); ++i) {
            if (part == kPadControls[i].name) return int(i);
        }
        return int(std::size(kPadControls));
    };
    std::stable_sort(parts.begin(), parts.end(), [&](const std::string& a, const std::string& b) {
        const int ra = rank(a), rb = rank(b);
        return ra != rb ? ra < rb : (key && a < b);
    });
    std::string out;
    for (const auto& part : parts) out += (out.empty() ? "" : "+") + part;
    return out;
}

// Connected pads in player order: the pad assigned to port 0 in the overlay first (if any), then
// the rest in SDL's order. Player N (Wii Remote channel N) is pads[N]; the keyboard is player 0's.
std::vector<SDL_Gamepad*> OrderedPads() {
    std::vector<SDL_Gamepad*> pads;
    SDL_Gamepad* first = nullptr;
    const s32 index = PADGetIndexForPort(0);
    if (index >= 0) first = PADGetSDLGamepadForIndex(static_cast<u32>(index));
    if (first) pads.push_back(first);
    int count = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&count)) {
        for (int i = 0; i < count; ++i) {
            SDL_Gamepad* p = SDL_GetGamepadFromID(ids[i]);
            if (p && p != first) pads.push_back(p);
        }
        SDL_free(ids);
    }
    return pads;
}

std::string PadGuid(SDL_Gamepad* pad) {
    char buf[33] = {};
    SDL_GUIDToString(SDL_GetJoystickGUID(SDL_GetGamepadJoystick(pad)), buf, int(sizeof(buf)));
    return buf;
}

// "pad:<guid>:<name>" -> guid / name.
std::string ChoiceGuid(const std::string& choice) {
    if (choice.rfind("pad:", 0) != 0) return {};
    return choice.substr(4, choice.find(':', 4) - 4);
}
std::string ChoiceName(const std::string& choice) {
    const size_t colon = choice.find(':', 4);
    return colon == std::string::npos ? std::string("Controller") : choice.substr(colon + 1);
}

// What drives each player this frame. Explicit choices are served first: a chosen pad is the first
// connected pad with that GUID that no earlier player took (two identical pads share a GUID, so
// those follow connection order). Then each "auto" player takes the next free pad in OrderedPads
// order. The keyboard goes to every player who chose it, and to player 1 on "auto"; players read
// their own keys, so sharing it works as long as their keys differ (players 2-4 start with none).
struct Device {
    bool keyboard = false;
    SDL_Gamepad* pad = nullptr;
};
std::array<Device, kPlayers> ResolveLocked() {
    std::array<Device, kPlayers> out{};
    std::vector<SDL_Gamepad*> free = OrderedPads();
    auto take = [&](size_t i) {
        SDL_Gamepad* p = free[i];
        free.erase(free.begin() + std::ptrdiff_t(i));
        return p;
    };
    for (uint32_t p = 0; p < kPlayers; ++p) {
        if (g_controller[p] == "keyboard") out[p].keyboard = true;
        const std::string guid = ChoiceGuid(g_controller[p]);
        if (guid.empty()) continue;
        for (size_t i = 0; i < free.size(); ++i) {
            if (PadGuid(free[i]) == guid) {
                out[p].pad = take(i);
                break;
            }
        }
    }
    for (uint32_t p = 0; p < kPlayers; ++p) {
        if (g_controller[p] != "auto") continue;
        if (p == 0) out[p].keyboard = true;
        if (!free.empty()) out[p].pad = take(0);
    }
    return out;
}


std::string GlyphNameForPad(const std::string& name) {
    if (name.rfind("dpad_", 0) == 0) return "dpad";
    if (name.rfind("lstick_", 0) == 0) return "lstick";
    if (name.rfind("rstick_", 0) == 0) return "rstick";
    return name;
}

std::string PadLabel(const std::string& name) {
    std::string out;
    for (const auto& part : Parts(name)) {
        const PadControl* c = FindPad(part);
        out += (out.empty() ? "" : " + ") + std::string(c != nullptr ? c->label : part.c_str());
    }
    return out;
}

// A combination's glyph names joined with '+' ("back+start", "left_shoulder+right_shoulder").
std::string GlyphNameForBinding(const std::string& binding) {
    std::string out;
    for (const auto& part : Parts(binding)) out += (out.empty() ? "" : "+") + GlyphNameForPad(part);
    return out;
}

// For a one-glyph prompt: the first single control in the list, else the first combination's
// first part.
const std::string* PromptBinding(const std::array<std::string, kMaxBinds>& list) {
    for (const auto& b : list) {
        if (!b.empty() && !IsCombo(b)) return &b;
    }
    for (const auto& b : list) {
        if (!b.empty()) return &b;
    }
    return nullptr;
}
std::string FirstPart(const std::string& binding) { return Parts(binding).front(); }

} // namespace

const char* ContextName(Context context) noexcept {
    switch (context) {
    case Context::Gameplay: return "gameplay";
    case Context::Map: return "map";
    default: return "menu";
    }
}

namespace {
// Whether a game object (fBase_c) of this profile is alive, from fManager_c's execute list: every
// created base is on it, also while the F10 menu stops its updates. The list is a cLineMg_c at
// 0x80377D34 (fManager_c's lists start at 0x80377D10, read by mainLoop 0x80162F50; execute is the
// one at +36): {first, last}. Each node is a fLiNdBaPr_c {prev, next, owner, order}; the owner's
// fBase_c::mProfName is the u16 at +8 (f_base.hpp: mUniqueID, mParam, mProfName). Read-only.
constexpr uint32_t kExecuteListAddr = NSMBW_VA(0x80377D34u);
uint32_t FindProfile(uint16_t profile) {
    uint32_t node = 0;
    Memory::TryRead32(kExecuteListAddr, node);
    for (uint32_t n = 0; node != 0 && n < 4096; ++n) {
        uint32_t owner = 0, next = 0, word = 0;
        if (!Memory::TryRead32(node + 8u, owner) || !Memory::TryRead32(node + 4u, next)) break;
        if (owner != 0 && Memory::TryRead32(owner + 8u, word) && (word >> 16) == profile) return owner;
        node = next;
    }
    return 0;
}
bool ProfileAlive(uint16_t profile, uint32_t* walked = nullptr) {
    uint32_t node = 0;
    Memory::TryRead32(kExecuteListAddr, node);
    uint32_t n = 0;
    bool found = false;
    for (; node != 0 && n < 4096; ++n) { // the cap only guards against a list caught mid-update
        uint32_t owner = 0, next = 0;
        if (!Memory::TryRead32(node + 8u, owner) || !Memory::TryRead32(node + 4u, next)) break;
        uint16_t prof = 0xFFFFu;
        if (owner != 0) {
            uint32_t word = 0;
            if (Memory::TryRead32(owner + 8u, word)) prof = uint16_t(word >> 16);
        }
        if (prof == profile) {
            found = true;
            break;
        }
        node = next;
    }
    if (walked) *walked = n;
    return found;
}
// MODEL_PLAY_MANAGER (f_profile_name.hpp: 729): the hint movie list, opened by hitting the hint
// block in the small course at the far left of World 1. It is a menu, but the course's Gameplay
// bindings applied there (2026-11-07: "just make it use the bindings for Menu").
constexpr uint16_t kProfileModelPlayManager = 729;

// Any scene: it is a course (scene 5), not the world map as first assumed.
// The manager exists for the whole hint course, so "open" is its state machine leaving the idle
// state: its current state ID (+0x88) is 0x809930B8 from the course start until the block is hit,
// then 0x809930F8 (opening), 0x80993138 / 0x80993478 (waiting / cursor moving), 0x80993538
// (closing), and 0x809930B8 again once the list is gone (NSMBW_DUMP_HINT_LIST run with screenshots,
// 2026-11-07). The state IDs are d_basesNP statics; the REL is linked at a fixed address
// (0x8076D680, nsmbw-d_basesNP.yml), so the idle one's address doesn't move.
constexpr uint32_t kHintListIdleState = NSMBW_VA(0x809930B8u);
bool HintListOpen() {
    static const bool off = std::getenv("NSMBW_NO_HINT_LIST_CONTEXT") != nullptr; // diagnostic A/B
    if (off) return false;
    const uint32_t obj = FindProfile(kProfileModelPlayManager);
    uint32_t state = 0;
    return obj != 0 && Memory::TryRead32(obj + 0x88u, state) && state != kHintListIdleState;
}
// NSMBW_DUMP_HINT_LIST=1 (diagnostic): every 30 calls from the KPAD frame, the words of the
// MODEL_PLAY_MANAGER object that changed, to find the one that says the list is on screen.
void DumpHintList() {
    static const bool dump = std::getenv("NSMBW_DUMP_HINT_LIST") != nullptr;
    if (!dump) return;
    static int n = 0;
    if (++n % 30 != 0) return;
    static std::array<uint32_t, 0x400> last{};
    static uint32_t lastObj = 0;
    const uint32_t obj = FindProfile(kProfileModelPlayManager);
    if (obj == 0) { lastObj = 0; return; }
    uint32_t state = 0, flags = 0;
    Memory::TryRead32(obj + 0x88u, state);
    Memory::TryRead32(obj + 0x98u, flags);
    std::fprintf(stderr, "[nsmbw][hintdump] n=%d obj=0x%08X +0x88=0x%08X +0x98=0x%08X changed:", n, obj, state, flags);
    for (uint32_t i = 0; i < last.size(); ++i) {
        uint32_t w = 0;
        Memory::TryRead32(obj + i * 4, w);
        if (obj == lastObj && w != last[i]) std::fprintf(stderr, " +0x%X=0x%X", i * 4, w);
        last[i] = w;
    }
    lastObj = obj;
    std::fprintf(stderr, "\n");
}

// NSMBW_LOG_CONTROLS: the menu-type objects alive (profiles 690..760: the 2D menus, windows and
// managers, f_profile_name.hpp), so a log shows which object a screen really is.
std::string AliveMenuProfiles() {
    std::string s;
    uint32_t node = 0;
    Memory::TryRead32(kExecuteListAddr, node);
    for (uint32_t n = 0; node != 0 && n < 4096; ++n) {
        uint32_t owner = 0, next = 0, word = 0;
        if (!Memory::TryRead32(node + 8u, owner) || !Memory::TryRead32(node + 4u, next)) break;
        if (owner != 0 && Memory::TryRead32(owner + 8u, word)) {
            const uint32_t prof = word >> 16;
            if (prof >= 690 && prof <= 760) s += " " + std::to_string(prof);
        }
        node = next;
    }
    return s;
}

// The hint movie list confirms with A, not 2: it opens from a block inside a small course (scene
// 5), where the Gameplay bindings applied and the developer found B (bubble = A) confirmed and Y
// (run = 1) went back (2026-11-07). Its back check is 0x800B53F0, which asks mPad's core remote for
// 1 (0x200; 1 | B with a Nunchuk). So while it is open the Menu actions are used, with 2 and A
// swapped: confirm (normally 2) is sent as A, "A button" as 2; back stays 1. ListBit applies the
// swap to what is sent; the prompt glyphs use the same swap (it is its own inverse) to find the
// key of the action that sends the button the game shows.
uint32_t ListBit(uint32_t bits) {
    uint32_t out = bits & ~(kWpad2 | kWpadA);
    if (bits & kWpad2) out |= kWpadA;
    if (bits & kWpadA) out |= kWpad2;
    return out;
}
uint32_t ListBitInverse(uint32_t bit) { return ListBit(bit); }

// NSMBW_TEST_INPUT: scripted presses for test runs, as player 1's action bits (the Wii button an
// action normally sends, before the hint-list swap), so they take the same path as a bound key.
// Entries joined with ',': <scene>.<visit>@<start>+<frames>=<hex bits>[/<period>:<on>], e.g.
// "3.1@120+4=8" taps screen-left 120 frames into the first world-map visit, and
// "5.2@60+600=104/40:20" holds right (0x4) and 2 (0x100) for 20 of every 40 frames - the pulse
// applies to all the bits of that entry - in the second course visit (the title is visit 1).
// An entry starting "p<N>:" is player N's instead (e.g. "p2:3.1@300+4=100" presses 2 for player 2);
// a player named there counts as connected (NsmbwControlsPlayerCount), so the game reads them.
struct TestInput {
    uint32_t player = 0; // channel
    uint32_t scene = 0, visit = 0;
    int start = 0, frames = 0, period = 0, on = 0;
    uint32_t bits = 0;
};
const std::vector<TestInput>& TestInputScript() {
    static const std::vector<TestInput> script = [] {
        std::vector<TestInput> v;
        const char* s = std::getenv("NSMBW_TEST_INPUT");
        while (s && *s) {
            TestInput t;
            int used = 0;
            unsigned player = 0;
            if (std::sscanf(s, "p%u:%n", &player, &used) == 1 && player >= 1 && player <= 4) {
                t.player = player - 1;
                s += used;
            }
            used = 0;
            if (std::sscanf(s, "%u.%u@%d+%d=%x%n", &t.scene, &t.visit, &t.start, &t.frames, &t.bits, &used) < 5) break;
            s += used;
            if (*s == '/') {
                if (std::sscanf(s, "/%d:%d%n", &t.period, &t.on, &used) < 2) break;
                s += used;
            }
            v.push_back(t);
            if (*s == ',') ++s;
        }
        return v;
    }();
    return script;
}
uint32_t TestInputPlayers() { // 1 + the highest scripted channel, 0 when there is no script
    uint32_t n = 0;
    for (const auto& t : TestInputScript()) n = std::max(n, t.player + 1);
    return n;
}
// Called once per channel per frame; the scene / frame clock advances on channel 0's call.
uint32_t TestInputBits(uint32_t chan) {
    const auto& script = TestInputScript();
    if (script.empty()) return 0;
    static uint32_t scene = 0xFFFFFFFFu;
    static std::map<uint32_t, uint32_t> visits;
    static int frame = 0;
    if (chan == 0) {
        if (g_nsmbwCurrentSceneProfile != scene) {
            scene = g_nsmbwCurrentSceneProfile;
            ++visits[scene];
            frame = 0;
        }
        ++frame;
    }
    uint32_t bits = 0;
    for (const auto& t : script) {
        if (t.player != chan) continue;
        if (t.scene != scene || t.visit != visits[scene] || frame < t.start || frame >= t.start + t.frames) continue;
        if (t.period > 0 && (frame - t.start) % t.period >= t.on) continue;
        bits |= t.bits;
    }
    return bits;
}
} // namespace

Context CurrentContext() noexcept {
    uint32_t stop = 0, mode = 0;
    Memory::TryRead32(kGameStopAddr, stop);
    // NSMBW_LOG_CONTROLS: report game-stop word changes (verifies the pause flag address).
    static const bool log = std::getenv("NSMBW_LOG_CONTROLS") != nullptr;
    static uint32_t lastStop = 0xFFFFFFFFu;
    if (log && stop != lastStop) {
        std::fprintf(stderr, "[nsmbw][controls] game-stop word 0x%08X -> 0x%08X (scene %u)\n", lastStop, stop,
                     g_nsmbwCurrentSceneProfile);
        lastStop = stop;
    }
    const uint32_t profile = g_nsmbwCurrentSceneProfile;
    const bool hintList = HintListOpen();
    if (log) { // a few times a second: is the hint list's object alive, and which menus are
        static int n = 0;
        static bool last = false;
        if (++n % 240 == 0 || hintList != last) {
            std::fprintf(stderr, "[nsmbw][controls] scene=%u hintList=%d stop=0x%X menus:%s\n", profile, hintList ? 1 : 0,
                         stop, AliveMenuProfiles().c_str());
        }
        last = hintList;
    }
    if (hintList) return Context::Menu;
    if (profile == kProfileWorldMap) {
        static bool lastHintList = false;
        if (log) {
            // Once a second: whether the walk finds the map scene's own base (profile 3), proof
            // that the list address and layout are right, and the hint list's state.
            static int n = 0;
            if (++n % 240 == 0 || hintList != lastHintList) {
                uint32_t walked = 0, total = 0;
                const bool map = ProfileAlive(uint16_t(kProfileWorldMap), &walked);
                ProfileAlive(0xFFFFu, &total); // no such profile: walks the whole list
                std::fprintf(stderr, "[nsmbw][controls] map: hint movie list %s, map base %s (%u nodes before it, %u in the list)\n",
                             hintList ? "open" : "closed", map ? "found" : "NOT found", walked, total);
            }
        }
        lastHintList = hintList;
        return (stop & kGameStopPauseMask) ? Context::Menu : Context::Map;
    }
    if (profile == kProfileStage) {
        Memory::TryRead32(kGameModeAddr, mode);
        if (mode == kGameModeTitle || mode == kGameModeTitleReplay) return Context::Menu;
        return (stop & kGameStopPauseMask) ? Context::Menu : Context::Gameplay;
    }
    return Context::Menu;
}

std::string GamepadGlyphFor(uint32_t wpadBit) {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    const Context c = CurrentContext();
    if (c == Context::Menu && HintListOpen()) wpadBit = ListBitInverse(wpadBit);
    const auto& defs = ActionsFor(c);
    for (size_t i = 0; i < defs.size(); ++i) {
        if (defs[i].wpad != wpadBit) continue;
        if (const std::string* b = PromptBinding(g_bindings[0][size_t(c)][i].pad)) return GlyphNameForPad(FirstPart(*b));
    }
    return "";
}

std::string MenuActionForButton(uint32_t pad, int button) {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    // The player this pad drives; player 1's bindings for a pad nobody uses.
    size_t player = 0;
    const auto devices = ResolveLocked();
    for (size_t p = 0; p < kPlayers; ++p) {
        if (devices[p].pad != nullptr && SDL_GetGamepadID(devices[p].pad) == pad) {
            player = p;
            break;
        }
    }
    const auto& defs = ActionsFor(Context::Menu);
    for (size_t i = 0; i < defs.size(); ++i) {
        for (const auto& name : g_bindings[player][size_t(Context::Menu)][i].pad) {
            const PadControl* c = name.empty() || IsCombo(name) ? nullptr : FindPad(name);
            if (c != nullptr && c->kind == PadKind::Button && c->id == button) return defs[i].id;
        }
    }
    return "";
}

std::string MenuActionForKey(int scancode) {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    const std::string name = KeyToName(SDL_Scancode(scancode));
    const auto& defs = ActionsFor(Context::Menu);
    for (size_t i = 0; i < defs.size(); ++i) {
        for (const auto& k : g_bindings[0][size_t(Context::Menu)][i].key) {
            if (k == name) return defs[i].id;
        }
    }
    return "";
}

std::string MenuPromptGlyph(const char* action, bool key, Context context) {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    const auto& defs = ActionsFor(context);
    for (size_t i = 0; i < defs.size(); ++i) {
        if (std::strcmp(defs[i].id, action) != 0) continue;
        const Binding& b = g_bindings[0][size_t(context)][i];
        if (const std::string* name = PromptBinding(key ? b.key : b.pad)) {
            return key ? FirstPart(*name) : GlyphNameForPad(FirstPart(*name));
        }
    }
    return "";
}

std::string KeyGlyphFor(uint32_t wpadBit) {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    const Context c = CurrentContext();
    if (c == Context::Menu && HintListOpen()) wpadBit = ListBitInverse(wpadBit);
    const auto& defs = ActionsFor(c);
    for (size_t i = 0; i < defs.size(); ++i) {
        if (defs[i].wpad != wpadBit) continue;
        if (const std::string* b = PromptBinding(g_bindings[0][size_t(c)][i].key)) {
            const std::string k = FirstPart(*b);
            // A d-pad prompt bound to an arrow key shows the whole arrow cluster.
            if (k == "up" || k == "down" || k == "left" || k == "right") return "arrows";
            return k;
        }
    }
    return "";
}

// The options menu's capture: every control pressed while it waits joins the binding, which is
// stored once they are all released (one control, or a combination of up to three).
void CaptureCombo(const SDL_Event& e) {
    std::string down, up;
    std::vector<std::string> upAll; // an axis back near the centre releases both directions
    if (g_capture.key) {
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) down = KeyToName(e.key.scancode);
        if (e.type == SDL_EVENT_KEY_UP) up = KeyToName(e.key.scancode);
        // A mouse button joins a key binding too. The click that opened this capture (on the
        // slot) came in an earlier event batch, before the capture began; its release only ends
        // nothing, since it was never held here.
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) down = MouseToName(e.button.button);
        if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) up = MouseToName(e.button.button);
    } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
        for (const auto& c : kPadControls) {
            if (c.kind == PadKind::Button && c.id == e.gbutton.button) {
                (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? down : up) = c.name;
            }
        }
    } else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        for (const auto& c : kPadControls) {
            if (c.kind == PadKind::Button || c.id != e.gaxis.axis) continue;
            const bool positive = c.kind == PadKind::AxisPositive;
            if (e.gaxis.value > 20000 ? positive : e.gaxis.value < -20000 && !positive) down = c.name;
            else if (e.gaxis.value > -8000 && e.gaxis.value < 8000) upAll.push_back(c.name);
        }
    }
    if (!down.empty() && !g_capture.held.count(down)) {
        g_capture.held.insert(down);
        if (g_capture.pressed.size() < 3 &&
            std::find(g_capture.pressed.begin(), g_capture.pressed.end(), down) == g_capture.pressed.end()) {
            g_capture.pressed.push_back(down);
        }
    }
    if (!up.empty()) upAll.push_back(up);
    bool released = false;
    for (const auto& name : upAll) released |= g_capture.held.erase(name) > 0;
    if (!released || !g_capture.held.empty() || g_capture.pressed.empty()) return;
    auto& b = g_bindings[g_capture.player][size_t(g_capture.context)][g_capture.action];
    (g_capture.key ? b.key : b.pad)[g_capture.slot] = CanonicalCombo(g_capture.pressed, g_capture.key);
    g_capture.active = false;
    Save();
}

void HandleEvents(const AuroraEvent* events) noexcept {
    // Mouse buttons held, for bindings that use them (every batch, capturing or not).
    for (const AuroraEvent* ev = events; ev != nullptr && ev->type != AURORA_NONE; ++ev) {
        if (ev->type != AURORA_SDL_EVENT) continue;
        const SDL_Event& e = ev->sdl;
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) g_mouseButtons.fetch_or(SDL_BUTTON_MASK(e.button.button));
        else if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) g_mouseButtons.fetch_and(~SDL_BUTTON_MASK(e.button.button));
        else if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) g_mouseButtons.store(0); // a release we won't see
    }
    std::lock_guard lock(g_mutex);
    if (!g_capture.active) return;
    for (const AuroraEvent* ev = events; ev != nullptr && ev->type != AURORA_NONE; ++ev) {
        if (ev->type != AURORA_SDL_EVENT) continue;
        const SDL_Event& e = ev->sdl;
        // Esc cancels and Delete clears, but only as the first key: once something is held they
        // can be part of a combination.
        if (g_capture.optionsMenu && !(g_capture.pressed.empty() && e.type == SDL_EVENT_KEY_DOWN &&
                                       (e.key.scancode == SDL_SCANCODE_ESCAPE || e.key.scancode == SDL_SCANCODE_DELETE))) {
            CaptureCombo(e);
            if (!g_capture.active) return;
            continue;
        }
        std::string captured;
        if (g_capture.optionsMenu && e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat &&
            (e.key.scancode == SDL_SCANCODE_ESCAPE || e.key.scancode == SDL_SCANCODE_DELETE)) {
            if (e.key.scancode == SDL_SCANCODE_ESCAPE) { // cancel: keep what was there
                g_capture.active = false;
                return;
            }
            captured = ""; // Delete: clear the slot
        } else if (g_capture.key && e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && !MouseToName(e.button.button).empty()) {
            captured = MouseToName(e.button.button);
        } else if (g_capture.key && e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
            if (e.key.scancode == SDL_SCANCODE_F10 && !g_capture.optionsMenu) continue; // the F10 bar's own key
            captured = e.key.scancode == SDL_SCANCODE_ESCAPE && g_capture.slot > 0 ? "" : KeyToName(e.key.scancode);
        } else if (!g_capture.key && e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
            for (const auto& c : kPadControls) {
                if (c.kind == PadKind::Button && c.id == e.gbutton.button) captured = c.name;
            }
        } else if (!g_capture.key && e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION &&
                   (e.gaxis.value > 20000 || e.gaxis.value < -20000)) {
            for (const auto& c : kPadControls) {
                if (c.kind == PadKind::Button || c.id != e.gaxis.axis) continue;
                if ((c.kind == PadKind::AxisPositive) == (e.gaxis.value > 0)) captured = c.name;
            }
        } else {
            continue;
        }
        if (!g_capture.key && e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && captured.empty()) continue;
        auto& b = g_bindings[g_capture.player][size_t(g_capture.context)][g_capture.action];
        (g_capture.key ? b.key : b.pad)[g_capture.slot] = captured;
        g_capture.active = false;
        Save();
        return;
    }
}

void DrawMenu() noexcept {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    if (!ImGui::BeginMenu("NSMBW controls")) return;
    ImGui::TextDisabled("Player 1's buttons (others: F10 options menu). Current: %s. Click a slot, then press the "
                        "button or key.", ContextName(CurrentContext()));
    // Tabs rather than a third menu level: a nested popup opened over its parent, and the parent
    // kept the mouse wherever they overlapped, so the top rows could not be clicked.
    if (!ImGui::BeginTabBar("contexts")) {
        ImGui::EndMenu();
        return;
    }
    for (Context c : {Context::Gameplay, Context::Map, Context::Menu}) {
        const char* title = c == Context::Gameplay ? "In a course" : c == Context::Map ? "World map" : "Menus";
        if (!ImGui::BeginTabItem(title)) continue;
        const auto& defs = ActionsFor(c);
        if (ImGui::BeginTable("binds", 5, ImGuiTableFlags_SizingFixedFit)) {
            for (size_t i = 0; i < defs.size(); ++i) {
                auto& b = g_bindings[0][size_t(c)][i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(defs[i].label);
                for (int col = 0; col < 4; ++col) {
                    const bool key = col >= 2;
                    const size_t slot = size_t(col % 2);
                    const std::string& v = (key ? b.key : b.pad)[slot];
                    const bool waiting = g_capture.active && g_capture.context == c && g_capture.action == i &&
                                         g_capture.key == key && g_capture.slot == slot;
                    std::string text = waiting ? (key ? "press a key..." : "press a button...")
                                               : v.empty() ? "-" : key ? v : PadLabel(v);
                    text += "##" + std::to_string(i) + "_" + std::to_string(col);
                    ImGui::TableNextColumn();
                    if (ImGui::Button(text.c_str())) {
                        g_capture = Capture{true, c, i, slot, key};
                    }
                    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) { // right-click clears a slot
                        (key ? b.key : b.pad)[slot].clear();
                        g_capture.active = false;
                        Save();
                    }
                }
            }
            ImGui::EndTable();
        }
        ImGui::TextDisabled("Right-click a slot to clear it.");
        if (ImGui::Button("Reset to defaults")) {
            SetDefaults(0, c);
            g_capture.active = false;
            Save();
        }
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
    ImGui::EndMenu();
}

std::vector<BoundAction> Bindings(uint32_t player, Context context) {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    std::vector<BoundAction> out;
    if (player >= kPlayers) return out;
    const auto& defs = ActionsFor(context);
    for (size_t i = 0; i < defs.size(); ++i) {
        BoundAction a;
        a.label = defs[i].label;
        // "Jump (2)" -> "Jump": the Wii button in brackets is for the F10 bar's table.
        if (const size_t bracket = a.label.rfind(" ("); bracket != std::string::npos && a.label.back() == ')') {
            a.label.erase(bracket);
        }
        const auto& b = g_bindings[player][size_t(context)][i];
        for (size_t s = 0; s < kBindSlots && s < kMaxBinds; ++s) {
            a.pads[s] = b.pad[s].empty() ? "" : GlyphNameForBinding(b.pad[s]);
            a.keys[s] = b.key[s];
        }
        out.push_back(std::move(a));
    }
    return out;
}

std::string OptionsActionFor(const SDL_Event& e) {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    // What is held, per device (0 = keyboard, else the pad's SDL id + 1), as seen through events.
    // A combination counts only on the event that completes it. Checking SDL's live state instead
    // let - and + pressed in the same instant complete Back + Start twice, once per button's event,
    // so the menu opened and closed at once (developer report, 2026-10-31).
    static std::map<uint32_t, std::set<std::string>> held;
    std::string pressed;
    uint32_t device = 0;
    SDL_Gamepad* pad = nullptr;
    if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) {
        if (e.key.repeat) return "";
        const std::string name = KeyToName(e.key.scancode);
        if (e.type == SDL_EVENT_KEY_UP) {
            held[0].erase(name);
            return "";
        }
        pressed = name;
    } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
        device = uint32_t(e.gbutton.which) + 1;
        std::string name;
        for (const auto& c : kPadControls) {
            if (c.kind == PadKind::Button && c.id == e.gbutton.button) name = c.name;
        }
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
            held[device].erase(name);
            return "";
        }
        pressed = name;
        pad = SDL_GetGamepadFromID(e.gbutton.which);
    } else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        device = uint32_t(e.gaxis.which) + 1;
        // A stick direction or trigger is held past 20000 and released back inside 8000.
        for (const auto& c : kPadControls) {
            if (c.kind == PadKind::Button || c.id != e.gaxis.axis) continue;
            const bool positive = c.kind == PadKind::AxisPositive;
            const bool past = positive ? e.gaxis.value > 20000 : e.gaxis.value < -20000;
            if (past && !held[device].count(c.name)) pressed = c.name;
            else if (!past && e.gaxis.value > -8000 && e.gaxis.value < 8000) held[device].erase(c.name);
        }
        pad = SDL_GetGamepadFromID(e.gaxis.which);
    }
    if (pressed.empty()) return "";
    auto& down = held[device];
    if (down.count(pressed)) return ""; // already held: no new press
    down.insert(pressed);
    if (g_capture.active) return "";
    // A release can be missed (the window lost focus): drop anything SDL no longer reports down.
    int numKeys = 0;
    const bool* keys = device == 0 ? SDL_GetKeyboardState(&numKeys) : nullptr;
    for (auto it = down.begin(); it != down.end();) {
        const bool live = *it == pressed || (device == 0 ? KeyPartDown(keys, numKeys, *it) : PadPartDown(pad, *it));
        it = live ? std::next(it) : down.erase(it);
    }
    // Keys use player 1's bindings, a pad those of the player it drives.
    size_t player = 0;
    if (pad != nullptr) {
        const auto devices = ResolveLocked();
        for (size_t p = 0; p < kPlayers; ++p) {
            if (devices[p].pad == pad) player = p;
        }
    }
    const auto& defs = ActionsFor(Context::Options);
    for (size_t i = 0; i < defs.size(); ++i) {
        const Binding& b = g_bindings[player][size_t(Context::Options)][i];
        for (const auto& binding : device == 0 ? b.key : b.pad) {
            if (binding.empty()) continue;
            const auto parts = Parts(binding);
            if (std::find(parts.begin(), parts.end(), pressed) == parts.end()) continue;
            bool all = true;
            for (const auto& part : parts) all &= down.count(part) > 0;
            if (all) return defs[i].id;
        }
    }
    return "";
}

void StartCapture(uint32_t player, Context context, size_t action, bool key, size_t slot) {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    if (player >= kPlayers || action >= ActionsFor(context).size() || slot >= kMaxBinds) return;
    g_capture = Capture{true, context, action, slot, key, player, true, {}, {}};
}

bool Capturing() noexcept {
    std::lock_guard lock(g_mutex);
    return g_capture.active;
}

void CancelCapture() noexcept {
    std::lock_guard lock(g_mutex);
    g_capture.active = false;
}

void ClearBinding(uint32_t player, Context context, size_t action, bool key, size_t slot) {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    if (player >= kPlayers || action >= ActionsFor(context).size() || slot >= kMaxBinds) return;
    auto& b = g_bindings[player][size_t(context)][action];
    (key ? b.key : b.pad)[slot].clear();
    Save();
}

void ResetBindings(uint32_t player, Context context) {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    if (player >= kPlayers) return;
    SetDefaults(player, context);
    g_capture.active = false;
    Save();
}

namespace {
std::string GamepadName(SDL_Gamepad* pad) {
    const char* name = SDL_GetGamepadName(pad);
    return name != nullptr && name[0] != '\0' ? name : "Controller";
}
} // namespace

std::string PlayerControllerName(uint32_t chan) {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    if (chan >= kPlayers) return {};
    const Device d = ResolveLocked()[chan];
    if (d.pad != nullptr) return d.keyboard ? "Keyboard + " + GamepadName(d.pad) : GamepadName(d.pad);
    return d.keyboard ? "Keyboard" : "";
}

std::vector<ControllerChoice> ControllerChoices(uint32_t chan) {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    std::vector<ControllerChoice> out{{"auto", nsmbw_menu_text::T("Automatic")}, {"keyboard", nsmbw_menu_text::T("Keyboard")}};
    std::vector<std::string> seen;
    for (SDL_Gamepad* p : OrderedPads()) {
        const std::string guid = PadGuid(p);
        if (std::find(seen.begin(), seen.end(), guid) != seen.end()) continue; // identical pads: one entry
        seen.push_back(guid);
        const std::string name = GamepadName(p);
        out.push_back({"pad:" + guid + ":" + name, name});
    }
    // A chosen pad that isn't connected stays in the list, so the choice isn't lost by looking.
    if (chan < kPlayers) {
        const std::string guid = ChoiceGuid(g_controller[chan]);
        if (!guid.empty() && std::find(seen.begin(), seen.end(), guid) == seen.end()) {
            out.push_back({g_controller[chan], ChoiceName(g_controller[chan]) + nsmbw_menu_text::T(" (not connected)")});
        }
    }
    out.push_back({"none", nsmbw_menu_text::T("None")});
    return out;
}

int ControllerChoiceIndex(uint32_t chan) {
    const auto choices = ControllerChoices(chan);
    std::lock_guard lock(g_mutex);
    if (chan >= kPlayers) return 0;
    const std::string guid = ChoiceGuid(g_controller[chan]);
    for (size_t i = 0; i < choices.size(); ++i) {
        if (guid.empty() ? choices[i].id == g_controller[chan] : ChoiceGuid(choices[i].id) == guid) return int(i);
    }
    return 0;
}

void SetControllerChoice(uint32_t chan, const std::string& id) {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    if (chan >= kPlayers) return;
    g_controller[chan] = id;
    Save();
}

int GyroTiltRange(uint32_t player) {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    return player < kPlayers ? g_gyroRange[player] : 0;
}

void SetGyroTiltRange(uint32_t player, int degrees) {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    if (player >= kPlayers) return;
    g_gyroRange[player] = degrees > 0 ? std::clamp(degrees, kGyroRangeMin, kGyroRangeMax) : 0;
    Save();
}

bool HasMotionSensor(uint32_t player) {
    std::lock_guard lock(g_mutex);
    LoadLocked();
    if (player >= kPlayers) return false;
    SDL_Gamepad* pad = ResolveLocked()[player].pad;
    return pad != nullptr && SDL_GamepadHasSensor(pad, SDL_SENSOR_ACCEL);
}

} // namespace nsmbw_controls

// Players with a controller: 1 (keyboard) or the number of connected gamepads, at most 4.
extern "C" uint32_t NsmbwControlsPlayerCount() {
    using namespace nsmbw_controls;
    std::lock_guard lock(g_mutex);
    LoadLocked();
    // Remotes 1..N are reported connected, so N is the last player with a device (at least 1).
    const auto devices = ResolveLocked();
    uint32_t count = 1;
    for (uint32_t p = 0; p < kPlayers; ++p) {
        if (devices[p].keyboard || devices[p].pad != nullptr) count = p + 1;
    }
    return std::max(count, TestInputPlayers()); // NSMBW_TEST_INPUT's "p<N>:" players
}

// True while the pause window's Restart is under way (projects/nsmbw/native/nsmbw_practice.cpp):
// no player input from the press until the course is back.
extern "C" bool NsmbwRestartBlocksInput();

// Whether a mouse button (SDL_BUTTON_*) is part of any player's binding in the current context: the
// mouse-in-menus driver (nsmbw_menu_mouse.cpp) then leaves that button alone, so one click doesn't
// both press the bound action and click a menu button.
extern "C" bool NsmbwControlsMouseButtonBound(int button) {
    using namespace nsmbw_controls;
    const std::string name = MouseToName(uint8_t(button));
    if (name.empty()) return false;
    const Context c = CurrentContext();
    std::lock_guard lock(g_mutex);
    for (uint32_t p = 0; p < kPlayers; ++p) {
        for (const auto& b : g_bindings[p][size_t(c)]) {
            for (const auto& binding : b.key) {
                for (const auto& part : Parts(binding)) {
                    if (part == name) return true;
                }
            }
        }
    }
    return false;
}

extern "C" uint32_t NsmbwControlsReadWpad(uint32_t chan) {
    using namespace nsmbw_controls;
    if (settings_overlay::InputBlocked() || NsmbwRestartBlocksInput()) return 0;
    std::lock_guard lock(g_mutex);
    LoadLocked();
    if (g_capture.active) return 0; // a rebind press must not also reach the game
    const Context c = CurrentContext();
    const auto& defs = ActionsFor(c);
    const auto& binds = g_bindings[chan < kPlayers ? chan : 0][size_t(c)];
    const Device device = chan < kPlayers ? ResolveLocked()[chan] : Device{};
    int numKeys = 0;
    const bool* keys = device.keyboard ? SDL_GetKeyboardState(&numKeys) : nullptr;

    // Controls that are part of a combination, in this context or the options menu's (Back + Start
    // must not leak - and + to the game). "p:" pad / "k:" key names.
    auto& combo = g_combo[chan < kPlayers ? chan : 0];
    std::set<std::string> members;
    auto collect = [&](const std::vector<Binding>& list) {
        for (const auto& b : list) {
            for (const auto& name : b.pad) {
                if (!IsCombo(name)) continue;
                for (const auto& part : Parts(name)) members.insert("p:" + part);
                if (PadBindingDown(device.pad, name)) {
                    for (const auto& part : Parts(name)) combo.latched.insert("p:" + part);
                }
            }
            for (const auto& name : b.key) {
                if (!IsCombo(name)) continue;
                for (const auto& part : Parts(name)) members.insert("k:" + part);
                if (KeyBindingDown(keys, numKeys, name)) {
                    for (const auto& part : Parts(name)) combo.latched.insert("k:" + part);
                }
            }
        }
    };
    collect(binds);
    collect(g_bindings[chan < kPlayers ? chan : 0][size_t(Context::Options)]);
    for (const auto& m : members) {
        const bool isDown = m[0] == 'p' ? PadPartDown(device.pad, m.substr(2)) : KeyPartDown(keys, numKeys, m.substr(2));
        if (isDown) {
            ++combo.downFrames[m];
        } else {
            combo.downFrames.erase(m);
            combo.latched.erase(m);
        }
    }
    // A single control counts unless it is a combination member that is still in its grace frames
    // or was used by a combination and not yet released.
    auto singleCounts = [&](const std::string& m) {
        if (!members.count(m)) return true;
        return !combo.latched.count(m) && combo.downFrames[m] >= kComboGraceFrames;
    };

    uint32_t out = 0;
    for (size_t i = 0; i < defs.size(); ++i) {
        bool down = false;
        for (const auto& name : binds[i].pad) {
            if (IsCombo(name)) down |= PadBindingDown(device.pad, name);
            else if (PadBindingDown(device.pad, name) && singleCounts("p:" + name)) down = true;
        }
        for (const auto& name : binds[i].key) {
            if (IsCombo(name)) down |= KeyBindingDown(keys, numKeys, name);
            else if (KeyBindingDown(keys, numKeys, name) && singleCounts("k:" + name)) down = true;
        }
        if (down) out |= defs[i].wpad;
    }
    out |= TestInputBits(chan);
    out |= NsmbwMenuMouseBits(chan); // the mouse in the game's own menus (nsmbw_menu_mouse.cpp)
    // Shaking a controller with motion tilt on spins like the shake button (GyroTiltLocked).
    if (c == Context::Gameplay && MotionShakeLocked(chan)) out |= kHostShake;
    if (chan == 0) DumpHintList();
    const uint32_t actions = out;
    const bool hintList = c == Context::Menu && HintListOpen();
    if (hintList) out = ListBit(out);
    // NSMBW_LOG_CONTROLS: every change of a player's buttons, with what decided them.
    static const bool log = std::getenv("NSMBW_LOG_CONTROLS") != nullptr;
    static std::array<uint32_t, kPlayers> lastOut{};
    if (log && chan < kPlayers && out != lastOut[chan]) {
        uint32_t stop = 0;
        Memory::TryRead32(kGameStopAddr, stop);
        std::fprintf(stderr,
                     "[nsmbw][controls] p%u scene=%u context=%s stop=0x%X hintList=%d actions=0x%04X sent=0x%04X menus:%s\n",
                     chan + 1, g_nsmbwCurrentSceneProfile, ContextName(c), stop, hintList ? 1 : 0, actions, out,
                     AliveMenuProfiles().c_str());
        lastOut[chan] = out;
    }
    return out;
}

namespace nsmbw_controls {
namespace {

// ---- Motion tilt -------------------------------------------------------------------------------
// A controller with an accelerometer (Switch Pro, Joy-Con, DualShock 4, DualSense, Steam; not
// Xbox) can tilt the remote by being rolled like a steering wheel. The accelerometer is used, not
// the gyro: at rest it measures gravity, which gives the absolute angle the game wants (a real
// remote's tilt is gravity too, KPAD acc_vertical), where the gyro measures turning speed and
// adding that up drifts. SDL's axes for a pad held in front of you: +X right, +Y up, +Z toward the
// player, in m/s^2, and at rest the sensor reads +g "up". Rolled right (right side down) by theta,
// the pad's +X axis points down-right, so the reading along X is -g*sin(theta): roll =
// asin(-x / |a|). Dividing by |a| makes it independent of how far the pad is tipped toward you.
// The sign is from SDL's documented axes and is NOT yet confirmed on a tilt platform.
// Movement (a jolt) also shows in the reading; the smoothing below and the KPAD override's
// 0.25-per-tick easing keep a bump from flicking a platform.
struct GyroState {
    SDL_Gamepad* pad = nullptr; // the pad this state belongs to; reset when the player's pad changes
    bool enabled = false;       // SDL_SetGamepadSensorEnabled(ACCEL) succeeded on it
    bool noSensor = false;      // it has no accelerometer; stop asking
    float smoothed = 0.0f;      // -1 .. +1
    uint32_t logFrame = 0;
    int shakeHold = 0;     // frames left reporting a shake (kHostShake held)
    int shakeCooldown = 0; // frames before another shake can start
};
std::array<GyroState, kPlayers> g_gyro;

// Shake: a controller at rest reads 1 g (9.81 m/s^2) in total; shaking adds its own acceleration.
// A total more than kShakeAccel away from 1 g holds kHostShake for kShakeHoldFrames, which the KPAD
// override turns into its usual acc.y burst, so the game's own detector decides the spin as for the
// shake button. Pressing buttons moves a pad by ~0.3 g, a deliberate shake by 2-3 g. The cooldown
// keeps one long shake from becoming a chain of spins (the game adds its own cooldown too). The same
// deviation also pauses tilt: while the pad is shaken, the direction of "gravity" is meaningless.
constexpr float kGravity = 9.80665f;
constexpr float kShakeAccel = 1.0f * kGravity;
constexpr float kTiltHoldAccel = 0.3f * kGravity;
constexpr int kShakeHoldFrames = 4, kShakeCooldownFrames = 20;

bool MotionShakeLocked(uint32_t chan) { return chan < kPlayers && g_gyro[chan].shakeHold > 0; }

int GyroRangeLocked(uint32_t chan) {
    // NSMBW_GYRO_TILT=<degrees> turns it on for every player without touching the saved file (tests).
    static const int env = [] {
        const char* v = std::getenv("NSMBW_GYRO_TILT");
        const int d = v ? std::atoi(v) : 0;
        return d > 0 ? std::clamp(d, kGyroRangeMin, kGyroRangeMax) : 0;
    }();
    return env > 0 ? env : g_gyroRange[chan];
}

float GyroTiltLocked(uint32_t chan, SDL_Gamepad* pad) {
    static const bool log = std::getenv("NSMBW_LOG_GYRO") != nullptr;
    if (chan >= kPlayers) return 0.0f;
    GyroState& s = g_gyro[chan];
    if (s.pad != pad) {
        // Not disabling the old pad's sensor: it may have been disconnected and closed.
        s = GyroState{};
        s.pad = pad;
    }
    const int range = GyroRangeLocked(chan);
    if (pad == nullptr || s.noSensor) return 0.0f;
    if (range <= 0) {
        if (s.enabled) SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_ACCEL, false); // saves battery
        s.enabled = false;
        s.smoothed = 0.0f;
        return 0.0f;
    }
    if (!s.enabled) {
        if (!SDL_GamepadHasSensor(pad, SDL_SENSOR_ACCEL)) {
            s.noSensor = true;
            if (log) std::fprintf(stderr, "[nsmbw][gyro] P%u %s: no accelerometer\n", chan + 1, SDL_GetGamepadName(pad));
            return 0.0f;
        }
        s.enabled = SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_ACCEL, true);
        if (log) {
            std::fprintf(stderr, "[nsmbw][gyro] P%u %s: accelerometer %s (%.0f Hz), full tilt at %d deg\n", chan + 1,
                         SDL_GetGamepadName(pad), s.enabled ? "on" : "failed to turn on",
                         SDL_GetGamepadSensorDataRate(pad, SDL_SENSOR_ACCEL), range);
        }
        if (!s.enabled) {
            s.noSensor = true;
            return 0.0f;
        }
    }
    float a[3] = {};
    if (!SDL_GetGamepadSensorData(pad, SDL_SENSOR_ACCEL, a, 3)) return s.smoothed;
    const float mag = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    if (mag < 1.0f) return s.smoothed; // no sample yet (all zero), or free fall
    const float jolt = std::fabs(mag - kGravity);
    if (s.shakeHold > 0) --s.shakeHold;
    if (s.shakeCooldown > 0) --s.shakeCooldown;
    if (jolt > kShakeAccel && s.shakeCooldown == 0) {
        s.shakeHold = kShakeHoldFrames;
        s.shakeCooldown = kShakeCooldownFrames;
        if (log) std::fprintf(stderr, "[nsmbw][gyro] P%u shake |a|=%.1f m/s^2\n", chan + 1, mag);
    }
    if (jolt > kTiltHoldAccel) return s.smoothed; // moving: keep the last tilt
    const float roll = std::asin(std::clamp(-a[0] / mag, -1.0f, 1.0f)) * 57.29578f; // degrees, + = right side down
    // A 3-degree dead zone so a pad held "level" by hand reads level, then linear up to `range`.
    constexpr float kDeadDeg = 3.0f;
    float target = 0.0f;
    if (std::fabs(roll) > kDeadDeg) {
        target = (std::fabs(roll) - kDeadDeg) / (float(range) - kDeadDeg);
        target = std::min(target, 1.0f) * (roll < 0.0f ? -1.0f : 1.0f);
    }
    // Exponential smoothing: about 90 % of a change within 6 frames (0.1 s), enough to drop hand
    // tremor and the jolt of a button press without feeling late.
    s.smoothed += (target - s.smoothed) * 0.35f;
    if (log && (s.logFrame++ % 15) == 0) {
        std::fprintf(stderr, "[nsmbw][gyro] P%u accel=(%+.2f %+.2f %+.2f) |a|=%.2f roll=%+.1f deg tilt=%+.2f\n",
                     chan + 1, a[0], a[1], a[2], mag, roll, s.smoothed);
    }
    return s.smoothed;
}

} // namespace
} // namespace nsmbw_controls

// How far the remote is tilted, -1 (fully left) .. +1 (fully right), from the course context's
// tilt_left / tilt_right bindings; 0 outside courses (nothing on the map or in menus reads tilt).
// A key or button tilts fully; a stick or trigger tilts in proportion past a dead zone, so half
// a stick push is half a tilt. The KPAD override turns this into KPADStatus.acc.z.
extern "C" float NsmbwControlsReadTilt(uint32_t chan) {
    using namespace nsmbw_controls;
    if (settings_overlay::InputBlocked() || NsmbwRestartBlocksInput()) return 0.0f;
    std::lock_guard lock(g_mutex);
    LoadLocked();
    if (g_capture.active || CurrentContext() != Context::Gameplay) return 0.0f;
    const auto& defs = ActionsFor(Context::Gameplay);
    const auto& binds = g_bindings[chan < kPlayers ? chan : 0][size_t(Context::Gameplay)];
    const Device device = chan < kPlayers ? ResolveLocked()[chan] : Device{};
    std::vector<SDL_Gamepad*> pads;
    if (device.pad != nullptr) pads.push_back(device.pad);
    int numKeys = 0;
    const bool* keys = device.keyboard ? SDL_GetKeyboardState(&numKeys) : nullptr;

    constexpr float kDeadZone = 8000.0f; // about 25 % of the axis, a common stick dead zone
    auto amount = [&](const Binding& b) {
        float best = 0.0f;
        for (const auto& name : b.key) {
            if (KeyBindingDown(keys, numKeys, name)) best = 1.0f;
        }
        for (const auto& name : b.pad) {
            if (IsCombo(name)) {
                for (SDL_Gamepad* p : pads) {
                    if (PadBindingDown(p, name)) best = 1.0f;
                }
                continue;
            }
            const PadControl* control = name.empty() ? nullptr : FindPad(name);
            if (control == nullptr) continue;
            for (SDL_Gamepad* p : pads) {
                if (control->kind == PadKind::Button) {
                    if (SDL_GetGamepadButton(p, SDL_GamepadButton(control->id))) best = 1.0f;
                    continue;
                }
                float v = float(SDL_GetGamepadAxis(p, SDL_GamepadAxis(control->id)));
                if (control->kind == PadKind::AxisNegative) v = -v;
                const float a = (v - kDeadZone) / (32767.0f - kDeadZone);
                if (a > best) best = a > 1.0f ? 1.0f : a;
            }
        }
        return best;
    };
    float left = 0.0f, right = 0.0f;
    for (size_t i = 0; i < defs.size(); ++i) {
        if (std::strcmp(defs[i].id, "tilt_left") == 0) left = amount(binds[i]);
        if (std::strcmp(defs[i].id, "tilt_right") == 0) right = amount(binds[i]);
    }
    // Motion tilt (off unless gyro_tilt is set) and the bound controls together: whichever tilts
    // further wins, so a stick or key still works while the pad lies flat.
    const float bound = right - left;
    const float motion = GyroTiltLocked(chan, device.pad);
    return std::fabs(motion) > std::fabs(bound) ? motion : bound;
}
