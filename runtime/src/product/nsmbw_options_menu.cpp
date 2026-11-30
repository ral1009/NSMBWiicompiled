// See nsmbw_options_menu.h. Layout follows the agreed mockup (artifact "NSMBW Menu Mockups",
// 2026-10-26): the pause window grown to 588x334 units, title in the Mario font, four tabs as pause
// buttons, up to five rows, a yellow note when one matters (a restart, no controller), and the
// Select / Back prompts with the player's own button glyphs.
#include "nsmbw_va.h"  // NSMBW_VA / NSMBW_FUNC: guest addresses are PAL rev 1, mapped per version
#include "nsmbw_options_menu.h"

#include "aurora_events.h"

#include "nsmbw_button_glyphs.h"
#include "nsmbw_controls.h"
#include "nsmbw_menu_art.h"
#include "nsmbw_menu_draw.h"
#include "nsmbw_menu_text.h"
#include "nsmbw_movie_skip.h"
#include "nsmbw_title_biome.h"
#include "nsmbw_title_quit.h"
#include "nsmbw_death_counter.h"
#include "nsmbw_level_timer.h"

#include "memory.h"
#include "runtime_config.h"
#include "hle/storage/riivolution.h"  // the Mods row
#include "nsmbw_mod_config.h"          // the Mods screen
#include "settings_overlay.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keyboard.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

extern "C" uint32_t g_nsmbwCurrentSceneProfile;

