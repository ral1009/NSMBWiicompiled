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
#include "nsmbw_menu_mouse.h"
#include "nsmbw_menu_text.h"
#include "nsmbw_movie_skip.h"
#include "nsmbw_title_biome.h"
#include "nsmbw_title_quit.h"
#include "nsmbw_death_counter.h"
#include "nsmbw_course_records.h"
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
// Tab order and names (developer, 2026-11-30: Gameplay, Input, Graphics, Audio, System; Controls
// renamed Input). NSMBW_OPTIONS_MENU_TEST_TAB counts in this order.
constexpr std::array<const char*, 5> kTabs = {"Gameplay", "Input", "Graphics", "Audio", "System"};
enum TabId { kGameplayTab, kInputTab, kGraphicsTab, kAudioTab, kSystemTab };

// One grid for every row (artifact "NSMBW Menu Polish", 2026-11-30): a label at the content's left
// edge and one control box at its right edge, the same size on every row and tab, so the cursor
// never jumps sideways. Until then each row kind centred its button at its own x (pickers 150,
// toggles 106 / 196, actions 150, sliders 128, players 126 + 242), the selected button grew 1.13x,
// and a six-row tab packed rows 25 apart instead of 30: the "buttons in random places" report.
// Five rows show at once, 30 apart as before; a tab with more scrolls (developer: "don't squeeze").
constexpr int kRowsShown = 5;
float RowY(int k) { return 50.0f - 30.0f * float(k); }

// The window grows with the game's picture on an ultrawide screen (developer request): 588 units
// at 16:9, up to 778 at 21:9. It follows the running aspect ratio, not the display, so a 16:9
// picture pillarboxed in a 21:9 window keeps the 16:9 window. Labels stay at the window's left
// edge; the control box widens from 202 to 280 units and stays at its right edge.
struct Layout {
    float hw;        // half the window's width
    float left;      // label x (left-aligned)
    float right;     // content's right edge: control box end, prompts' right end
    float bx0, bx1;  // control box
    float sep;       // half the width of the separator lines
    float tabs;      // tab bar width
    float bcx() const { return (bx0 + bx1) / 2; }
};
Layout MakeLayout(const draw::Canvas& c) {
    const auto& aspect = RuntimeConfigFile::RunningAspect();
    const float picture = aspect.fourThree || aspect.den == 0 ? 304.0f : 171.0f * float(aspect.num) / float(aspect.den);
    const float hw = std::clamp(std::min(picture, c.HalfWidthUnits()) - 10.0f, 294.0f, 389.0f);
    const float boxW = 202.0f + (hw - 294.0f) * (78.0f / 95.0f);
    Layout l;
    l.hw = hw;
    l.left = -(hw - 32);
    l.right = hw - 32;
    l.bx0 = l.right - boxW;
    l.bx1 = l.right;
    l.sep = hw - 24;
    l.tabs = 2 * hw - 76;
    return l;
}

// Link: a row that opens another screen (System > Mods).
enum class Kind { Picker, Toggle, Slider, Player, Action, Link };

struct Row {
    std::string label;
    Kind kind = Kind::Picker;
    std::vector<std::string> options; // Picker: shown values; Action: its button's text
    int value = 0;                    // Picker: option index; Toggle: 0 / 1; Slider: percent
    std::function<void(int)> set;     // applies a new value; empty = read only
    std::function<bool(int)> allowed; // Picker: options that may be chosen (all when empty)
    std::string note;                 // shown under the rows when it matters (a restart, no controller)
    bool dim = false; // Player: no controller
};

enum class MenuAudio { InGame, Startup };

