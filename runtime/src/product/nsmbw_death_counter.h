#pragma once

#include <cstdint>

// Death counter (F10 > Gameplay > "Death counter"; nsmbw_death_counter.cpp). Deaths are counted by
// the decRest override (projects/nsmbw/native/nsmbw_infinite_lives.cpp), whatever the setting, so
// turning the counter on mid-course shows the deaths already made there.
namespace nsmbw_death_counter {
// Draws "Deaths N" in a course while the option is on. Call from the ImGui frame.
void Draw() noexcept;
}

namespace nsmbw_menu_draw { class Canvas; }
namespace nsmbw_death_counter {
// The death counter's outlined skull, `h` canvas units square, centred at (x, y). Also used by the
// world map rows (nsmbw_course_records.cpp).
void DrawSkull(const nsmbw_menu_draw::Canvas& c, float x, float y, float h);
}

// Called on the game thread once per life lost (player number 0..3).
extern "C" void NsmbwDeathCounterRecord(uint32_t playerNo);