namespace nsmbw_options_menu {
namespace {
namespace art = nsmbw_menu_art;
namespace draw = nsmbw_menu_draw;
namespace settings = settings_overlay::settings;
using draw::Align;
using draw::Rgb;
using nsmbw_menu_text::Fmt;
using nsmbw_menu_text::T;

constexpr draw::Color kNumberTop = Rgb(255, 255, 0), kNumberBottom = Rgb(20, 220, 0); // T_worldNum_00
// Gameplay (2026-11-30) is last so the other tabs keep their indices (NSMBW_OPTIONS_MENU_TEST_TAB).
constexpr std::array<const char*, 5> kTabs = {"Graphics", "Audio", "Controls", "System", "Gameplay"};
constexpr std::array<float, 5> kRowY = {50, 20, -10, -40, -70};
// A tab with six rows (System, since the title-screen biome, 2026-11-29) packs them 25 apart in the
// same band: a selected button (21 drawn 1.13x, ~24 high) then just clears its neighbours.
constexpr std::array<float, 6> kRowY6 = {52, 27, 2, -23, -48, -73};
float RowY(size_t row, size_t rows) { return rows > kRowY.size() ? kRowY6[row] : kRowY[row]; }
constexpr int kControlsTab = 2;

enum class Kind { Picker, Toggle, Slider, Player, Action };

struct Row {
    std::string label;
    Kind kind = Kind::Picker;
    std::vector<std::string> options; // Picker: shown values; Action: its button's text
    int value = 0;                    // Picker: option index; Toggle: 0 / 1; Slider: percent
    std::function<void(int)> set;     // applies a new value; empty = read only
    std::function<bool(int)> allowed; // Picker: options that may be chosen (all when empty)
    std::string note;                 // shown under the rows when it matters (a restart, no controller)
    bool dim = false; // Player: no controller
    bool wide = false; // Picker: as wide as a Player row's controller + Rebind (51..276)
};

struct State {
    bool open = false;      // drawn (also while closing)
    bool closing = false;   // playing the window's out animation; input is ignored
    float openedAt = 0;     // draw::Now() when the window (or a new screen) started coming in
    float closingAt = 0;
    bool fromPause = false; // opened by the pause window's Options button: hand back to it on close
    bool pressPending = false; // Select hit a button: play its press animation on the next draw
    // An action that waits for the press animation to finish (opening the bindings screen).
    std::function<void()> afterPress;
    float afterPressAt = 0;
    int tab = 0;
    std::array<int, kTabs.size()> focus{};
    bool rebindFocused = false; // Controls: cursor on Rebind rather than the controller
    // After closing, input stays blocked until the key or button that closed the menu is released,
    // so the press can't reach the game (Esc is also "pause" in a course).
    SDL_Scancode heldKey = SDL_SCANCODE_UNKNOWN;
    SDL_JoystickID heldPad = 0;
    int heldButton = -1;
    std::array<int, 2> stick{}; // last left-stick direction (x, y), for edge detection
    // System > Quit game: the first Select arms it (the button asks to confirm), a second one quits.
    // Moving off the row, changing tab or closing disarms it.
    bool quitArmed = false;
} g;

void LogMenu(const char* what, const char* why); // below
void Close(const char* why);                     // below (Gameplay > Restart course closes the menu)
void OpenMods(bool fromOptions);                 // below (System > Mods)
std::string ModsRunningNote();                   // below

std::vector<Row> BuildRows(int tab) {
    std::vector<Row> rows;
    switch (tab) {
    case 0: {
        rows.push_back({T("Display mode"), Kind::Picker, {T("Windowed"), T("Borderless"), T("Fullscreen")}, settings::DisplayMode(),
                        [](int v) { settings::SetDisplayMode(v); }});
        Row res{T("Resolution"), Kind::Picker};
        for (int i = 0; i < settings::ResolutionCount(); ++i) res.options.push_back(T(settings::ResolutionLabel(i)));
        res.value = settings::ResolutionIndex();
        if (res.value < 0) {
            res.options.push_back(T("Custom"));
            res.value = int(res.options.size()) - 1;
        }
        res.set = [](int v) { settings::SetResolutionIndex(v); };
        res.allowed = [](int v) { return settings::ResolutionAllowed(v); };
        if (settings::FrameInterpolation() != 0) res.note = T("5K and 6K need frame interpolation off");
        rows.push_back(std::move(res));
        // 4:3 is the game's own 4:3 mode (SCGetAspectRatio answers 0), for CRTs and 4:3 screens. That
        // mode letterboxes the 3D view into a 640x352 strip (the game's own viewport, per
        // NSMBW_LOG_VIEWPORT), so the label says so; a full-screen 4:3 needs the view-extent work
        // in docs/futureplans.md. 16:10 and 21:9 keep the game's 16:9 mode and widen or narrow its
        // canvas (nsmbw_product.cpp, ApplyAspectSetting). The game reads the ratio at boot and as it
        // builds objects, so a change applies after a restart; the note is always shown (the rows
        // are built once per tab visit, so a note computed from "has it changed" would be stale).
        Row aspect{T("Aspect ratio"), Kind::Picker};
        for (int i = 0; i < settings::AspectCount(); ++i) aspect.options.push_back(T(settings::AspectLabel(i)));
        aspect.value = settings::AspectIndex();
        if (aspect.value < 0) {
            aspect.options.push_back(T("Custom"));
            aspect.value = int(aspect.options.size()) - 1;
        }
        aspect.set = [](int v) { settings::SetAspectIndex(v); };
        aspect.note = T("Applies after a restart");
        rows.push_back(std::move(aspect));
        rows.push_back({T("Frame interpolation"), Kind::Picker, {T("Off"), "120 fps", "180 fps", "240 fps", T("Match display")}, settings::FrameInterpolation(),
                        [](int v) { settings::SetFrameInterpolation(v); }});
        rows.push_back({T("HD texture pack"), Kind::Toggle, {}, settings::HdTextures() ? 1 : 0,
                        [](int v) { settings::SetHdTextures(v != 0); }, {},
                        settings::HdTexturesNeedRestart() ? T("Applies after a restart") : ""});
        break;
    }
    case 1: {
        using V = settings_overlay::settings::Volume;
        const auto slider = [&](const char* label, V v) {
            rows.push_back({T(label), Kind::Slider, {}, settings::GetVolume(v), [v](int p) { settings::SetVolume(v, p); }});
        };
        slider("Master", V::Master);
        slider("Music", V::Music);
        slider("Sound effects", V::SoundEffects);
        // No Voices slider: NSMBW plays the characters' voices on the same sound players as the
        // effects, so they can't be set apart (nsmbw_sound_volumes.cpp).
        slider("Menu sounds", V::Ui);
        break;
    }
    case kControlsTab: {
        for (uint32_t p = 0; p < 4; ++p) {
            Row r{Fmt(T("Player %d"), int(p + 1)), Kind::Player};
            const auto choices = nsmbw_controls::ControllerChoices(p);
            std::vector<std::string> ids;
            for (const auto& choice : choices) {
                r.options.push_back(choice.label);
                ids.push_back(choice.id);
            }
            r.value = nsmbw_controls::ControllerChoiceIndex(p);
            r.set = [p, ids](int v) { nsmbw_controls::SetControllerChoice(p, ids[size_t(v)]); };
            const std::string name = nsmbw_controls::PlayerControllerName(p);
            r.dim = name.empty();
            r.note = name.empty() ? std::string(T("No controller for this player")) : Fmt(T("Using: %s"), name.c_str());
            rows.push_back(std::move(r));
        }
        // Which button pictures the game's prompts use. Any style can be picked with or without
        // that controller; one that matches a connected pad is labelled "(connected)".
        Row prompts{T("Button prompts"), Kind::Picker};
        for (int i = 0; i < nsmbw_button_glyphs::ChoiceCount(); ++i) {
            // "<style> (connected)": both parts translated.
            std::string label = nsmbw_button_glyphs::ChoiceLabel(i);
            static const std::string kConnected = " (connected)";
            const bool connected = label.size() > kConnected.size() &&
                                   label.compare(label.size() - kConnected.size(), kConnected.size(), kConnected) == 0;
            if (connected) label.resize(label.size() - kConnected.size());
            prompts.options.push_back(std::string(T(label.c_str())) + (connected ? T(kConnected.c_str()) : ""));
        }
        prompts.wide = true;
        prompts.value = nsmbw_button_glyphs::ChoiceIndex();
        prompts.set = [](int v) { nsmbw_button_glyphs::SetChoice(v); };
        rows.push_back(std::move(prompts));
        // Motion tilt (nsmbw_controls.cpp GyroTiltLocked): roll a controller that has an
        // accelerometer to tilt the remote. Sensitivity is the roll that tilts fully: High 30
        // degrees, Medium 45, Low 60. Sets every player; the sixth row (RowY packs six).
        {
            static constexpr int kRanges[] = {0, 60, 45, 30};
            Row motion{T("Motion tilt"), Kind::Picker, {T("Off"), T("Low"), T("Medium"), T("High")}};
            const int range = nsmbw_controls::GyroTiltRange(0);
            motion.value = 0;
            if (range > 0) { // nearest choice to a hand-edited value
                motion.value = 1;
                for (int i = 2; i < 4; ++i) {
                    if (std::abs(kRanges[i] - range) < std::abs(kRanges[motion.value] - range)) motion.value = i;
                }
            }
            motion.set = [](int v) { nsmbw_controls::SetGyroTiltRange(kRanges[std::clamp(v, 0, 3)]); };
            motion.note = nsmbw_controls::HasMotionSensor(0) ? T("Roll the controller to tilt platforms")
                                                             : T("Player 1's controller has no motion sensor");
            rows.push_back(std::move(motion));
        }
        break;
    }
    default: {
        // The game reads its language through SCGetLanguage (nsmbw_sc_language.cpp) and loads that
        // language's folder as scenes start, so a change applies after a restart. Only the languages
        // the disc has are listed; a disc with one language (or an unknown layout) shows no row.
        if (settings::LanguageCount() > 1) {
            Row language{T("Language"), Kind::Picker};
            for (int i = 0; i < settings::LanguageCount(); ++i) language.options.push_back(T(settings::LanguageLabel(i)));
            language.value = settings::LanguageIndex();
            language.set = [](int v) { settings::SetLanguageIndex(v); };
            language.note = T("Applies after a restart");
            rows.push_back(std::move(language));
        }
        // The title screen's level in another world's look, or a random one each time
        // (nsmbw_title_biome.cpp). Hidden when the disc's title course couldn't be rebuilt.
        if (nsmbw_title_biome::Available()) {
            Row biome{T("Title screen"), Kind::Picker};
            for (int i = 0; i < nsmbw_title_biome::ChoiceCount(); ++i) biome.options.push_back(T(nsmbw_title_biome::ChoiceLabel(i)));
            biome.value = nsmbw_title_biome::ChoiceIndex();
            biome.set = [](int v) { nsmbw_title_biome::SetChoiceIndex(v); };
            biome.note = T("Shown the next time the title screen loads");
            rows.push_back(std::move(biome));
        }
        // Riivolution mods (2026-11-30): opens the Mods screen (also its own key, F9 by default).
        // The note says what this run is using, which is what was enabled when the game started.
        {
            Row row{T("Mods"), Kind::Action, {T("Open")}};
            row.set = [](int) {
                g.afterPress = [] { OpenMods(true); };
                g.afterPressAt = draw::Now() + 8;
            };
            row.note = ModsRunningNote();
            rows.push_back(std::move(row));
        }
        rows.push_back({T("Show FPS"), Kind::Toggle, {}, settings::ShowFps() ? 1 : 0, [](int v) { settings::SetShowFps(v != 0); }});
        rows.push_back({T("Copy filter"), Kind::Toggle, {}, settings::CopyFilterDisabled() ? 0 : 1,
                        [](int v) { settings::SetCopyFilterDisabled(v == 0); }});
        // Quit game (developer request, 2026-11-29; the title's + + is the other way out). Exits the
        // way the window's close button does (ExitForAuroraWindowClose): nothing is saved, so progress
        // since the last save is lost, which the note says. Last row: the tab holds five.
        {
            Row quit{T("Quit game"), Kind::Action, {g.quitArmed ? T("Confirm") : T("Quit")}};
            quit.set = [](int) {
                if (!g.quitArmed) {
                    g.quitArmed = true;
                    return;
                }
                LogMenu("quit", "System tab");
                ExitForAuroraWindowClose();
            };
            quit.note = g.quitArmed ? T("Select again to quit") : T("Progress since your last save is lost");
            rows.push_back(std::move(quit));
        }
        // Not shown (2026-11-18 audit, docs/MASTER_PLAN.md): "Skip draws while compiling" and "Audio
        // mixing thread". Neither made a measurable difference here (the shader cache is prewarmed at
        // boot, so nothing is usually compiling; the mixing thread saved ~0.7% of the game thread,
        // within run-to-run noise). Both keep their defaults (on) and their Config.toml keys
        // ([video] skip_unready_pipelines, [audio] mix_worker), and stay in the Shift+F10 bar.
        // No "Mute music for other media": its Windows media-session monitor is not built for
        // NSMBW (nsmbw_runtime_shims.cpp), so the switch would do nothing.
        break;
    }
    case 4: {
        // Changes to how the game plays (2026-11-30; Power-up freeze moved here from System, which was
        // full). Each applies from the next time it matters, so none needs a note about restarting.
        // On = the game's own freeze while a player grows or shrinks; off = the level keeps moving,
        // as the game itself does when its "player game stop" flag is clear (nsmbw_power_up_freeze.cpp).
        rows.push_back({T("Power-up freeze"), Kind::Toggle, {}, settings::PowerUpFreeze() ? 1 : 0,
                        [](int v) { settings::SetPowerUpFreeze(v != 0); }, {},
                        T("Off: the level keeps moving while Mario changes size")});
        // A death takes no life (nsmbw_infinite_lives.cpp, the decRest override).
        rows.push_back({T("Infinite lives"), Kind::Toggle, {}, settings::InfiniteLives() ? 1 : 0,
                        [](int v) { settings::SetInfiniteLives(v != 0); }, {},
                        T("On: losing a life doesn't lower your lives")});
        // "Deaths N" in a course, counted per course (nsmbw_death_counter.cpp).
        rows.push_back({T("Death counter"), Kind::Toggle, {}, settings::DeathCounter() ? 1 : 0,
                        [](int v) { settings::SetDeathCounter(v != 0); }, {},
                        T("Counts deaths on the current course")});
        // Off: co-op players pass through each other (nsmbw_player_collision.cpp, a copy of
        // dAcPy_c::ccCallBack).
        rows.push_back({T("Player collision"), Kind::Toggle, {}, settings::PlayerCollision() ? 1 : 0,
                        [](int v) { settings::SetPlayerCollision(v != 0); }, {},
                        T("Off: players pass through each other")});
        // Game-frame timer in a course (nsmbw_level_timer.cpp; counted in nsmbw_practice.cpp).
        rows.push_back({T("Level timer"), Kind::Toggle, {}, settings::LevelTimer() ? 1 : 0,
                        [](int v) { settings::SetLevelTimer(v != 0); }, {},
                        T("Stops at the goal pole")});
        // Restart course: closes the menu, then the game thread re-enters the course from its start
        // once nothing is paused (nsmbw_practice.cpp). Outside a course it does nothing, which the
        // note says. Polish later: a pause-menu button; opened from the pause window, the restart
        // waits until that window is closed too.
        {
            Row restart{T("Restart course"), Kind::Action, {T("Restart")}};
            const bool inCourse = NsmbwInNormalCourse();
            restart.set = [inCourse](int) {
                if (!inCourse) return;
                NsmbwRequestCourseRestart();
                Close("restart course");
            };
            restart.note = inCourse ? T("Starts the course again from the beginning") : T("Only in a course");
            restart.dim = !inCourse;
            rows.push_back(std::move(restart));
        }
        break;
    }
    }
    if (rows.size() > kRowY6.size()) rows.resize(kRowY6.size());
    return rows;
}

// The game's own stop word (dGameCom game-stop flags, read by isGameStop at [r13 - 22360] with
// r13 = 0x8042F980; see nsmbw_controls.cpp) and its GAME_STOP_HOME_MENU bit (d_game_com.hpp,
// BIT_FLAG(3)): what the Wii HOME Menu set. While any bit is set, dActor_c / dMdActor_c / world-map
// actors and the score manager skip their update (d_actor.cpp:108, d_md_actor.cpp:34, d_wm_actor.cpp:34,
// d_SmallScoreManager.cpp:71) and the frozen scene keeps drawing, which is exactly the pause wanted
// under this menu. Written on the game thread (the overlay runs inside the VI retrace), so it can't
// race the game's own updates of the word.
constexpr uint32_t kGameStopAddr = NSMBW_VA(0x8042A228u);
constexpr uint32_t kGameStopHomeMenu = 0x8u;
// GAME_STOP_OTASUKE_PAUSE (BIT_FLAG(2)) as well, for the replays (hint movies, Super Guide, the
// title screen's demo): dScStage_c::play (0x80102250) steps each player's replay from
// dSys_c::execute, outside fManager_c::mainLoop, so the process stop below doesn't reach it. Its
// step (0x800DDD40) holds the replay only while PAUSE, OTASUKE_PAUSE or WARNING is set (or the
// real HOME Menu is up), not for HOME_MENU. With HOME_MENU alone the actors froze but the recorded
// input kept advancing one frame per frame, and every player was out of sync after the menu closed
// (developer report, 2026-11-07). OTASUKE_PAUSE is the bit the game itself sets for its pause
// during a hint movie. Every other reader of the word tests any bit (isGameStop(-1)) except
// 0x800D0DA0 / 0x800D1350, which mask out PAUSE / OTASUKE_PAUSE and still see HOME_MENU.
constexpr uint32_t kGameStopOtasukePause = 0x4u;
uint32_t g_stopBitsAdded = 0; // only the bits this menu set

// The game's sound pause (0x8006A830, called with the stop word) pauses on any of PAUSE / WARNING
// / HOME_MENU and resumes when they clear, but only the per-frame recompute of the word at
// 0x800B3A30 calls it, from a process update this menu stops - so sound kept playing under the
// menu (developer report, 2026-11-07: "pause everything"). The KPAD override calls it on the game
// thread with the word below (NsmbwOptionsMenuTakeSoundPauseWord); -1 = nothing pending.
std::atomic<int64_t> g_soundPauseWord{-1};
bool g_soundPaused = false;

// That flag alone only stops what checks it: actors stopped, but the camera, effects and the
// scene's own logic kept running (developer report, 2026-10-28). The framework has a full stop:
// fManager_c::mainLoop (0x80162F50, f_manager.cpp) skips each of its phases whose bit is set in the
// static fManager_c::m_StopProcInf - read at [r13 - 21232] = 0x8042A690. Setting the execute bit
// stops every process's update while the draw phase keeps registering, so the frozen frame keeps
// drawing; create and delete stop too, so nothing spawns, disappears or changes scene meanwhile.
// Bits: CONNECT 0x1, CREATE 0x2, EXECUTE 0x4, DELETE 0x8, DRAW 0x10 (GET_PROC_FLAG(LOOP_PROC_e)).
// (The real HOME Menu skips mainLoop entirely, d_system.cpp, but it also skips drawing and shows
// its own picture; skipping mainLoop here would leave nothing drawn behind this menu.)
constexpr uint32_t kStopProcInfAddr = NSMBW_VA(0x8042A690u);
constexpr uint32_t kProcStopBits = 0x2u | 0x4u | 0x8u;
uint32_t g_procBitsAdded = 0; // only the bits this menu set, so the game's own are never cleared

void SetGameStopped(bool stopped) {
    uint32_t word = 0;
    if (Memory::TryRead32(kGameStopAddr, word)) {
        uint32_t next = word;
        if (stopped) {
            // NSMBW_F10_NO_REPLAY_HOLD=1: the old behaviour (HOME_MENU only, sound left playing),
            // for A/B tests of the replay desync.
            static const bool old = std::getenv("NSMBW_F10_NO_REPLAY_HOLD") != nullptr;
            const uint32_t bits = old ? kGameStopHomeMenu : kGameStopHomeMenu | kGameStopOtasukePause;
            g_stopBitsAdded |= bits & ~word;
            next = word | bits;
        } else {
            next = word & ~g_stopBitsAdded;
            g_stopBitsAdded = 0;
        }
        if (next != word) Memory::TryWrite32(kGameStopAddr, next);
        static const bool oldSound = std::getenv("NSMBW_F10_NO_REPLAY_HOLD") != nullptr;
        if (stopped != g_soundPaused && !oldSound) {
            g_soundPaused = stopped;
            g_soundPauseWord = next;
        }
    }
    uint32_t proc = 0;
    if (Memory::TryRead32(kStopProcInfAddr, proc)) {
        if (stopped) {
            g_procBitsAdded |= kProcStopBits & ~proc;
            proc |= kProcStopBits;
        } else {
            proc &= ~g_procBitsAdded;
            g_procBitsAdded = 0;
        }
        Memory::TryWrite32(kStopProcInfAddr, proc);
    }
}

// ---- Sounds ---------------------------------------------------------------------------------------
// The game's own system sounds (NSMBW-Decomp constants/sound_list.h; SE_SYS_CURSOR = 120 matches
// the immediate Pausewindow_c::executeState_PauseDisp passes to startSystemSe at 0x8015B118).
// They have to start on the game thread, so they wait here until the KPAD override takes them
// (NsmbwOptionsMenuTakeSound, nsmbw_kpad_overrides.cpp).
enum Sound : int32_t { kSndCursor = 120, kSndDecide = 121, kSndBack = 122, kSndInvalid = 123, kSndPause = 124 };
std::mutex g_soundMutex;
std::vector<int32_t> g_sounds;

void Play(Sound sound) {
    std::lock_guard lock(g_soundMutex);
    if (g_sounds.size() < 8) g_sounds.push_back(sound); // a burst of key repeats needs no more
}

// NSMBW_LOG_OPTIONS_MENU=1: one line per open / close, saying what did it.
void LogMenu(const char* what, const char* why) {
    static const bool log = std::getenv("NSMBW_LOG_OPTIONS_MENU") != nullptr;
    if (log) std::fprintf(stderr, "[nsmbw][menu] %s: %s\n", what, why);
}

// ---- Screens and state --------------------------------------------------------------------------

enum class Screen { Options, Bindings, Mods };
Screen g_screen = Screen::Options;

// The bindings screen ("Player N buttons"), opened by a player's Rebind button.
using nsmbw_controls::Context;
constexpr std::array<const char*, 4> kBindTabs = {"Course", "World map", "Menus", "Options"};
constexpr std::array<Context, 4> kBindContexts = {Context::Gameplay, Context::Map, Context::Menu, Context::Options};
constexpr int kBindRowsShown = 6;
struct BindState {
    uint32_t player = 0;
    int tab = 0;
    int row = 0;
    int slot = 0;   // 0-1 controller, 2-3 keyboard
    int scroll = 0; // first row shown
    bool capturing = false;
} g_bind;

// Every player has keyboard slots: players can share the keyboard on keys of their own (players 2-4
// pick Keyboard as their controller; until 2026-10-31 only player 1 had keyboard slots).
int BindSlots() { return 4; }

// Set when a menu opened from the pause window has finished closing; the pause input handler
// (nsmbw_pause_options.cpp) takes it on the game thread and plays the window's open animation.
std::atomic<bool> g_returnToPause{false};

// Starts the window's out animation (the pause window's outWindow); Draw finishes the close.
void Close(const char* why) {
    if (!g.open || g.closing) return;
    LogMenu("closing", why);
    if (g_bind.capturing) {
        nsmbw_controls::CancelCapture();
        g_bind.capturing = false;
    }
    g.closing = true;
    g.closingAt = draw::Now();
    g.afterPress = nullptr;
}

void FinishClose() {
    g.open = false;
    g.closing = false;
    g_screen = Screen::Options;
    SetGameStopped(false);
    if (g.fromPause) g_returnToPause = true;
    g.fromPause = false;
}

void Open(const char* why, bool fromPause) {
    LogMenu("opened", why);
    g.open = true;
    g.closing = false;
    g.openedAt = draw::Now();
    g.fromPause = fromPause;
    g.quitArmed = false;
    g.heldKey = SDL_SCANCODE_UNKNOWN;
    g.heldButton = -1;
    g.stick = {};
    SetGameStopped(true);
}

// A new screen comes in the way a new window does in the game.
void ShowScreen(Screen screen) {
    g_screen = screen;
    g.openedAt = draw::Now();
}

void OpenBindings(uint32_t player) {
    g_bind = BindState{};
    g_bind.player = player;
    ShowScreen(Screen::Bindings);
}

// ---- The Mods screen (2026-11-30) -----------------------------------------------------------------
// The installed Riivolution mods, one tab each: Enabled, Load order and the mod's own options. It
// edits what the launcher's Mods window edits (nsmbw_mod_config.cpp: Config.toml's overlay_roots
// and each mod's riivolution/config/<game>.xml). The game reads both once at DVDInit, so changes
// apply after a restart, which the note says. Installing and removing mods needs a folder picker
// and stays in the launcher. Opened by its own key (the "mods" binding, F9) or System > Mods.
namespace mods = nsmbw_mod_config;
constexpr int kModRowsShown = 6;
// Two columns (developer's layout, 2026-11-30): the installed mods as a vertical list on the left,
// the hovered mod's settings on the right. Up / down on the list change which mod the right side
// shows; Select (or right) moves the cursor into its settings, Back returns it to the list.
struct ModsState {
    std::vector<mods::Mod> list;
    int tab = 0;          // the hovered mod
    int listScroll = 0;   // first mod shown in the list
    bool onRight = false; // cursor on the settings rather than the list
    int row = 0;
    int scroll = 0;       // first settings row shown
    bool fromOptions = false; // Back returns to the System tab instead of closing
} g_mods;

void OpenMods(bool fromOptions) {
    g_mods = ModsState{};
    g_mods.list = mods::LoadMods();
    g_mods.fromOptions = fromOptions;
    ShowScreen(Screen::Mods);
}

std::string ModsRunningNote() {
    if (RuntimeRiivolution::SkippedCodeParts() > 0) return T("Parts that change game code are left out");
    const auto names = RuntimeRiivolution::ActiveModNames();
    if (names.empty()) return T("No mods running");
    std::string joined;
    for (const auto& n : names) joined += (joined.empty() ? "" : ", ") + n;
    return Fmt(T("Running: %s"), joined.c_str());
}

// Long mod and option names would run out of their buttons.
std::string Shorten(const std::string& s, size_t max) {
    if (s.size() <= max) return s;
    size_t cut = max - 2;
    while (cut > 0 && (uint8_t(s[cut]) & 0xC0) == 0x80) --cut; // not inside a UTF-8 character
    return s.substr(0, cut) + "..";
}

std::vector<Row> BuildModRows() {
    std::vector<Row> rows;
    if (g_mods.list.empty()) return rows;
    const int m = std::clamp(g_mods.tab, 0, int(g_mods.list.size()) - 1);
    const mods::Mod& mod = g_mods.list[size_t(m)];
    const std::string restart = T("Applies after a restart");
    Row enabled{T("Enabled"), Kind::Toggle, {}, mod.enabled ? 1 : 0, [m](int v) {
        g_mods.list[size_t(m)].enabled = v != 0;
        mods::SaveEnabled(g_mods.list);
    }};
    enabled.note = mod.forThisGame ? restart : T("Not for this disc");
    rows.push_back(std::move(enabled));
    if (g_mods.list.size() > 1) {
        // Where the mod sits in the list: a mod higher up wins where two change the same file.
        Row order{T("Load order"), Kind::Picker};
        for (size_t i = 0; i < g_mods.list.size(); ++i) order.options.push_back(Fmt(T("%d of %d"), int(i + 1), int(g_mods.list.size())));
        order.value = m;
        order.set = [m](int v) {
            mods::Mod moved = std::move(g_mods.list[size_t(m)]);
            g_mods.list.erase(g_mods.list.begin() + m);
            g_mods.list.insert(g_mods.list.begin() + v, std::move(moved));
            g_mods.tab = v;
            mods::SaveEnabled(g_mods.list);
        };
        order.note = T("Higher wins where two mods change the same file");
        rows.push_back(std::move(order));
    }
    for (size_t i = 0; i < mod.options.size(); ++i) {
        const mods::ModOption& o = mod.options[i];
        Row r{Shorten(o.name, 13), Kind::Picker};
        r.options.push_back(T("Off"));
        for (const auto& c : o.choices) r.options.push_back(Shorten(c, 18));
        r.value = int(o.choice);
        r.set = [m, i](int v) {
            mods::Mod& target = g_mods.list[size_t(m)];
            target.options[i].choice = uint32_t(v);
            mods::SaveChoices(target);
        };
        r.note = restart;
        rows.push_back(std::move(r));
    }
    return rows;
}

// Up / down on the list: hover the next mod; the right side follows it.
void ModsMoveMod(int dy) {
    const int n = int(g_mods.list.size());
    if (n < 2) return;
    g_mods.tab = ((g_mods.tab + dy) % n + n) % n;
    g_mods.row = g_mods.scroll = 0;
    Play(kSndCursor);
}

void ModsMoveRow(int dy) {
    const int n = int(BuildModRows().size());
    if (n == 0) return;
    g_mods.row = ((g_mods.row + dy) % n + n) % n;
    if (g_mods.row < g_mods.scroll) g_mods.scroll = g_mods.row;
    if (g_mods.row >= g_mods.scroll + kModRowsShown) g_mods.scroll = g_mods.row - kModRowsShown + 1;
    if (n > 1) Play(kSndCursor);
}

// ---- Commands -------------------------------------------------------------------------------------
// Keys and buttons map to these; each screen decides what they do.
enum class Cmd { Up, Down, Left, Right, Select, Back, TabPrev, TabNext, Clear, Reset, Exit };

// Left / right on an options row, and Select (dx = +1 on pickers, flip on toggles).
void Change(int dx, bool select) {
    std::vector<Row> rows = BuildRows(g.tab);
    if (rows.empty()) return;
    const int f = std::clamp(g.focus[size_t(g.tab)], 0, int(rows.size()) - 1);
    Row& r = rows[size_t(f)];
    switch (r.kind) {
    case Kind::Picker: {
        if (!r.set || r.options.empty()) return;
        const int n = int(r.options.size());
        int v = r.value;
        for (int tries = 0; tries < n; ++tries) { // wrap, skipping options that aren't allowed
            v = ((v + dx) % n + n) % n;
            if (!r.allowed || r.allowed(v)) {
                r.set(v);
                Play(kSndCursor);
                g.pressPending = select;
                return;
            }
        }
        return;
    }
    case Kind::Toggle:
        if (r.set) {
            r.set(r.value != 0 ? 0 : 1);
            Play(select ? kSndDecide : kSndCursor);
            g.pressPending = select;
        }
        return;
    case Kind::Action:
        if (r.set && select) {
            Play(kSndDecide);
            g.pressPending = true;
            if (g.quitArmed) {
                // Quit after the button's press animation, as Rebind opens its screen.
                g.afterPress = [set = r.set] { set(0); };
                g.afterPressAt = draw::Now() + 8;
            } else {
                r.set(0);
            }
        }
        return;
    case Kind::Slider:
        if (r.set && !select) {
            const int v = std::clamp(r.value + dx * 5, 0, 100);
            if (v != r.value) {
                r.set(v);
                Play(kSndCursor);
            }
        }
        return;
    case Kind::Player: {
        // On the controller: left / right choose, Select moves to Rebind. On Rebind: left moves
        // back, Select opens the bindings screen.
        if (g.rebindFocused) {
            if (select) {
                if (r.dim) {
                    Play(kSndInvalid);
                } else {
                    // The game's order: the button's press animation, then the next window.
                    Play(kSndDecide);
                    g.pressPending = true;
                    g.afterPress = [player = uint32_t(f)] { OpenBindings(player); };
                    g.afterPressAt = draw::Now() + 8;
                }
            } else if (dx < 0) {
                g.rebindFocused = false;
                Play(kSndCursor);
            }
        } else if (select) {
            g.rebindFocused = true;
            Play(kSndCursor);
        } else if (r.set && r.options.size() > 1) {
            const int n = int(r.options.size());
            r.set(((r.value + dx) % n + n) % n);
            Play(kSndCursor);
        }
        return;
    }
    }
}

void Move(int dy) {
    const int n = int(BuildRows(g.tab).size());
    if (n == 0) return;
    int& f = g.focus[size_t(g.tab)];
    f = ((f + dy) % n + n) % n;
    g.quitArmed = false;
    if (n > 1) Play(kSndCursor);
}

void SwitchTab(int d) {
    const int n = int(kTabs.size());
    g.tab = ((g.tab + d) % n + n) % n;
    g.rebindFocused = false;
    g.quitArmed = false;
    Play(kSndCursor);
}

// Returns true when the command closed the menu.
bool OptionsCommand(Cmd cmd, const char* why) {
    switch (cmd) {
    case Cmd::Up: Move(-1); break;
    case Cmd::Down: Move(1); break;
    case Cmd::Left: Change(-1, false); break;
    case Cmd::Right: Change(1, false); break;
    case Cmd::Select: Change(1, true); break;
    case Cmd::TabPrev: SwitchTab(-1); break;
    case Cmd::TabNext: SwitchTab(1); break;
    case Cmd::Back: case Cmd::Exit: Close(why); Play(kSndBack); return true;
    default: break;
    }
    return false;
}

bool BindingsCommand(Cmd cmd, const char* why) {
    const Context ctx = kBindContexts[size_t(g_bind.tab)];
    const int n = int(nsmbw_controls::Bindings(g_bind.player, ctx).size());
    switch (cmd) {
    case Cmd::Up: case Cmd::Down:
        if (n == 0) break;
        g_bind.row = ((g_bind.row + (cmd == Cmd::Down ? 1 : -1)) % n + n) % n;
        if (g_bind.row < g_bind.scroll) g_bind.scroll = g_bind.row;
        if (g_bind.row >= g_bind.scroll + kBindRowsShown) g_bind.scroll = g_bind.row - kBindRowsShown + 1;
        if (n > 1) Play(kSndCursor);
        break;
    case Cmd::Left: case Cmd::Right:
        g_bind.slot = ((g_bind.slot + (cmd == Cmd::Right ? 1 : -1)) % BindSlots() + BindSlots()) % BindSlots();
        Play(kSndCursor);
        break;
    case Cmd::Select:
        nsmbw_controls::StartCapture(g_bind.player, ctx, size_t(g_bind.row), g_bind.slot >= 2, size_t(g_bind.slot % 2));
        g_bind.capturing = nsmbw_controls::Capturing();
        Play(kSndDecide);
        break;
    case Cmd::Clear:
        nsmbw_controls::ClearBinding(g_bind.player, ctx, size_t(g_bind.row), g_bind.slot >= 2, size_t(g_bind.slot % 2));
        Play(kSndBack);
        break;
    case Cmd::Reset: nsmbw_controls::ResetBindings(g_bind.player, ctx); Play(kSndDecide); break;
    case Cmd::TabPrev: case Cmd::TabNext: {
        const int t = int(kBindTabs.size());
        g_bind.tab = ((g_bind.tab + (cmd == Cmd::TabNext ? 1 : -1)) % t + t) % t;
        g_bind.row = g_bind.scroll = 0;
        Play(kSndCursor);
        break;
    }
    case Cmd::Back: ShowScreen(Screen::Options); Play(kSndBack); break;
    case Cmd::Exit: Close(why); Play(kSndBack); return true;
    }
    return false;
}

// Left / right / Select on a Mods row: the same rules as Change() for pickers and toggles.
void ModsChange(int dx, bool select) {
    std::vector<Row> rows = BuildModRows();
    if (rows.empty()) {
        if (select) Play(kSndInvalid);
        return;
    }
    Row& r = rows[size_t(std::clamp(g_mods.row, 0, int(rows.size()) - 1))];
    if (!r.set) return;
    if (r.kind == Kind::Toggle) {
        r.set(r.value != 0 ? 0 : 1);
    } else if (r.kind == Kind::Picker && !r.options.empty()) {
        const int n = int(r.options.size());
        r.set(((r.value + dx) % n + n) % n);
    } else {
        return;
    }
    Play(select ? kSndDecide : kSndCursor);
    g.pressPending = select;
}

// From the list into the hovered mod's settings.
void ModsEnterSettings(bool select) {
    if (g_mods.list.empty() || BuildModRows().empty()) {
        Play(kSndInvalid);
        return;
    }
    g_mods.onRight = true;
    g_mods.row = g_mods.scroll = 0;
    Play(select ? kSndDecide : kSndCursor);
    g.pressPending = select;
}

bool ModsCommand(Cmd cmd, const char* why) {
    switch (cmd) {
    case Cmd::Up: g_mods.onRight ? ModsMoveRow(-1) : ModsMoveMod(-1); break;
    case Cmd::Down: g_mods.onRight ? ModsMoveRow(1) : ModsMoveMod(1); break;
    case Cmd::Left: if (g_mods.onRight) ModsChange(-1, false); break;
    case Cmd::Right: g_mods.onRight ? ModsChange(1, false) : ModsEnterSettings(false); break;
    case Cmd::Select: g_mods.onRight ? ModsChange(1, true) : ModsEnterSettings(true); break;
    case Cmd::TabPrev: case Cmd::TabNext: // LB / RB, Q / E: the next mod, wherever the cursor is
        ModsMoveMod(cmd == Cmd::TabNext ? 1 : -1);
        break;
    case Cmd::Back:
        if (g_mods.onRight) {
            g_mods.onRight = false;
            Play(kSndBack);
            break;
        }
        if (g_mods.fromOptions) {
            ShowScreen(Screen::Options);
            Play(kSndBack);
            break;
        }
        [[fallthrough]];
    case Cmd::Exit: Close(why); Play(kSndBack); return true;
    default: break;
    }
    return false;
}

bool Dispatch(Cmd cmd, const char* why) {
    static constexpr const char* kNames[] = {"up", "down", "left", "right", "select", "back",
                                             "tab-", "tab+", "clear", "reset", "exit"};
    LogMenu(kNames[int(cmd)], why);
    switch (g_screen) {
    case Screen::Options: return OptionsCommand(cmd, why);
    case Screen::Bindings: return BindingsCommand(cmd, why);
    case Screen::Mods: return ModsCommand(cmd, why);
    }
    return false;
}

// Select and Back follow the menu bindings (Options > Controls), the ones the Select / Back
// prompts and the game's own menus use: a control bound to confirm selects and one bound to back
// goes back, whatever the built-in layout below says. Until 2026-10-31 the menu only had the
// built-in layout, so after swapping confirm and back the prompts and the buttons disagreed
// (developer report). Unbound controls keep the built-in meaning; Esc always goes back.
bool FromMenuBinding(const std::string& action, Cmd& cmd) {
    if (action == "confirm") cmd = Cmd::Select;
    else if (action == "back") cmd = Cmd::Back;
    else return false;
    return true;
}

void OnKey(const SDL_KeyboardEvent& k) {
    Cmd cmd;
    bool once = true; // ignores key repeat (movement repeats while held)
    const bool bound = k.scancode != SDL_SCANCODE_ESCAPE &&
                       FromMenuBinding(nsmbw_controls::MenuActionForKey(k.scancode), cmd);
    if (!bound) switch (k.scancode) {
    case SDL_SCANCODE_UP: case SDL_SCANCODE_W: cmd = Cmd::Up; once = false; break;
    case SDL_SCANCODE_DOWN: case SDL_SCANCODE_S: cmd = Cmd::Down; once = false; break;
    case SDL_SCANCODE_LEFT: case SDL_SCANCODE_A: cmd = Cmd::Left; once = false; break;
    case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_D: cmd = Cmd::Right; once = false; break;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_Z: case SDL_SCANCODE_SPACE: cmd = Cmd::Select; break;
    case SDL_SCANCODE_PAGEUP: cmd = Cmd::TabPrev; break; // Q / E: the tab bindings (HandleEvents)
    case SDL_SCANCODE_PAGEDOWN: case SDL_SCANCODE_TAB: cmd = Cmd::TabNext; break;
    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_X: cmd = Cmd::Back; break;
    case SDL_SCANCODE_DELETE: cmd = Cmd::Clear; break;
    case SDL_SCANCODE_R: cmd = Cmd::Reset; break;
    default: return;
    }
    if (once && k.repeat) return;
    if (Dispatch(cmd, SDL_GetScancodeName(k.scancode))) g.heldKey = k.scancode;
}

void OnButton(const SDL_GamepadButtonEvent& b) {
    Cmd cmd;
    if (!FromMenuBinding(nsmbw_controls::MenuActionForButton(b.which, b.button), cmd)) switch (SDL_GamepadButton(b.button)) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP: cmd = Cmd::Up; break;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: cmd = Cmd::Down; break;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: cmd = Cmd::Left; break;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: cmd = Cmd::Right; break;
    case SDL_GAMEPAD_BUTTON_SOUTH: cmd = Cmd::Select; break;
    case SDL_GAMEPAD_BUTTON_EAST: cmd = Cmd::Back; break;
    case SDL_GAMEPAD_BUTTON_WEST: cmd = Cmd::Clear; break;
    case SDL_GAMEPAD_BUTTON_NORTH: cmd = Cmd::Reset; break;
    case SDL_GAMEPAD_BUTTON_START: cmd = Cmd::Exit; break;
    default: return;
    }
    if (Dispatch(cmd, SDL_GetGamepadStringForButton(SDL_GamepadButton(b.button)))) {
        g.heldPad = b.which;
        g.heldButton = b.button;
    }
}

void OnAxis(const SDL_GamepadAxisEvent& a) {
    if (a.axis != SDL_GAMEPAD_AXIS_LEFTX && a.axis != SDL_GAMEPAD_AXIS_LEFTY) return;
    // Past about 60% tilt counts as a press; it must return towards the centre before the next.
    const int dir = a.value > 20000 ? 1 : a.value < -20000 ? -1 : 0;
    int& last = g.stick[a.axis == SDL_GAMEPAD_AXIS_LEFTX ? 0 : 1];
    if (dir == last) return;
    last = dir;
    if (dir == 0) return;
    // SDL's y axis points down, like the rows.
    if (a.axis == SDL_GAMEPAD_AXIS_LEFTX) Dispatch(dir > 0 ? Cmd::Right : Cmd::Left, "left stick");
    else Dispatch(dir > 0 ? Cmd::Down : Cmd::Up, "left stick");
}

// The close key or button is up again (also checked by polling in Draw, in case its release event
// went to another window).
void ClearHeldIfReleased() {
    if (g.heldKey != SDL_SCANCODE_UNKNOWN) {
        int count = 0;
        const bool* keys = SDL_GetKeyboardState(&count);
        if (keys == nullptr || g.heldKey >= count || !keys[g.heldKey]) g.heldKey = SDL_SCANCODE_UNKNOWN;
    }
    if (g.heldButton >= 0) {
        SDL_Gamepad* pad = SDL_GetGamepadFromID(g.heldPad);
        if (pad == nullptr || !SDL_GetGamepadButton(pad, SDL_GamepadButton(g.heldButton))) g.heldButton = -1;
    }
}

bool IsOpen() noexcept { return g.open || g.heldKey != SDL_SCANCODE_UNKNOWN || g.heldButton >= 0; }

void SetOpen(bool open) noexcept {
    if (open == (g.open && !g.closing)) return;
    if (!open) {
        Close("F10");
        Play(kSndBack);
        return;
    }
    Play(kSndPause);
    Open("F10", false);
}

void HandleEvents(const AuroraEvent* events) noexcept {
    if (g_bind.capturing) {
        // nsmbw_controls sees each batch first (the product event hook) and takes the press that
        // ends a capture; skip that batch here so the same press isn't also a menu command.
        if (!nsmbw_controls::Capturing()) {
            g_bind.capturing = false;
            Play(kSndDecide);
        }
        return;
    }
    for (const AuroraEvent* ev = events; ev != nullptr && ev->type != AURORA_NONE; ++ev) {
        if (ev->type != AURORA_SDL_EVENT) continue;
        const SDL_Event& e = ev->sdl;
        // The "open / close options" binding (Options > Controls > Options tab; default F10, and
        // Back + Start on a gamepad), replacing the F10 that settings_overlay used to handle.
        const std::string action = nsmbw_controls::OptionsActionFor(e);
        if (action == "open" && !g.closing && !g.afterPress) {
            SetOpen(!g.open);
            continue;
        }
        // The Mods menu's own binding (F9 by default): opens straight onto the Mods screen, and
        // closes the menu when that screen is showing.
        if (action == "mods" && !g.closing && !g.afterPress) {
            if (!g.open) {
                Play(kSndPause);
                Open("mods key", false);
                OpenMods(false);
            } else if (g_screen == Screen::Mods) {
                Close("mods key");
                Play(kSndBack);
            } else {
                OpenMods(false);
                Play(kSndDecide);
            }
            continue;
        }
        if ((action == "tab_prev" || action == "tab_next") && g.open && !g.closing && !g.afterPress) {
            Dispatch(action == "tab_prev" ? Cmd::TabPrev : Cmd::TabNext, "tab binding");
            continue;
        }
        if (!g.open || g.closing || g.afterPress) {
            if (e.type == SDL_EVENT_KEY_UP && e.key.scancode == g.heldKey) g.heldKey = SDL_SCANCODE_UNKNOWN;
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_UP && e.gbutton.which == g.heldPad && e.gbutton.button == g.heldButton) {
                g.heldButton = -1;
            }
            continue;
        }
        switch (e.type) {
        case SDL_EVENT_KEY_DOWN: OnKey(e.key); break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: OnButton(e.gbutton); break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: OnAxis(e.gaxis); break;
        default: break;
        }
        if (g_bind.capturing) return; // the rest of the batch belongs to the capture
    }
}

