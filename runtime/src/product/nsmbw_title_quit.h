#pragma once

#include <cstdint>

// Quitting from the title screen with + (nsmbw_title_quit.cpp): the first press shows
// "Press (+) to quit" in the bottom-right corner, a second press while it shows exits.
namespace nsmbw_title_quit {
// Draws the prompt while it is showing. Call from the ImGui frame.
void Draw() noexcept;
}

// Called by the KPAD override (nsmbw_kpad_overrides.cpp) on the game thread, once per player per
// VI frame, with that player's WPAD hold bits: counts + presses on the title screen (and exits on
// the second) and returns the bits with + removed there, so the game never sees them.
extern "C" uint32_t NsmbwTitleQuitFilterInput(uint32_t chan, uint32_t hold);