struct State {
    bool open = false;      // drawn (also while closing)
    bool closing = false;   // playing the window's out animation; input is ignored
    float openedAt = 0;     // draw::Now() when the window (or a new screen) started coming in
    float closingAt = 0;
    bool fromPause = false; // opened by the pause window's Options button: hand back to it on close
    MenuAudio audio = MenuAudio::InGame;
    bool pressPending = false; // Select hit a button: play its press animation on the next draw
    // An action that waits for the press animation to finish (opening the bindings screen).
    std::function<void()> afterPress;
    float afterPressAt = 0;
    int tab = 0;
    std::array<int, kTabs.size()> focus{};
    std::array<int, kTabs.size()> scroll{}; // first row shown on each tab
    // Input tab (2026-11-30, developer's layout): the players as a list on the left, the chosen
    // player's settings on the right. inputOnRight = the cursor is on those settings.
    int inputPlayer = 0;
    bool inputOnRight = false;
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
void OpenBindings(uint32_t player);              // below (Input > Buttons)
std::string ModsRunningNote();                   // below

std::vector<Row> BuildRows(int tab) {
    std::vector<Row> rows;
    switch (tab) {
    case kGraphicsTab: {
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
        // "Frame interpolation" is labelled by what it sets (2026-11-30): the game's own 60 fps, or a
        // higher rate with the frames in between interpolated.
        rows.push_back({T("Frame rate"), Kind::Picker, {"60 fps", "120 fps", "180 fps", "240 fps", T("Match display")}, settings::FrameInterpolation(),
                        [](int v) { settings::SetFrameInterpolation(v); }, {},
                        T("Above 60 fps, frames in between are interpolated")});
        rows.push_back({T("HD textures"), Kind::Toggle, {}, settings::HdTextures() ? 1 : 0,
                        [](int v) { settings::SetHdTextures(v != 0); }, {},
                        settings::HdTexturesNeedRestart() ? T("Applies after a restart") : ""});
        rows.push_back({T("Game textures"), Kind::Picker, {T("Original"), T("Smooth"), T("Upscaled")}, settings::TextureFilter(),
                        [](int v) { settings::SetTextureFilter(v); }, {}, T("HD textures are used first when they are on")});
        rows.push_back({T("Anti-aliasing"), Kind::Picker, {T("Off"), "4x"}, settings::AntiAliasing() ? 1 : 0,
                        [](int v) { settings::SetAntiAliasing(v != 0); }, {}, T("Applies after a restart")});
        // Moved here from System (2026-11-30): it changes how the picture looks.
        rows.push_back({T("Copy filter"), Kind::Toggle, {}, settings::CopyFilterDisabled() ? 0 : 1,
                        [](int v) { settings::SetCopyFilterDisabled(v == 0); }});
        break;
    }
    case kAudioTab: {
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
    case kInputTab: {
        // The chosen player's settings (the list of players is drawn by DrawInputTab).
        const uint32_t p = uint32_t(std::clamp(g.inputPlayer, 0, 3));
        const std::string name = nsmbw_controls::PlayerControllerName(p);
        const bool hasController = !name.empty();
        const std::string using_ = hasController ? Fmt(T("Using: %s"), name.c_str()) : std::string(T("No controller for this player"));
        {
            Row r{T("Controller"), Kind::Picker};
            const auto choices = nsmbw_controls::ControllerChoices(p);
            std::vector<std::string> ids;
            for (const auto& choice : choices) {
                r.options.push_back(choice.label);
                ids.push_back(choice.id);
            }
            r.value = nsmbw_controls::ControllerChoiceIndex(p);
            r.set = [p, ids](int v) { nsmbw_controls::SetControllerChoice(p, ids[size_t(v)]); };
            r.note = using_;
            rows.push_back(std::move(r));
        }
        // Motion tilt (nsmbw_controls.cpp GyroTiltLocked), per player: roll a controller that has an
        // accelerometer to tilt the remote. Sensitivity is the roll that tilts fully: High 30
        // degrees, Medium 45, Low 60. Read only (dimmed) when this player's device has no sensor.
        {
            static constexpr int kRanges[] = {0, 60, 45, 30};
            Row motion{T("Motion tilt"), Kind::Picker, {T("Off"), T("Low"), T("Medium"), T("High")}};
            const int range = nsmbw_controls::GyroTiltRange(p);
            motion.value = 0;
            if (range > 0) { // nearest choice to a hand-edited value
                motion.value = 1;
                for (int i = 2; i < 4; ++i) {
                    if (std::abs(kRanges[i] - range) < std::abs(kRanges[motion.value] - range)) motion.value = i;
                }
            }
            if (nsmbw_controls::HasMotionSensor(p)) {
                motion.set = [p](int v) { nsmbw_controls::SetGyroTiltRange(p, kRanges[std::clamp(v, 0, 3)]); };
                motion.note = T("Roll the controller to tilt platforms");
            } else {
                motion.dim = true;
                motion.note = T("This controller has no motion sensor");
            }
            rows.push_back(std::move(motion));
        }
        // This player's bindings (the Player N buttons screen), after the button's press animation.
        {
            Row rebind{T("Buttons"), Kind::Action, {T("Rebind")}};
            rebind.set = [p](int) {
                g.afterPress = [p] { OpenBindings(p); };
                g.afterPressAt = draw::Now() + 8;
            };
            // Open with no controller too (developer, 2026-11-30): bindings are saved per player, so
            // they can be set up before a controller is connected.
            rebind.note = T("Change this player's buttons");
            rows.push_back(std::move(rebind));
        }
        // Which button pictures the game's prompts use. One style for everyone: the game draws each
        // prompt from one shared texture, which nsmbw_button_glyphs paints. Any style can be picked
        // with or without that controller; one that matches a connected pad is "(connected)".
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
        prompts.value = nsmbw_button_glyphs::ChoiceIndex();
        prompts.set = [](int v) { nsmbw_button_glyphs::SetChoice(v); };
        prompts.note = T("Same for every player");
        rows.push_back(std::move(prompts));
        break;
    }
    case kSystemTab: {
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
            Row row{T("Mods"), Kind::Link, {T("Open")}};
            row.set = [](int) {
                g.afterPress = [] { OpenMods(true); };
                g.afterPressAt = draw::Now() + 8;
            };
            row.note = ModsRunningNote();
            rows.push_back(std::move(row));
        }
        rows.push_back({T("Show FPS"), Kind::Toggle, {}, settings::ShowFps() ? 1 : 0, [](int v) { settings::SetShowFps(v != 0); }});
        // Quit game (developer request, 2026-11-29; the title's + + is the other way out). Exits the
        // way the window's close button does (ExitForAuroraWindowClose): nothing is saved, so progress
        // since the last save is lost, which the note says. Last row.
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
    case kGameplayTab: {
        // Changes to how the game plays (2026-11-30). Each applies from the next time it matters, so
        // none needs a note about restarting. Order: the two assists, co-op, the two practice
        // counters. Restart course moved to the pause menu (nsmbw_pause_options.cpp).
        // A death takes no life (nsmbw_infinite_lives.cpp, the decRest override).
        rows.push_back({T("Infinite lives"), Kind::Toggle, {}, settings::InfiniteLives() ? 1 : 0,
                        [](int v) { settings::SetInfiniteLives(v != 0); }, {},
                        T("On: losing a life doesn't lower your lives")});
        // The course clock stays at its start value (nsmbw_unlimited_time.cpp); the HUD's clock goes
        // at once (nsmbw_hud_live.cpp).
        rows.push_back({T("Unlimited time"), Kind::Toggle, {}, settings::UnlimitedTime() ? 1 : 0,
                        [](int v) { settings::SetUnlimitedTime(v != 0); }, {},
                        T("On: the course clock doesn't count down")});
        // On = the game's own freeze while a player grows or shrinks; off = the level keeps moving,
        // as the game itself does when its "player game stop" flag is clear (nsmbw_power_up_freeze.cpp).
        rows.push_back({T("Power-up freeze"), Kind::Toggle, {}, settings::PowerUpFreeze() ? 1 : 0,
                        [](int v) { settings::SetPowerUpFreeze(v != 0); }, {},
                        T("Off: the level keeps moving while Mario changes size")});
        // Off: co-op players pass through each other (nsmbw_player_collision.cpp, a copy of
        // dAcPy_c::ccCallBack).
        rows.push_back({T("Player collision"), Kind::Toggle, {}, settings::PlayerCollision() ? 1 : 0,
                        [](int v) { settings::SetPlayerCollision(v != 0); }, {},
                        T("Off: players pass through each other")});
        // Deaths shown in a course (nsmbw_death_counter.cpp): off, on this course, or since the game
        // started (2026-12-20, developer request). Two Config.toml keys: death_counter (on/off, as
        // before) and death_counter_all_levels, which keeps its value while the counter is off.
        rows.push_back({T("Death counter"), Kind::Picker, {T("Off"), T("This level"), T("All levels")},
                        !settings::DeathCounter() ? 0 : settings::DeathCounterAllLevels() ? 2 : 1,
                        [](int v) {
                            settings::SetDeathCounter(v != 0);
                            if (v != 0) settings::SetDeathCounterAllLevels(v == 2);
                        },
                        {}, T("This level: resets on entering another course")});
        // Rows under the world map's lives box for the course under the player (2026-12-20,
        // nsmbw_course_records.cpp): its deaths and best goal-pole time on this save file.
        rows.push_back({T("Map: level deaths"), Kind::Toggle, {}, settings::MapCourseDeaths() ? 1 : 0,
                        [](int v) { settings::SetMapCourseDeaths(v != 0); }, {},
                        T("Deaths in the level you stand on, on this file")});
        rows.push_back({T("Map: best time"), Kind::Toggle, {}, settings::MapBestTime() ? 1 : 0,
                        [](int v) { settings::SetMapBestTime(v != 0); }, {},
                        T("Fastest run from the start to the goal pole")});
        // Game-frame timer in a course (nsmbw_level_timer.cpp; counted in nsmbw_practice.cpp).
        rows.push_back({T("Level timer"), Kind::Toggle, {}, settings::LevelTimer() ? 1 : 0,
                        [](int v) { settings::SetLevelTimer(v != 0); }, {},
                        T("Stops at the goal pole")});
        // Parts of the course HUD (2026-12-02, developer request; the tab scrolls past five rows).
        // Applied to the game's HUD panes every frame (nsmbw_hud_live.cpp), so they change at once.
        rows.push_back({T("Show coins"), Kind::Toggle, {}, settings::HudCoins() ? 1 : 0,
                        [](int v) { settings::SetHudCoins(v != 0); }});
        rows.push_back({T("Show Star Coins"), Kind::Toggle, {}, settings::HudStarCoins() ? 1 : 0,
                        [](int v) { settings::SetHudStarCoins(v != 0); }});
        rows.push_back({T("Show score"), Kind::Toggle, {}, settings::HudScore() ? 1 : 0,
                        [](int v) { settings::SetHudScore(v != 0); }});
        break;
    }
    default: break;
    }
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
        const bool pauseAudio = stopped && g.audio == MenuAudio::InGame;
        if (pauseAudio != g_soundPaused && !oldSound) {
            g_soundPaused = pauseAudio;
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
    if (g.audio == MenuAudio::Startup) return;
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
// Mouse events since the last frame (HandleEvents fills it, Draw's HandleMouse acts on it).
struct MouseInput {
    bool moved = false;
    bool click = false;
    bool back = false;
    float wheel = 0;
} g_mouse;
// NSMBW_OPTIONS_MENU_TEST_CLICK (RunScriptedOpenClose): a click at this layout point instead of
// the pointer, so a test can press any control without moving the real mouse.
bool g_testClick = false;
ImVec2 g_testClickAt{};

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
    g.audio = MenuAudio::InGame;
    if (g.fromPause) g_returnToPause = true;
    g.fromPause = false;
}

void Open(const char* why, bool fromPause, MenuAudio audio = MenuAudio::InGame) {
    LogMenu("opened", why);
    g.open = true;
    g.closing = false;
    g.openedAt = draw::Now();
    g.fromPause = fromPause;
    g.audio = audio;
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
constexpr int kModRowsShown = kRowsShown;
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
    case Kind::Action: case Kind::Link:
        if (r.dim) {
            if (select) Play(kSndInvalid);
            return;
        }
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
        // Left / right choose the controller; Select opens this player's bindings. (Until
        // 2026-11-30 Select moved the cursor to a second stop on Rebind; one stop per row now.)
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
    // Stops at the first and last row (no wrap), scrolling the page as it goes.
    int& f = g.focus[size_t(g.tab)];
    const int next = std::clamp(f + dy, 0, n - 1);
    if (next == f) return;
    f = next;
    g.quitArmed = false;
    Play(kSndCursor);
}

void SwitchTab(int d) {
    const int n = int(kTabs.size());
    g.tab = ((g.tab + d) % n + n) % n;
    g.quitArmed = false;
    Play(kSndCursor);
}

// Returns true when the command closed the menu.
bool OptionsCommand(Cmd cmd, const char* why) {
    // Input tab: Up / Down pick a player; Right or Select go into that player's settings, Back (or
    // Left on the Buttons row) comes back to the list.
    if (g.tab == kInputTab && !g.inputOnRight) {
        switch (cmd) {
        case Cmd::Up: case Cmd::Down: {
            const int p = std::clamp(g.inputPlayer + (cmd == Cmd::Down ? 1 : -1), 0, 3);
            if (p != g.inputPlayer) {
                g.inputPlayer = p;
                Play(kSndCursor);
            }
            return false;
        }
        case Cmd::Right: case Cmd::Select:
            g.inputOnRight = true;
            g.focus[kInputTab] = 0;
            g.scroll[kInputTab] = 0;
            Play(cmd == Cmd::Select ? kSndDecide : kSndCursor);
            return false;
        case Cmd::Left: return false;
        default: break;
        }
    } else if (g.tab == kInputTab) {
        const std::vector<Row> rows = BuildRows(kInputTab);
        const int f = std::clamp(g.focus[kInputTab], 0, int(rows.size()) - 1);
        if (cmd == Cmd::Back || (cmd == Cmd::Left && rows[size_t(f)].kind == Kind::Action)) {
            g.inputOnRight = false;
            Play(kSndBack);
            return false;
        }
    }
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
            if (!g.open) nsmbw_menu_mouse::OnSdlEvent(e); // the mouse in the game's own menus
            if (e.type == SDL_EVENT_KEY_UP && e.key.scancode == g.heldKey) g.heldKey = SDL_SCANCODE_UNKNOWN;
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_UP && e.gbutton.which == g.heldPad && e.gbutton.button == g.heldButton) {
                g.heldButton = -1;
            }
            continue;
        }
        switch (e.type) {
        case SDL_EVENT_MOUSE_MOTION: g_mouse.moved = true; break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (e.button.button == SDL_BUTTON_LEFT) g_mouse.click = true;
            else if (e.button.button == SDL_BUTTON_RIGHT) g_mouse.back = true;
            break;
        case SDL_EVENT_MOUSE_WHEEL: g_mouse.wheel += e.wheel.y; break;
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
    Cmd cmd = Cmd::Select; // what a click on the prompt does
    std::string pad2, key2; // a second glyph (Tabs: previous / next)
};
// Select / Back show the game's own menu bindings (confirm = 2, back = 1), the keys its menus show.
Prompt MenuPrompt(const char* word, const char* action, Cmd cmd) {
    return {word, nsmbw_controls::MenuPromptGlyph(action, false), nsmbw_controls::MenuPromptGlyph(action, true), cmd};
}
// LB / RB (Q / E by default): the options menu's own tab bindings.
Prompt TabsPrompt() {
    using nsmbw_controls::MenuPromptGlyph;
    return {T("Tabs"), MenuPromptGlyph("tab_prev", false, Context::Options), MenuPromptGlyph("tab_prev", true, Context::Options),
            Cmd::TabNext, MenuPromptGlyph("tab_next", false, Context::Options), MenuPromptGlyph("tab_next", true, Context::Options)};
}

// The prompts' row: inside the window's bottom edge (the frame starts at -162).
constexpr float kPromptY = -136;
// Options and Mods: the yellow note gets its own line under the rows and the prompts sit below it.
// On one line a long note ran into the prompts once Tabs joined them (2026-11-30 screenshots).
constexpr float kNoteY = -113, kOptionsPromptY = -141;

// ---- Mouse (2026-11-30) ---------------------------------------------------------------------------
// Every button can be clicked (developer request). Each frame's drawing records where its controls
// are (layout units) and what a click there does; the next frame's mouse handling reads that list.
// Pointing at a row selects it, as the cursor keys would; the wheel scrolls; a right click is Back.
// settings_overlay already hides the pointer a few seconds after the mouse stops moving.
enum class HitKind { Row, Step, Set, Rebind, Activate, Slider, Tab, Prompt, ScrollBy, ScrollTrack, Mod, BindSlot, BindTab, PlayerItem };
struct Hit {
    float x0, y0, x1, y1;
    HitKind kind;
    int index = 0;  // row, tab, mod or binding row
    int value = 0;  // Step: -1 / +1; Set: the toggle value; ScrollBy: rows; BindSlot: the slot
    float a = 0, b = 0; // Slider: the bar's x range; ScrollTrack: its y range (top, bottom)
    Cmd cmd = Cmd::Select; // Prompt
};
std::vector<Hit> g_hits;
void AddHit(float cx, float cy, float w, float h, HitKind kind, int index = 0, int value = 0) {
    g_hits.push_back({cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2, kind, index, value});
}

// Last drawn hit under p; later hits (a row's own controls) win over earlier ones (the whole row).
const Hit* HitAt(ImVec2 p) {
    for (auto it = g_hits.rbegin(); it != g_hits.rend(); ++it) {
        if (p.x >= it->x0 && p.x <= it->x1 && p.y >= it->y0 && p.y <= it->y1) return &*it;
    }
    return nullptr;
}

// Options rows: the scroll keeps the selected row on the page; scrolling moves the selection with
// it when it would leave the page.
void KeepVisible(int& focus, int& scroll, int n) {
    focus = n == 0 ? 0 : std::clamp(focus, 0, n - 1);
    if (focus < scroll) scroll = focus;
    if (focus >= scroll + kRowsShown) scroll = focus - kRowsShown + 1;
    scroll = std::clamp(scroll, 0, std::max(0, n - kRowsShown));
}
void ScrollList(int& focus, int& scroll, int n, int d) {
    const int s = std::clamp(scroll + d, 0, std::max(0, n - kRowsShown));
    if (s == scroll) return;
    scroll = s;
    focus = std::clamp(focus, s, s + kRowsShown - 1);
    Play(kSndCursor);
}
void ScrollCurrent(int d) {
    if (g_screen == Screen::Options) {
        ScrollList(g.focus[size_t(g.tab)], g.scroll[size_t(g.tab)], int(BuildRows(g.tab).size()), d);
    } else if (g_screen == Screen::Mods) {
        if (g_mods.onRight) ScrollList(g_mods.row, g_mods.scroll, int(BuildModRows().size()), d);
        else ModsMoveMod(d);
    } else if (g_screen == Screen::Bindings) {
        Dispatch(d > 0 ? Cmd::Down : Cmd::Up, "wheel");
    }
}

void HoverHit(const Hit& h) {
    if (g_screen == Screen::Options) {
        if (h.kind == HitKind::Tab || h.kind == HitKind::Prompt || h.kind == HitKind::ScrollBy || h.kind == HitKind::ScrollTrack) return;
        if (h.kind == HitKind::PlayerItem) {
            if (g.inputPlayer != h.index || g.inputOnRight) {
                g.inputPlayer = h.index;
                g.inputOnRight = false;
                Play(kSndCursor);
            }
            return;
        }
        if (g.tab == kInputTab) g.inputOnRight = true;
        int& f = g.focus[size_t(g.tab)];
        if (f != h.index) {
            f = h.index;
            g.quitArmed = false;
            Play(kSndCursor);
        }
    } else if (g_screen == Screen::Mods) {
        if (h.kind == HitKind::Mod) {
            if (g_mods.tab != h.index || g_mods.onRight) {
                if (g_mods.tab != h.index) g_mods.row = g_mods.scroll = 0;
                g_mods.tab = h.index;
                g_mods.onRight = false;
                Play(kSndCursor);
            }
        } else if (h.kind != HitKind::Prompt && h.kind != HitKind::ScrollBy && h.kind != HitKind::ScrollTrack) {
            if (!g_mods.onRight || g_mods.row != h.index) {
                g_mods.onRight = true;
                g_mods.row = h.index;
                Play(kSndCursor);
            }
        }
    } else if (g_screen == Screen::Bindings && h.kind == HitKind::BindSlot) {
        if (g_bind.row != h.index || g_bind.slot != h.value) {
            g_bind.row = h.index;
            g_bind.slot = h.value;
            Play(kSndCursor);
        }
    }
}

void ClickHit(const Hit& h, ImVec2 p) {
    HoverHit(h);
    const bool mods = g_screen == Screen::Mods;
    switch (h.kind) {
    case HitKind::Row: break; // the label: selecting the row is enough
    case HitKind::Step:
        if (mods) ModsChange(h.value, false);
        else Change(h.value, false);
        break;
    case HitKind::Set: { // a toggle's On or Off: flips only when it isn't already that value
        const std::vector<Row> rows = mods ? BuildModRows() : BuildRows(g.tab);
        if (h.index < int(rows.size()) && (rows[size_t(h.index)].value != 0) != (h.value != 0)) {
            if (mods) ModsChange(1, true);
            else Change(1, true);
        }
        break;
    }
    case HitKind::Rebind: case HitKind::Activate:
        if (mods) ModsChange(1, true);
        else Change(1, true);
        break;
    case HitKind::Slider: {
        std::vector<Row> rows = BuildRows(g.tab);
        if (h.index >= int(rows.size()) || !rows[size_t(h.index)].set) break;
        const int v = int(std::lround(std::clamp((p.x - h.a) / (h.b - h.a), 0.0f, 1.0f) * 20.0f)) * 5;
        if (v != rows[size_t(h.index)].value) {
            rows[size_t(h.index)].set(v);
            Play(kSndCursor);
        }
        break;
    }
    case HitKind::Tab:
        if (h.index != g.tab) {
            g.tab = h.index;
            g.quitArmed = false;
            Play(kSndCursor);
        }
        break;
    case HitKind::BindTab:
        if (h.index != g_bind.tab) {
            g_bind.tab = h.index;
            g_bind.row = g_bind.scroll = 0;
            Play(kSndCursor);
        }
        break;
    case HitKind::Prompt: Dispatch(h.cmd, "click"); break;
    case HitKind::ScrollBy: ScrollCurrent(h.value); break;
    case HitKind::ScrollTrack: {
        const int n = mods ? int(BuildModRows().size()) : int(BuildRows(g.tab).size());
        int& focus = mods ? g_mods.row : g.focus[size_t(g.tab)];
        int& scroll = mods ? g_mods.scroll : g.scroll[size_t(g.tab)];
        const float frac = std::clamp((h.a - p.y) / (h.a - h.b), 0.0f, 1.0f);
        ScrollList(focus, scroll, n, int(std::lround(frac * float(std::max(0, n - kRowsShown)))) - scroll);
        break;
    }
    case HitKind::Mod: ModsEnterSettings(true); break;
    case HitKind::PlayerItem: Dispatch(Cmd::Select, "click"); break;
    case HitKind::BindSlot: Dispatch(Cmd::Select, "click"); break;
    }
}

void HandleMouse(const draw::Canvas& c) {
    const MouseInput m = g_mouse;
    g_mouse = {};
    if (g.closing || g.afterPress || g_bind.capturing || draw::Now() - g.openedAt < draw::kWindowFrames) return;
    const ImVec2 p = g_testClick ? g_testClickAt : c.Units(ImGui::GetIO().MousePos);
    g_testClick = false;
    const Hit* h = HitAt(p);
    if (h != nullptr && (m.moved || m.click)) HoverHit(*h);
    if (m.wheel != 0) ScrollCurrent(m.wheel > 0 ? -1 : 1);
    if (m.click && h != nullptr) ClickHit(*h, p);
    if (m.back) Dispatch(Cmd::Back, "right click");
}

// Prompts at the bottom right, glyph(s) then word, laid out from `right` (last one first). Each is
// also a button.
void DrawPrompts(const draw::Canvas& c, float right, float y, std::initializer_list<Prompt> prompts) {
    float x = right;
    for (auto it = std::rbegin(prompts); it != std::rend(prompts); ++it) {
        const float end = x;
        x -= c.Text(it->word, x, y, 17, {.align = Align::Right, .outline = true}) + 14;
        for (const auto& [pad, key] : {std::pair{it->pad2, it->key2}, std::pair{it->pad, it->key}}) {
            if (pad.empty() && key.empty()) continue;
            if (const ImTextureID tex = nsmbw_button_glyphs::PromptTexture(pad.c_str(), key.c_str()); tex != ImTextureID{}) {
                c.Image(tex, x, y, 24);
                x -= 25;
            }
        }
        g_hits.push_back({x + 10, y - 12, end + 2, y + 12, HitKind::Prompt, 0, 0, 0, 0, it->cmd});
        x += 3;
    }
}

// Grid buttons are drawn at the size asked for, selected or not: this canvas draws an unselected
// button at 1/1.13 of its width (shrinkOthers) and noGrow keeps a selected one there too, so the
// width and height asked of Button are 1.13x. Press() is keyed by that same width.
constexpr float kGridH = 21.0f, kGrow = 1.13f;
void GridButton(const draw::Canvas& c, std::string_view text, float cx, float y, float w, bool on, bool dim = false,
                float size = 17) {
    c.Button(text, cx, y, w * kGrow, kGridH * kGrow, on, size, dim, true, true);
}
void GridPress(const draw::Canvas& c, float cx, float y, float w) { c.Press(cx, y, w * kGrow); }

// A label that fits before the control box: a long one is drawn smaller rather than into the box.
void RowLabel(const draw::Canvas& c, const std::string& text, float x, float y, float size, float maxW, bool focused) {
    const float w = c.Measure(text, size);
    if (w > maxW && w > 0) size *= maxW / w;
    c.Label(text, x, y, size, Align::Left, false, focused ? draw::kWhite : Rgb(225, 235, 225));
}

// Text size for a value that must leave room for the < > arrows inside its button.
float FitSize(const draw::Canvas& c, const std::string& text, float maxW, float size = 17) {
    const float w = c.Measure(text, size);
    return w > maxW && w > 0 ? size * maxW / w : size;
}

// One row: label at labelX, control box at the layout's box. `index` is the row's number for clicks.
void DrawRow(const draw::Canvas& c, const Layout& L, const Row& r, int index, float y, bool focused, float labelX,
             float labelSize = 22) {
    const float boxW = L.bx1 - L.bx0, bw = boxW - 8, cx = L.bcx();
    AddHit((labelX + L.right) / 2, y, L.right - labelX + 8, 30, HitKind::Row, index);
    RowLabel(c, r.label, labelX, y, labelSize, L.bx0 - labelX - 10, focused);
    const std::string& text = r.options.empty() ? std::string() : r.options[size_t(std::clamp(r.value, 0, int(r.options.size()) - 1))];
    float cursorH = 27;
    switch (r.kind) {
    case Kind::Picker: {
        const bool arrows = r.set && r.options.size() > 1;
        if (focused && g.pressPending) GridPress(c, cx, y, bw);
        GridButton(c, text, cx, y, bw, focused, r.dim, FitSize(c, text, bw - (arrows ? 56 : 10)));
        if (arrows) {
            // Always shown, dimmer when the row isn't selected, so the mouse can see where to click.
            const uint8_t a = focused ? 255 : 150;
            const draw::Color top = Rgb(255, 255, 0, a), bottom = Rgb(20, 220, 0, a);
            c.Mario("<", L.bx0 + 14, y, 24, top, bottom);
            c.Mario(">", L.bx1 - 14, y, 24, top, bottom);
            AddHit(cx, y, boxW - 56, 30, HitKind::Step, index, 1);
            AddHit(L.bx0 + 14, y, 30, 30, HitKind::Step, index, -1);
            AddHit(L.bx1 - 14, y, 30, 30, HitKind::Step, index, 1);
        }
        break;
    }
    case Kind::Toggle: {
        // On and Off as the two halves of the box.
        const float half = (boxW - 6) / 2;
        for (int j = 0; j < 2; ++j) {
            const bool chosen = (r.value != 0) == (j == 0);
            const float x = L.bx0 + half / 2 + float(j) * (half + 6);
            if (focused && chosen && g.pressPending) GridPress(c, x, y, half - 8);
            GridButton(c, T(j == 0 ? "On" : "Off"), x, y, half - 8, chosen, !chosen);
            AddHit(x, y, half, 30, HitKind::Set, index, j == 0 ? 1 : 0);
        }
        break;
    }
    case Kind::Player: {
        // The controller (left / right pick it) and this player's Rebind (Select or a click).
        const float split = L.bx1 - 72, pcx = (L.bx0 + split) / 2, rcx = (split + 6 + L.bx1) / 2, rw = L.bx1 - split - 14;
        GridButton(c, text, pcx, y, split - L.bx0 - 8, focused, false, FitSize(c, text, split - L.bx0 - 16, 15));
        if (focused && g.pressPending) GridPress(c, rcx, y, rw);
        GridButton(c, T("Rebind"), rcx, y, rw, false, r.dim, 15);
        AddHit(pcx, y, split - L.bx0, 30, HitKind::Step, index, 1);
        AddHit(rcx, y, rw + 8, 30, HitKind::Rebind, index);
        break;
    }
    case Kind::Action: case Kind::Link: {
        if (focused && g.pressPending) GridPress(c, cx, y, bw);
        GridButton(c, text, cx, y, bw, focused, r.dim); // no > on a Link row (developer, 2026-11-30)
        AddHit(cx, y, boxW, 30, HitKind::Activate, index);
        break;
    }
    case Kind::Slider: {
        // The bar and its number share the box; the number is right-aligned at the box's end.
        const float x1 = L.bx1 - 52, sx = (L.bx0 + x1) / 2, w = x1 - L.bx0 - 6, h = 14, pct = float(std::clamp(r.value, 0, 100)), fw = w * pct / 100;
        c.Rect(sx, y, w, h, Rgb(0, 0, 0, 150), Rgb(0, 0, 0, 150));
        if (fw > 0) {
            c.Rect(sx - w / 2 + fw / 2, y, fw, h, focused ? Rgb(0, 150, 70) : Rgb(140, 220, 90),
                   focused ? Rgb(240, 255, 50) : Rgb(255, 250, 128));
        }
        c.Window4(sx, y, w + 5, h + 6, 8);
        c.Mario(std::to_string(r.value), L.bx1, y, 26, kNumberTop, kNumberBottom, Align::Right);
        Hit hit{sx - w / 2 - 4, y - 15, sx + w / 2 + 4, y + 15, HitKind::Slider, index};
        hit.a = sx - w / 2;
        hit.b = sx + w / 2;
        g_hits.push_back(hit);
        cursorH = 24;
        break;
    }
    }
    if (focused) c.Cursor(cx, y, boxW + 4, cursorH, 0.55f);
}

// A scroll bar at the right of the rows when a list has more than five: arrows at its ends and the
// track between them, all clickable.
void DrawScrollBar(const draw::Canvas& c, const Layout& L, int n, int scroll) {
    if (n <= kRowsShown) return;
    const float x = L.right + 15, top = 62, bottom = -82, trackTop = top - 10, trackBottom = bottom + 10;
    const float len = trackTop - trackBottom, maxScroll = float(n - kRowsShown);
    const draw::Color edge = Rgb(17, 45, 17);
    c.Arrow(x, top, 10, true, scroll > 0 ? Rgb(255, 255, 0) : Rgb(255, 255, 0, 90), edge);
    c.Arrow(x, bottom, 10, false, scroll < n - kRowsShown ? Rgb(255, 255, 0) : Rgb(255, 255, 0, 90), edge);
    AddHit(x, top, 18, 16, HitKind::ScrollBy, 0, -1);
    AddHit(x, bottom, 18, 16, HitKind::ScrollBy, 0, 1);
    c.Rect(x, (trackTop + trackBottom) / 2, 4, len, Rgb(0, 0, 0, 130), Rgb(0, 0, 0, 130));
    const float thumb = len * float(kRowsShown) / float(n), ty = trackTop - thumb / 2 - (len - thumb) * float(scroll) / maxScroll;
    c.Rect(x, ty, 4, thumb, kNumberTop, kNumberBottom);
    Hit track{x - 9, trackBottom, x + 9, trackTop, HitKind::ScrollTrack};
    track.a = trackTop;
    track.b = trackBottom;
    g_hits.push_back(track);
}

void Separator(const draw::Canvas& c, const Layout& L, float y) {
    c.Rect(0, y, 2 * L.sep, 1.5f, Rgb(255, 255, 255, 70), Rgb(255, 255, 255, 70));
}

// Input: Player 1-4 on the left (dimmed without a controller), the chosen player's rows on the
// right, on the same control box as the other tabs. The chosen player keeps a yellow mark while the
// cursor is on the right.
void DrawInputTab(const draw::Canvas& c, const Layout& L, const std::vector<Row>& rows) {
    const float listW = 140 + (L.hw - 294) * 0.75f, listX = L.left + listW / 2, divider = L.left + listW + 14,
                rowLabelX = divider + 12;
    for (int p = 0; p < 4; ++p) {
        const float y = RowY(p);
        const bool on = p == g.inputPlayer, cursor = on && !g.inputOnRight;
        const bool none = nsmbw_controls::PlayerControllerName(uint32_t(p)).empty();
        if (cursor && g.pressPending) GridPress(c, listX, y, listW);
        GridButton(c, Fmt(T("Player %d"), p + 1), listX, y, listW, on, none);
        if (cursor) c.Cursor(listX, y, listW + 4, 27, 0.55f);
        else if (on) c.Rect(listX + listW / 2 + 9, y, 3, 18, Rgb(255, 255, 80, 230), Rgb(255, 255, 80, 230));
        AddHit(listX, y, listW + 8, 30, HitKind::PlayerItem, p);
    }
    c.Rect(divider, -10, 1.5f, 150, Rgb(255, 255, 255, 70), Rgb(255, 255, 255, 70));
    const int f = std::clamp(g.focus[kInputTab], 0, int(rows.size()) - 1);
    for (int i = 0; i < int(rows.size()) && i < kRowsShown; ++i) {
        DrawRow(c, L, rows[size_t(i)], i, RowY(i), g.inputOnRight && i == f, rowLabelX, 20);
    }
}

void DrawOptions(const draw::Canvas& c, const Layout& L) {
    c.Mario(T("Options"), 0, 132, 40);
    const float span = L.tabs, step = span / float(kTabs.size());
    for (size_t i = 0; i < kTabs.size(); ++i) {
        const float x = -span / 2 + step * (float(i) + 0.5f);
        c.Button(T(kTabs[i]), x, 94, step - 12, 30, int(i) == g.tab, 19);
        AddHit(x, 94, step - 12, 30, HitKind::Tab, int(i));
    }
    Separator(c, L, 70);

    const std::vector<Row> rows = BuildRows(g.tab);
    const int n = int(rows.size());
    int& focus = g.focus[size_t(g.tab)];
    int& scroll = g.scroll[size_t(g.tab)];
    KeepVisible(focus, scroll, n);
    if (g.tab == kInputTab) {
        DrawInputTab(c, L, rows);
    } else {
        for (int k = 0; k < kRowsShown && scroll + k < n; ++k) {
            const int i = scroll + k;
            DrawRow(c, L, rows[size_t(i)], i, RowY(k), i == focus, L.left);
        }
        DrawScrollBar(c, L, n, scroll);
    }

    Separator(c, L, -98);
    // No description lines (turned down as too long, 2026-10-29); only a note that matters, such as
    // a restart being needed.
    // On the Input list the note names the chosen player's controller (the Controller row's note).
    const int noteRow = g.tab == kInputTab && !g.inputOnRight ? 0 : focus;
    if (n > 0 && !rows[size_t(noteRow)].note.empty()) {
        c.Text(rows[size_t(noteRow)].note, L.left, kNoteY, 16, {.white = Rgb(255, 255, 80), .align = Align::Left, .outline = true});
    }
    DrawPrompts(c, L.right, kOptionsPromptY,
                {TabsPrompt(), MenuPrompt(T("Select"), "confirm", Cmd::Select), MenuPrompt(T("Back"), "back", Cmd::Back)});
}

void DrawMods(const draw::Canvas& c, const Layout& L) {
    c.Mario(T("Mods"), 0, 132, 40);
    const int n = int(g_mods.list.size());
    if (n == 0) {
        // How to add one (adding needs a folder picker, so it lives in the launcher's setup window).
        Separator(c, L, 70);
        c.Label(T("No mods installed"), 0, 40, 24, Align::Center, false);
        c.Mario("1", -200, 4, 30, kNumberTop, kNumberBottom);
        c.Text(T("Quit, then hold Shift while the game starts."), -180, 4, 17, {.align = Align::Left, .outline = true});
        c.Mario("2", -200, -26, 30, kNumberTop, kNumberBottom);
        c.Text(T("In setup, choose Mods... and then Add mod..."), -180, -26, 17, {.align = Align::Left, .outline = true});
        Separator(c, L, -98);
        DrawPrompts(c, L.right, kOptionsPromptY, {MenuPrompt(T("Back"), "back", Cmd::Back)});
        return;
    }
    g_mods.tab = std::clamp(g_mods.tab, 0, n - 1);
    const mods::Mod& hovered = g_mods.list[size_t(g_mods.tab)];
    const draw::TextStyle header{.white = Rgb(200, 215, 230), .outline = true};

    // Left: the mods; right: the hovered mod's settings on the same row grid as the Options tabs. On
    // 21:9 the list widens with the window, so long mod names fit.
    const float listW = 164 + (L.hw - 294) * 0.9f, listX = L.left + listW / 2, divider = L.left + listW + 14, rowLabelX = divider + 12;
    if (n > kRowsShown) {
        c.Text(Fmt(T("%d-%d of %d"), g_mods.listScroll + 1, std::min(n, g_mods.listScroll + kRowsShown), n), listX, 82, 15, header);
    }
    c.Label(Shorten(hovered.name, size_t(30 + (L.hw - 294) / 8)), rowLabelX, 86, 20, Align::Left, false, draw::kWhite);
    Separator(c, L, 70);
    c.Rect(divider, -10, 1.5f, 150, Rgb(255, 255, 255, 70), Rgb(255, 255, 255, 70));

    if (g_mods.tab < g_mods.listScroll) g_mods.listScroll = g_mods.tab;
    if (g_mods.tab >= g_mods.listScroll + kRowsShown) g_mods.listScroll = g_mods.tab - kRowsShown + 1;
    g_mods.listScroll = std::clamp(g_mods.listScroll, 0, std::max(0, n - kRowsShown));
    const size_t nameChars = size_t(18 + (L.hw - 294) / 7);
    for (int k = 0; k < kRowsShown && g_mods.listScroll + k < n; ++k) {
        const int i = g_mods.listScroll + k;
        const mods::Mod& mod = g_mods.list[size_t(i)];
        const float y = RowY(k);
        const bool hover = i == g_mods.tab, cursor = hover && !g_mods.onRight;
        if (cursor && g.pressPending) GridPress(c, listX, y, listW);
        GridButton(c, Shorten(mod.name, nameChars), listX, y, listW, hover, !mod.enabled, 16);
        if (cursor) c.Cursor(listX, y, listW + 4, 27, 0.55f);
        AddHit(listX, y, listW + 8, 30, HitKind::Mod, i);
    }

    // Right: the hovered mod's settings; the cursor is here after Select, Right or pointing at one.
    const std::vector<Row> rows = BuildModRows();
    const int rn = int(rows.size());
    KeepVisible(g_mods.row, g_mods.scroll, rn);
    for (int k = 0; k < kRowsShown && g_mods.scroll + k < rn; ++k) {
        const int i = g_mods.scroll + k;
        DrawRow(c, L, rows[size_t(i)], i, RowY(k), g_mods.onRight && i == g_mods.row, rowLabelX, 18);
    }
    DrawScrollBar(c, L, rn, g_mods.scroll);

    Separator(c, L, -98);
    std::string note;
    if (g_mods.onRight && rn > 0) note = rows[size_t(g_mods.row)].note;
    else if (!hovered.forThisGame) note = T("Not for this disc");
    else note = T("Select a mod to change its settings");
    if (!note.empty()) {
        c.Text(note, L.left, kNoteY, 16, {.white = Rgb(255, 255, 80), .align = Align::Left, .outline = true});
    }
    DrawPrompts(c, L.right, kOptionsPromptY, {MenuPrompt(T("Select"), "confirm", Cmd::Select), MenuPrompt(T("Back"), "back", Cmd::Back)});
}

// One control of a slot: its glyph, or its name when there's no glyph (F keys: "F10").
void DrawControl(const draw::Canvas& c, const std::string& name, bool key, float x, float y, float size) {
    if (const ImTextureID tex = nsmbw_button_glyphs::ControlTexture(name.c_str(), key); tex != ImTextureID{}) {
        c.Image(tex, x, y, size);
        return;
    }
    std::string text = name;
    if (key && text.size() >= 2 && text[0] == 'f' && text[1] >= '1' && text[1] <= '9') text[0] = 'F';
    // Mouse buttons (nsmbw_controls.cpp kMouseNames) have no glyph: the usual short names.
    static const std::pair<const char*, const char*> kMouseLabels[] = {
        {"mouse_left", "LMB"}, {"mouse_right", "RMB"}, {"mouse_middle", "MMB"}, {"mouse_x1", "M4"}, {"mouse_x2", "M5"}};
    for (const auto& [id, label] : kMouseLabels) {
        if (key && text == id) text = label;
    }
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
        const float x = -span / 2 + step * (float(i) + 0.5f);
        c.Button(T(kBindTabs[i]), x, 94, step - 12, 30, int(i) == g_bind.tab, 19);
        AddHit(x, 94, step - 12, 30, HitKind::BindTab, int(i));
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
            AddHit(kSlotX[s], y, 46, 24, HitKind::BindSlot, i, s);
            if (focusedRow && s == g_bind.slot) c.Cursor(kSlotX[s], y, 26, 22, 0.42f);
        }
    }