// ---- Drawing --------------------------------------------------------------------------------------

struct Prompt {
    std::string word;
    std::string pad; // SDL position name of the controller button
    std::string key; // keyboard key name
};
// Select / Back show the game's own menu bindings (confirm = 2, back = 1), the keys its menus show.
Prompt MenuPrompt(const char* word, const char* action) {
    return {word, nsmbw_controls::MenuPromptGlyph(action, false), nsmbw_controls::MenuPromptGlyph(action, true)};
}

// The prompts' row: inside the window's bottom edge (the frame starts at -162).
constexpr float kPromptY = -136;

// Prompts at the bottom right, glyph then word, laid out from the right edge (last one first).
void DrawPrompts(const draw::Canvas& c, float y, std::initializer_list<Prompt> prompts) {
    float x = 262;
    for (auto it = std::rbegin(prompts); it != std::rend(prompts); ++it) {
        x -= c.Text(it->word, x, y, 17, {.align = Align::Right, .outline = true}) + 14;
        if (const ImTextureID tex = nsmbw_button_glyphs::PromptTexture(it->pad.c_str(), it->key.c_str());
            tex != ImTextureID{}) {
            c.Image(tex, x, y, 24);
        }
        x -= 22;
    }
}

// labelX / labelSize: the Mods screen draws its rows in a right-hand column (2026-11-30).
void DrawRow(const draw::Canvas& c, const Row& r, float y, bool focused, float labelX = -262, float labelSize = 22) {
    c.Label(r.label, labelX, y, labelSize, Align::Left, false, focused ? draw::kWhite : Rgb(225, 235, 225));
    switch (r.kind) {
    case Kind::Picker: {
        const std::string& text = r.options.empty() ? std::string() : r.options[size_t(std::clamp(r.value, 0, int(r.options.size()) - 1))];
        // A wide picker spans the same width as a Player row (its controller button, 51..126+75,
        // plus Rebind, to 242+34 = 276; buttons draw about 7% narrower than the width asked for, hence
        // 242 for a 225-wide span), so the "Button prompts" row lines up with the rows above it.
        // A selected button draws 1.13x larger, which put this row's right end, arrows and cursor
        // past the window frame (developer screenshot, 2026-11-07). So this row is drawn at the same
        // size selected or not, with the arrows inside its ends (negative gap) and the cursor
        // hugging it; its edges then stay on the Player rows' span.
        const float cx = r.wide ? 165.5f : 150, bw = r.wide ? 240.0f : 180.0f, gap = r.wide ? -22.0f : 16.0f;
        if (focused && g.pressPending) c.Press(cx, y, bw);
        const ImVec2 size = c.Button(text, cx, y, bw, 21, focused, 17, false, true, r.wide);
        if (focused) {
            if (r.set) {
                c.Mario("<", cx - size.x / 2 - gap, y, 26, kNumberTop, kNumberBottom);
                c.Mario(">", cx + size.x / 2 + gap, y, 26, kNumberTop, kNumberBottom);
            }
            c.Cursor(cx, y, size.x + (r.set && !r.wide ? 52 : 4), size.y + 4, 0.55f);
        }
        break;
    }
    case Kind::Player: {
        // The controller name with the player's Rebind button right against it (the picker's frame
        // edge, 126 + 157/2, meets Rebind's, 242 - 75/2).
        const bool onPick = focused && !g.rebindFocused, onRebind = focused && g.rebindFocused;
        const std::string& text = r.options.empty() ? std::string() : r.options[size_t(std::clamp(r.value, 0, int(r.options.size()) - 1))];
        const ImVec2 size = c.Button(text, 126, y, 150, 21, onPick, 17, false, true);
        if (onPick) c.Cursor(126, y, size.x + 4, size.y + 4, 0.55f);
        if (onRebind && g.pressPending) c.Press(242, y, 68);
        const ImVec2 rebind = c.Button(T("Rebind"), 242, y, 68, 21, onRebind, 17, r.dim, true);
        if (onRebind) c.Cursor(242, y, rebind.x, rebind.y, 0.55f);
        break;
    }
    case Kind::Toggle:
        for (int j = 0; j < 2; ++j) {
            const bool chosen = (r.value != 0) == (j == 0);
            const float x = 106 + j * 90.0f;
            if (focused && chosen && g.pressPending) c.Press(x, y, 80);
            const ImVec2 size = c.Button(T(j == 0 ? "On" : "Off"), x, y, 80, 21, chosen, 17, !chosen);
            if (focused && chosen) c.Cursor(x, y, size.x, size.y, 0.55f);
        }
        break;
    case Kind::Action: {
        const std::string& text = r.options.empty() ? std::string() : r.options[0];
        if (focused && g.pressPending) c.Press(150, y, 160);
        const ImVec2 size = c.Button(text, 150, y, 160, 21, focused, 17, false, true); // 160: selected (1.13x) it spans the toggles above
        if (focused) c.Cursor(150, y, size.x + 4, size.y + 4, 0.55f);
        break;
    }
    case Kind::Slider: {
        const float cx = 128, w = 190, h = 14, pct = float(std::clamp(r.value, 0, 100)), fw = w * pct / 100;
        c.Rect(cx, y, w, h, Rgb(0, 0, 0, 150), Rgb(0, 0, 0, 150));
        if (fw > 0) {
            c.Rect(cx - w / 2 + fw / 2, y, fw, h, focused ? Rgb(0, 150, 70) : Rgb(140, 220, 90),
                   focused ? Rgb(240, 255, 50) : Rgb(255, 250, 128));
        }
        c.Window4(cx, y, w + 5, h + 6, 8);
        c.Mario(std::to_string(r.value), 258, y, 26, kNumberTop, kNumberBottom);
        if (focused) c.Cursor(cx, y, w + 6, h + 10, 0.55f);
        break;
    }
    }
}

