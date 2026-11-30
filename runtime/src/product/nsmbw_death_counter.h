#pragma once

#include <cstdint>

// Death counter (F10 > Gameplay > "Death counter"; nsmbw_death_counter.cpp). Deaths are counted by
// the decRest override (projects/nsmbw/native/nsmbw_infinite_lives.cpp), whatever the setting, so
// turning the counter on mid-course shows the deaths already made there.
namespace nsmbw_death_counter {
// Draws "Deaths N" in a course while the option is on. Call from the ImGui frame.
void Draw() noexcept;
}

// Called on the game thread once per life lost (player number 0..3).
extern "C" void NsmbwDeathCounterRecord(uint32_t playerNo);
