#pragma once

// Mouse in the game's own menus (docs/futureplans.md 7f; nsmbw_menu_mouse.cpp): where the game's
// selection cursor is (step (a)), the menu's other buttons (step (b)), and an input driver that
// steps the cursor to the button under the mouse and presses it (step (c); on by default,
// NSMBW_MENU_MOUSE=0 turns it off).
#include <imgui.h>

union SDL_Event;

#include <cstdint>
#include <string>
#include <vector>

namespace nsmbw_menu_mouse {
// A rectangle in layout units (origin at the centre, y up, 608 x 456 over the game picture).
struct Rect {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    std::string name;
};
struct Button {
    uint32_t pane = 0; // guest nw4r::lyt::Pane
    Rect rect;
    bool selected = false;
};
// The button the cursor slot (0..4) is on, from the slot's copy, if that slot is active.
bool SlotRect(int slot, Rect& out) noexcept;
// The pane the slot was last put on, if it still exists (its name still matches the slot's copy).
uint32_t SlotPane(int slot) noexcept;
// A pane by name in the tree under `root` (0 if none).
uint32_t FindPane(uint32_t root, const char* name) noexcept;
// The shown buttons of the menu whose pane the slot was last put on, with live rectangles.
std::vector<Button> MenuButtons(int slot) noexcept;
// Layout units to window pixels.
ImVec2 LayoutToScreen(float x, float y) noexcept;
// Mouse events while our options menu is closed (nsmbw_options_menu.cpp HandleEvents).
void OnSdlEvent(const SDL_Event& e) noexcept;
// Call from the ImGui frame: feeds the input driver (on unless NSMBW_MENU_MOUSE=0; a scripted fake
// mouse is NSMBW_DEBUG_MENU_MOUSE) and draws the debug overlay (NSMBW_DEBUG_MENU_CURSOR=1).
void Draw() noexcept;
}