void DrawOptions(const draw::Canvas& c) {
    c.Mario(T("Options"), 0, 132, 40);
    constexpr float span = 512, step = span / kTabs.size();
    for (size_t i = 0; i < kTabs.size(); ++i) {
        c.Button(T(kTabs[i]), -span / 2 + step * (float(i) + 0.5f), 94, step - 12, 30, int(i) == g.tab, 19);
    }
    c.Rect(0, 70, 540, 1.5f, Rgb(255, 255, 255, 70), Rgb(255, 255, 255, 70));

    const std::vector<Row> rows = BuildRows(g.tab);
    int& focus = g.focus[size_t(g.tab)];
    focus = rows.empty() ? 0 : std::clamp(focus, 0, int(rows.size()) - 1);
    for (size_t i = 0; i < rows.size(); ++i) DrawRow(c, rows[i], RowY(i, rows.size()), int(i) == focus);

    c.Rect(0, -98, 540, 1.5f, Rgb(255, 255, 255, 70), Rgb(255, 255, 255, 70));
    // No description lines (turned down as too long, 2026-10-29); only a note that matters, such as
    // a restart being needed.
    if (!rows.empty() && !rows[size_t(focus)].note.empty()) {
        c.Text(rows[size_t(focus)].note, -262, kPromptY, 16, {.white = Rgb(255, 255, 80), .align = Align::Left, .outline = true});
    }
    DrawPrompts(c, kPromptY, {MenuPrompt(T("Select"), "confirm"), MenuPrompt(T("Back"), "back")});
}