    c.Rect(0, -98, 540, 1.5f, Rgb(255, 255, 255, 70), Rgb(255, 255, 255, 70));
    DrawPrompts(c, 262, kPromptY,
                {MenuPrompt(T("Change"), "confirm", Cmd::Select), {T("Clear"), "west", "delete", Cmd::Clear},
                 {T("Reset"), "north", "r", Cmd::Reset}, MenuPrompt(T("Back"), "back", Cmd::Back)});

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
    // The guest sound archive and its player objects can still be initializing
    // while the startup settings window is open. Keep its audio on the boot path.
    Open("first launch", false, MenuAudio::Startup);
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
        if (const char* row = std::getenv("NSMBW_OPTIONS_MENU_TEST_ROW")) {
            g.focus[size_t(g.tab)] = std::atoi(row);
            if (g.tab == kInputTab) g.inputOnRight = true;
        }
        // NSMBW_OPTIONS_MENU_TEST_PLAYER=<0..3>: the Input tab's chosen player.
        if (const char* pl = std::getenv("NSMBW_OPTIONS_MENU_TEST_PLAYER")) g.inputPlayer = std::clamp(std::atoi(pl), 0, 3);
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
        // NSMBW_OPTIONS_MENU_TEST_CLICK=<t>:<x>:<y>[,...]: a left click at layout point (x, y) at
        // those times, through the same hit test as the mouse (the pointer is not moved).
        static std::vector<std::array<float, 3>> clicks = [] {
            std::vector<std::array<float, 3>> v;
            if (const char* e = std::getenv("NSMBW_OPTIONS_MENU_TEST_CLICK")) {
                std::string s = e;
                for (size_t pos = 0; pos < s.size();) {
                    const size_t comma = std::min(s.find(',', pos), s.size());
                    std::array<float, 3> c{};
                    if (std::sscanf(s.substr(pos, comma - pos).c_str(), "%f:%f:%f", &c[0], &c[1], &c[2]) == 3) v.push_back(c);
                    pos = comma + 1;
                }
            }
            return v;
        }();
        static size_t nextClick = 0;
        if (nextClick < clicks.size() && t >= clicks[nextClick][0]) {
            g_testClick = true;
            g_testClickAt = ImVec2(clicks[nextClick][1], clicks[nextClick][2]);
            g_mouse.click = true;
            LogMenu("test click", "NSMBW_OPTIONS_MENU_TEST_CLICK");
            ++nextClick;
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
        nsmbw_course_records::DrawMap();
        nsmbw_menu_mouse::Draw();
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
    // Laid out in the game picture: a 21:9 picture letterboxed in a 16:9 window fits the menu to it.
    const auto& aspect = RuntimeConfigFile::RunningAspect();
    const float pictureAspect = aspect.fourThree || aspect.den == 0 ? 0.0f : float(aspect.num) / float(aspect.den);
    const draw::Canvas c(/*shrinkOthers=*/true, zoom, pictureAspect); // rows and tabs are too close for grown buttons
    if (g_screen == Screen::Options || g.closing) c.FillDisplay(Rgb(0, 0, 0, uint8_t(128 * std::clamp(fade, 0.0f, 1.0f))));
    else c.FillDisplay(Rgb(0, 0, 0, 128));
    const Layout L = MakeLayout(c);
    HandleMouse(c); // against the controls the previous frame drew
    g_hits.clear();
    c.PauseWindow(0, -2, g_screen == Screen::Bindings ? 588 : 2 * L.hw, 334);
    if (g_screen == Screen::Bindings) DrawBindings(c);
    else if (g_screen == Screen::Mods) DrawMods(c, L);
    else DrawOptions(c, L);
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
    settings_overlay::SetProductMenu({&IsOpen, &SetOpen, &HandleEvents, &Draw, []() noexcept {
        return nsmbw_controls::CurrentContext() == nsmbw_controls::Context::Gameplay;
    }});
}

} // namespace nsmbw_options_menu

extern "C" int32_t NsmbwOptionsMenuTakeSound() { return nsmbw_options_menu::TakeSound(); }
extern "C" int64_t NsmbwOptionsMenuTakeSoundPauseWord() { return nsmbw_options_menu::g_soundPauseWord.exchange(-1); }
extern "C" void NsmbwOptionsMenuRequestOpen() { nsmbw_options_menu::g_openFromPause = true; }
extern "C" bool NsmbwOptionsMenuTakeReturnToPause() { return nsmbw_options_menu::g_returnToPause.exchange(false); }
// Open, closing, or its close key still held (the game stays stopped until all three are over).
extern "C" bool NsmbwOptionsMenuIsOpen() { return nsmbw_options_menu::IsOpen(); }
