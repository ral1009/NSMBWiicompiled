#pragma once

#include <aurora/event.h>
#include <SDL3/SDL_events.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Action-based controls for NSMBW: physical buttons are bound to actions ("Jump", "Confirm",
// "Look around") per context (gameplay / world map / menus), and each action produces the Wii
// Remote button the game expects in that context. See nsmbw_controls.cpp.
namespace nsmbw_controls {

// Options is the options menu's own actions (open / close it, switch tabs); it is never the
// current context.
enum class Context { Gameplay, Map, Menu, Options };

Context CurrentContext() noexcept;
const char* ContextName(Context context) noexcept;

// First physical control bound to whatever produces `wpadBit` in the current context, as a
// button-glyph name: gamepad controls by SDL position ("south", "left_shoulder", "dpad",
// "lstick", ...), keyboard keys by key name ("z", "enter", "arrows"). Empty when unbound.
std::string GamepadGlyphFor(uint32_t wpadBit);
std::string KeyGlyphFor(uint32_t wpadBit);
// The same for player 1's menu action `action` ("confirm", "back"), whatever the context: the
// options menu's prompts, so they show the keys the game's own menus show.
// `context` = Options for the options menu's own actions ("tab_prev", "tab_next").
std::string MenuPromptGlyph(const char* action, bool key, Context context = Context::Menu);
// The menu action ("confirm", "back", "a", ...) a gamepad button (SDL_GamepadButton, on the pad
// with that SDL_JoystickID; the bindings of the player that pad drives) or a key (SDL_Scancode,
// player 1's bindings) is bound to; empty when unbound. The options menu's Select / Back follow it.
std::string MenuActionForButton(uint32_t pad, int button);
std::string MenuActionForKey(int scancode);
// The options menu action ("open", "tab_prev", "tab_next") this SDL event completes, or empty.
// Call it once for every event, ups included: it follows which controls are held, and an action
// counts when the event presses the last control of one of its bindings. Keys use player 1's
// bindings, a pad those of the player it drives.
std::string OptionsActionFor(const SDL_Event& e);

// What drives player `chan` (0..3) right now, for the options menu: the gamepad's name,
// "Keyboard", "Keyboard + <pad>", or empty when nothing does.
std::string PlayerControllerName(uint32_t chan);

// Which controller drives each player, chosen in the options menu and saved in
// nsmbw_controls.ini. "auto" (the default) takes the next free gamepad, and player 1 on auto
// also gets the keyboard; "keyboard" (any player; each reads their own keys, so players can share
// it); "none"; or a specific gamepad, "pad:<SDL GUID>:<name>".
struct ControllerChoice {
    std::string id;    // the saved value
    std::string label; // "Automatic", "Keyboard", the pad's name, "None"
};
// Automatic, Keyboard, every connected gamepad (one entry per model), the chosen pad when it is
// disconnected, None.
std::vector<ControllerChoice> ControllerChoices(uint32_t chan);
int ControllerChoiceIndex(uint32_t chan); // into ControllerChoices(chan)
void SetControllerChoice(uint32_t chan, const std::string& id);

// Motion tilt (rolling a controller with an accelerometer tilts the remote; see GyroTiltLocked in
// nsmbw_controls.cpp): the roll in degrees that tilts fully, 0 = off. Per player (the options
// menu's Input tab since 2026-11-30); nsmbw_controls.ini keeps it as "gyro_tilt".
int GyroTiltRange(uint32_t player);
void SetGyroTiltRange(uint32_t player, int degrees); // 0 = off, else clamped to 10..90
// Whether the pad driving `player` has an accelerometer (false for keyboard / Xbox pads / none).
bool HasMotionSensor(uint32_t player);

// The options menu's bindings screen. Bindings are per player (0..3); only player 1 reads the
// keyboard, but every player has key slots in the file.
constexpr size_t kBindSlots = 2; // two controls per action; either one triggers it
struct BoundAction {
    std::string label;                      // "Jump", "Run / fireball"
    std::string pads[kBindSlots];           // glyph names: "south", "left_shoulder", "dpad", "lstick", or a
                                            // combination joined with '+' ("back+start"); "" unbound
    std::string keys[kBindSlots];           // key names: "z", "space", "up"; "" unbound
};
std::vector<BoundAction> Bindings(uint32_t player, Context context);
// Waits for the next button (key == false) or key press and puts it in that slot. While waiting,
// Esc cancels and Delete clears the slot, and no input reaches the game.
void StartCapture(uint32_t player, Context context, size_t action, bool key, size_t slot);
bool Capturing() noexcept;
void CancelCapture() noexcept;
void ClearBinding(uint32_t player, Context context, size_t action, bool key, size_t slot);
void ResetBindings(uint32_t player, Context context);

// Rebind capture (a pending "press a button" from the menu) consumes input events here.
void HandleEvents(const AuroraEvent* events) noexcept;
// "NSMBW controls" submenu in the F10 Controller settings menu.
void DrawMenu() noexcept;

} // namespace nsmbw_controls

// Called once per VI frame by the KPAD override (nsmbw_kpad_overrides.cpp): WPAD hold bits for
// this frame, plus bit 31 while a "shake" action is held. Per player (Wii Remote channel 0..3):
// each player reads the device(s) its controller choice resolves to (ControllerChoices).
extern "C" uint32_t NsmbwControlsReadWpad(uint32_t chan);
// How many players have a controller (1..4); channels below this report a connected remote.
extern "C" uint32_t NsmbwControlsPlayerCount();
// Also once per VI frame: remote tilt from the tilt_left / tilt_right actions, -1 (left) .. +1
// (right), proportional for sticks; 0 outside courses.
extern "C" float NsmbwControlsReadTilt(uint32_t chan);