void DrawMods(const draw::Canvas& c) {
    c.Mario(T("Mods"), 0, 132, 40);
    const int n = int(g_mods.list.size());
    if (n == 0) {
        c.Rect(0, 70, 540, 1.5f, Rgb(255, 255, 255, 70), Rgb(255, 255, 255, 70));
        c.Label(T("No mods installed"), 0, 20, 22, Align::Center, false);
        c.Text(T("Add mods in setup: hold Shift when starting"), 0, -15, 17, {.align = Align::Center, .outline = true});
        c.Rect(0, -98, 540, 1.5f, Rgb(255, 255, 255, 70), Rgb(255, 255, 255, 70));
        DrawPrompts(c, kPromptY, {MenuPrompt(T("Back"), "back")});
        return;
    }
    g_mods.tab = std::clamp(g_mods.tab, 0, n - 1);
    const mods::Mod& hovered = g_mods.list[size_t(g_mods.tab)];
    const draw::TextStyle header{.white = Rgb(200, 215, 230), .outline = true};

    // Column headers: how far down the list is, and the hovered mod's full name over its settings.
    constexpr float kListX = -185, kListW = 170, kDividerX = -88, kRowLabelX = -76;
    if (n > kModRowsShown) {
        c.Text(Fmt(T("%d-%d of %d"), g_mods.listScroll + 1, std::min(n, g_mods.listScroll + kModRowsShown), n),
               kListX, 88, 15, header);
    }
    c.Label(Shorten(hovered.name, 30), kRowLabelX, 88, 20, Align::Left, false, draw::kWhite);
    c.Rect(0, 70, 540, 1.5f, Rgb(255, 255, 255, 70), Rgb(255, 255, 255, 70));
    c.Rect(kDividerX, -14, 1.5f, 150, Rgb(255, 255, 255, 70), Rgb(255, 255, 255, 70));

    // Left: the mods, scrolled so the hovered one shows. A mod that is off is drawn dimmed.
    if (g_mods.tab < g_mods.listScroll) g_mods.listScroll = g_mods.tab;
    if (g_mods.tab >= g_mods.listScroll + kModRowsShown) g_mods.listScroll = g_mods.tab - kModRowsShown + 1;
    g_mods.listScroll = std::clamp(g_mods.listScroll, 0, std::max(0, n - kModRowsShown));
    const int listShown = std::min(n - g_mods.listScroll, kModRowsShown);
    for (int k = 0; k < listShown; ++k) {
        const int i = g_mods.listScroll + k;
        const mods::Mod& mod = g_mods.list[size_t(i)];
        const float y = RowY(size_t(k), size_t(kModRowsShown));
        const bool hover = i == g_mods.tab, cursor = hover && !g_mods.onRight;
        if (cursor && g.pressPending) c.Press(kListX, y, kListW);
        const ImVec2 size = c.Button(Shorten(mod.name, 19), kListX, y, kListW, 21, hover, 16, !mod.enabled, true);
        if (cursor) c.Cursor(kListX, y, size.x + 4, size.y + 4, 0.55f);
    }

    // Right: the hovered mod's settings; the cursor is here only after Select.
    const std::vector<Row> rows = BuildModRows();
    const int rn = int(rows.size());
    g_mods.row = rn == 0 ? 0 : std::clamp(g_mods.row, 0, rn - 1);
    g_mods.scroll = std::clamp(g_mods.scroll, 0, std::max(0, rn - kModRowsShown));
    const int visible = std::min(rn - g_mods.scroll, kModRowsShown);
    for (int k = 0; k < visible; ++k) {
        const int i = g_mods.scroll + k;
        DrawRow(c, rows[size_t(i)], RowY(size_t(k), size_t(kModRowsShown)), g_mods.onRight && i == g_mods.row,
                kRowLabelX, 18);
    }
    if (rn > kModRowsShown) {
        draw::TextStyle right = header;
        right.align = Align::Right;
        c.Text(Fmt(T("%d-%d of %d"), g_mods.scroll + 1, std::min(rn, g_mods.scroll + kModRowsShown), rn), 262, -88, 15, right);
    }

    c.Rect(0, -98, 540, 1.5f, Rgb(255, 255, 255, 70), Rgb(255, 255, 255, 70));
    std::string note;
    if (g_mods.onRight && rn > 0) note = rows[size_t(g_mods.row)].note;
    else if (!hovered.forThisGame) note = T("Not for this disc");
    else note = T("Select a mod to change its settings");
    if (!note.empty()) {
        c.Text(note, -262, kPromptY, 16, {.white = Rgb(255, 255, 80), .align = Align::Left, .outline = true});
    }
    DrawPrompts(c, kPromptY, {MenuPrompt(T("Select"), "confirm"), MenuPrompt(T("Back"), "back")});
}

// One control of a slot: its glyph, or its name when there's no glyph (F keys: "F10").
void DrawControl(const draw::Canvas& c, const std::string& name, bool key, float x, float y, float size) {
    if (const ImTextureID tex = nsmbw_button_glyphs::ControlTexture(name.c_str(), key); tex != ImTextureID{}) {
        c.Image(tex, x, y, size);
        return;
    }
    std::string text = name;
    if (key && text.size() >= 2 && text[0] == 'f' && text[1] >= '1' && text[1] <= '9') text[0] = 'F';
    c.Text(text, x, y, size * 0.6f, {.outline = true});
}

// One binding slot: the control's glyph, a dash when empty; a combination ("back+start") is its
// glyphs side by side, smaller, so it still fits the slot's 50 units.
void DrawSlot(const draw::Canvas& c, const std::string& name, bool key, float x, float y) {
    if (name.empty()) {
        c.Text("-", x, y, 17, {.white = Rgb(150, 160, 170), .outline = true});
        return;
    }
    std::vector<std::string> parts;
    for (size_t start = 0;;) {
        const size_t plus = name.find('+', start);
        parts.push_back(name.substr(start, plus - start));
        if (plus == std::string::npos) break;
        start = plus + 1;
    }
    if (parts.size() == 1) {
        DrawControl(c, name, key, x, y, 22);
        return;
    }
    const float size = parts.size() == 2 ? 17.0f : 14.0f, step = size + 1;
    float px = x - step * float(parts.size() - 1) / 2;
    for (const auto& part : parts) {
        DrawControl(c, part, key, px, y, size);
        px += step;
    }
}

void DrawBindings(const draw::Canvas& c) {
    const Context ctx = kBindContexts[size_t(g_bind.tab)];
    const std::vector<nsmbw_controls::BoundAction> rows = nsmbw_controls::Bindings(g_bind.player, ctx);
    const int n = int(rows.size());
    g_bind.row = n == 0 ? 0 : std::clamp(g_bind.row, 0, n - 1);
    g_bind.scroll = std::clamp(g_bind.scroll, 0, std::max(0, n - kBindRowsShown));
    g_bind.slot = std::clamp(g_bind.slot, 0, BindSlots() - 1);

    c.Mario(Fmt(T("Player %d buttons"), int(g_bind.player + 1)), 0, 132, 34);
    constexpr float span = 450, step = span / kBindTabs.size();
    for (size_t i = 0; i < kBindTabs.size(); ++i) {
        c.Button(T(kBindTabs[i]), -span / 2 + step * (float(i) + 0.5f), 94, step - 12, 30, int(i) == g_bind.tab, 19);
    }
    c.Rect(0, 70, 540, 1.5f, Rgb(255, 255, 255, 70), Rgb(255, 255, 255, 70));

    const draw::TextStyle header{.white = Rgb(200, 215, 230), .outline = true};
    c.Text(T("Controller"), 70, 58, 15, header);
    c.Text(T("Keyboard"), 205, 58, 15, header);
    if (n > kBindRowsShown) {
        draw::TextStyle count = header;
        count.align = Align::Right;
        c.Text(Fmt(T("%d-%d of %d"), g_bind.scroll + 1, std::min(n, g_bind.scroll + kBindRowsShown), n),
               -150, 58, 15, count);
    }
    constexpr float kSlotX[4] = {45, 95, 180, 230};
    for (int k = 0; k < kBindRowsShown && g_bind.scroll + k < n; ++k) {
        const int i = g_bind.scroll + k;
        const float y = 38 - 24.0f * float(k);
        const bool focusedRow = i == g_bind.row;
        c.Label(T(rows[size_t(i)].label.c_str()), -262, y, 20, Align::Left, false, focusedRow ? draw::kWhite : Rgb(215, 225, 215));
        for (int s = 0; s < BindSlots(); ++s) {
            const bool key = s >= 2;
            DrawSlot(c, key ? rows[size_t(i)].keys[s - 2] : rows[size_t(i)].pads[s], key, kSlotX[s], y);
            if (focusedRow && s == g_bind.slot) c.Cursor(kSlotX[s], y, 26, 22, 0.42f);
        }
    }

    c.Rect(0, -98, 540, 1.5f, Rgb(255, 255, 255, 70), Rgb(255, 255, 255, 70));
    DrawPrompts(c, kPromptY, {MenuPrompt(T("Change"), "confirm"), {T("Clear"), "west", "delete"}, {T("Reset"), "north", "r"},
                              MenuPrompt(T("Back"), "back")});

    if (g_bind.capturing && n > 0) {
        c.FillDisplay(Rgb(0, 0, 0, 110));
        c.PauseWindow(0, 0, 340, 124, 225);
        c.Label(T(g_bind.slot >= 2 ? "Press a key for" : "Press a button for"), 0, 30, 20, Align::Center, false);
        c.Mario(T(rows[size_t(g_bind.row)].label.c_str()), 0, 0, 30, kNumberTop, kNumberBottom);
        if (const ImTextureID esc = nsmbw_button_glyphs::ControlTexture("escape", true); esc != ImTextureID{}) {
            c.Image(esc, -82, -36, 22);
        }
        c.Text(T("Cancel"), -66, -36, 16, {.align = Align::Left, .outline = true});
        if (const ImTextureID del = nsmbw_button_glyphs::ControlTexture("delete", true); del != ImTextureID{}) {
            c.Image(del, 22, -36, 22);
        }
        c.Text(T("Clear"), 38, -36, 16, {.align = Align::Left, .outline = true});
    }
}

// Set on the game thread by the pause window's Options button (nsmbw_pause_options.cpp) once that
// window has played its press and out animations; opened here on the next frame. The game already
// played its own decide sound.
std::atomic<bool> g_openFromPause{false};

// First launch: the menu opens by itself once, at startup before the title screen, so a new player
// sees the settings before playing (developer request, 2026-10-29). "Once" is a marker file next
// to nsmbw_controls.ini, written when the menu opens. The game is held behind it like any other
// open (SetGameStopped): in a 2026-10-29 run the boot scene made no progress until the menu was
// closed, and the title loaded right after. No pause sound: the game's sound archive may not be loaded yet this
// early. Scripted test runs (NSMBW_AUTO_PRESS_SELFTEST) never get it, since their presses would
// land in the menu; NSMBW_FIRST_LAUNCH_OPTIONS=1 forces it.
void OpenOnFirstLaunch() {
    static bool done = false;
    static float firstFrame = -1;
    if (done) return;
    const auto marker = RuntimeConfigFile::ApplicationDataDirectory() / "options_menu_shown";
    static const bool forced = std::getenv("NSMBW_FIRST_LAUNCH_OPTIONS") != nullptr;
    if (!forced) {
        std::error_code ec;
        if (std::getenv("NSMBW_AUTO_PRESS_SELFTEST") != nullptr || std::filesystem::exists(marker, ec)) {
            done = true;
            return;
        }
    }
    // Half a second after the window's first frame, so the in-animation isn't lost to start-up hitches.
    const float now = draw::Now();
    if (firstFrame < 0) firstFrame = now;
    if (now - firstFrame < 30) return;
    done = true;
    std::error_code ec;
    std::filesystem::create_directories(marker.parent_path(), ec);
    std::ofstream(marker) << "The options menu opened by itself on this install's first launch.\n";
    Open("first launch", false);
}

// NSMBW_OPTIONS_MENU_TEST=<open>,<close>: test runs open the menu that many frames (60 fps menu time)
// after the first frame of scene <profile> in NSMBW_OPTIONS_MENU_TEST_SCENE (default 5), and close it
// again, without keyboard focus.
void RunScriptedOpenClose() {
    static const char* spec = std::getenv("NSMBW_OPTIONS_MENU_TEST");
    if (spec == nullptr) return;
    static int openAt = -1, closeAt = -1;
    static uint32_t scene = 5;
    static float sceneStart = -1;
    static int step = 0;
    if (openAt < 0) {
        std::sscanf(spec, "%d,%d", &openAt, &closeAt);
        if (const char* s = std::getenv("NSMBW_OPTIONS_MENU_TEST_SCENE")) scene = uint32_t(std::atoi(s));
    }
    if (sceneStart < 0) {
        if (g_nsmbwCurrentSceneProfile != scene) return;
        sceneStart = draw::Now();
    }
    const float t = draw::Now() - sceneStart;
    if (step == 0 && t >= openAt) {
        Play(kSndPause);
        Open("test", false);
        // NSMBW_OPTIONS_MENU_TEST_TAB=<0..3> starts on that tab, so a test can screenshot it.
        if (const char* tab = std::getenv("NSMBW_OPTIONS_MENU_TEST_TAB")) {
            g.tab = std::clamp(std::atoi(tab), 0, int(kTabs.size()) - 1);
        }
        // NSMBW_OPTIONS_MENU_TEST_ROW=<n> puts the cursor on that row of the tab (tests the focused look).
        if (const char* row = std::getenv("NSMBW_OPTIONS_MENU_TEST_ROW")) g.focus[size_t(g.tab)] = std::atoi(row);
        // NSMBW_OPTIONS_MENU_TEST_SCREEN=mods opens the Mods screen as its own key does (the _TAB value
        // then picks the mod, _ROW the row).
        if (const char* s = std::getenv("NSMBW_OPTIONS_MENU_TEST_SCREEN"); s != nullptr && std::string(s) == "mods") {
            OpenMods(false);
            if (const char* tab = std::getenv("NSMBW_OPTIONS_MENU_TEST_TAB")) g_mods.tab = std::atoi(tab);
            if (const char* row = std::getenv("NSMBW_OPTIONS_MENU_TEST_ROW")) {
                g_mods.row = std::atoi(row);
                g_mods.onRight = true;
            }
        }
        step = 1;
    } else if (step == 1 && t < closeAt) {
        // NSMBW_OPTIONS_MENU_TEST_SELECT=<t>[,<t>...]: press Select at those times (same units as
        // the open time), e.g. to arm and then use System > Quit game.
        static std::vector<int> selects = [] {
            std::vector<int> v;
            if (const char* e = std::getenv("NSMBW_OPTIONS_MENU_TEST_SELECT")) {
                for (const char* q = e; *q;) {
                    v.push_back(std::atoi(q));
                    while (*q && *q != ',') ++q;
                    if (*q == ',') ++q;
                }
            }
            return v;
        }();
        static size_t next = 0;
        if (next < selects.size() && t >= selects[next]) {
            ++next;
            if (g_screen == Screen::Mods) Dispatch(Cmd::Select, "test");
            else Change(0, true);
        }
        // NSMBW_OPTIONS_MENU_TEST_KEYS=<t>:<cmd>[,...] sends menu commands at those times (cmd: up,
        // down, left, right, select, back, tab-, tab+), for scripting the Mods screen.
        static std::vector<std::pair<int, Cmd>> keys = [] {
            std::vector<std::pair<int, Cmd>> v;
            if (const char* e = std::getenv("NSMBW_OPTIONS_MENU_TEST_KEYS")) {
                static const std::pair<const char*, Cmd> kCmds[] = {
                    {"up", Cmd::Up}, {"down", Cmd::Down}, {"left", Cmd::Left}, {"right", Cmd::Right},
                    {"select", Cmd::Select}, {"back", Cmd::Back}, {"tab-", Cmd::TabPrev}, {"tab+", Cmd::TabNext}};
                std::string s = e;
                for (size_t pos = 0; pos < s.size();) {
                    const size_t comma = std::min(s.find(',', pos), s.size());
                    const std::string item = s.substr(pos, comma - pos);
                    const size_t colon = item.find(':');
                    if (colon != std::string::npos) {
                        for (const auto& [name, cmd] : kCmds) {
                            if (item.substr(colon + 1) == name) v.push_back({std::atoi(item.c_str()), cmd});
                        }
                    }
                    pos = comma + 1;
                }
            }
            return v;
        }();
        static size_t nextKey = 0;
        while (nextKey < keys.size() && t >= keys[nextKey].first) {
            Dispatch(keys[nextKey].second, "test");
            ++nextKey;
        }
    } else if (step == 1 && t >= closeAt) {
        Close("test");
        step = 2;
    }
}

void Draw() noexcept {
    RunScriptedOpenClose();
    if (!g.open && g_openFromPause.exchange(false)) Open("pause menu", true);
    if (!g.open) OpenOnFirstLaunch();
    if (!g.open) {
        ClearHeldIfReleased();
        nsmbw_movie_skip::Draw();
        nsmbw_title_quit::Draw();
        nsmbw_title_biome::Draw();
        nsmbw_level_timer::Draw();
        nsmbw_death_counter::Draw();
        return;
    }
    if (!art::Load()) { // logged once by Load; without the art there is nothing to draw with
        Close("menu art missing");
        FinishClose();
        return;
    }
    // Re-assert every frame: a scene change can reset the stop word while the menu is open.
    SetGameStopped(true);
    const float now = draw::Now();
    if (g.afterPress && now >= g.afterPressAt) {
        const auto action = std::move(g.afterPress);
        g.afterPress = nullptr;
        action();
    }
    // The pause window's own in / out scale; the dimming follows it.
    float zoom = draw::WindowIn(now - g.openedAt);
    if (g.closing) {
        const float t = now - g.closingAt;
        if (t >= draw::kWindowFrames) {
            FinishClose();
            return;
        }
        zoom = std::min(zoom, draw::WindowOut(t));
    }
    const float fade = g.closing ? zoom : std::min(1.0f, (now - g.openedAt) / draw::kWindowFrames);
    const draw::Canvas c(/*shrinkOthers=*/true, zoom); // rows and tabs are too close for grown buttons
    if (g_screen == Screen::Options || g.closing) c.FillDisplay(Rgb(0, 0, 0, uint8_t(128 * std::clamp(fade, 0.0f, 1.0f))));
    else c.FillDisplay(Rgb(0, 0, 0, 128));
    c.PauseWindow(0, -2, 588, 334);
    if (g_screen == Screen::Bindings) DrawBindings(c);
    else if (g_screen == Screen::Mods) DrawMods(c);
    else DrawOptions(c);
    g.pressPending = false;
}

} // namespace

int32_t TakeSound() noexcept {
    std::lock_guard lock(g_soundMutex);
    if (g_sounds.empty()) return -1;
    const int32_t sound = g_sounds.front();
    g_sounds.erase(g_sounds.begin());
    return sound;
}

void Register() noexcept {
    settings_overlay::SetProductMenu({&IsOpen, &SetOpen, &HandleEvents, &Draw});
}

} // namespace nsmbw_options_menu

extern "C" int32_t NsmbwOptionsMenuTakeSound() { return nsmbw_options_menu::TakeSound(); }
extern "C" int64_t NsmbwOptionsMenuTakeSoundPauseWord() { return nsmbw_options_menu::g_soundPauseWord.exchange(-1); }
extern "C" void NsmbwOptionsMenuRequestOpen() { nsmbw_options_menu::g_openFromPause = true; }
extern "C" bool NsmbwOptionsMenuTakeReturnToPause() { return nsmbw_options_menu::g_returnToPause.exchange(false); }
// Open, closing, or its close key still held (the game stays stopped until all three are over).
extern "C" bool NsmbwOptionsMenuIsOpen() { return nsmbw_options_menu::IsOpen(); }
