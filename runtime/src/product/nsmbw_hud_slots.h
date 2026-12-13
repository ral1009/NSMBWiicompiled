#pragma once

// Where the level timer and the death counter sit on the course HUD (plan with mockup, 2026-12-02:
// docs/MASTER_PLAN.md). Shared by nsmbw_level_timer.cpp and nsmbw_death_counter.cpp so the two never
// take the same row, and kept in step with the HUD layout variant nsmbw_layout_patch.cpp serves
// (the same settings decide both).
//
// Units are nsmbw_menu_draw canvas units: 608 across the 16:9 frame, origin at its centre, y up.
// Measured from 16:9 screenshots of 1-1 (2026-12-02): the HUD's top row (lives on the left, score
// and clock on the right) is at screen height 9.2% from the top, coins at 16.5%, Star Coins at 23.7%;
// the clock's number ends at 95% of the width; the lives icons sit at layout x -266 / -193 / -118 / -41
// (N_areaZanki_00's four slots). Not checked at 4:3 or 21:9, where the HUD's edges move.
namespace nsmbw_hud_slots {
constexpr float kRowY[3] = {139.5f, 114.6f, 89.9f};
constexpr float kRightEdge = 273.6f;
constexpr float kLivesIconX[4] = {-266.0f, -193.0f, -118.0f, -41.0f};
// Text colours as the HUD's: transparent black (draw::kClear, the TextStyle default) so the Mario
// font's own dark outline shows and the empty part of each glyph cell stays clear; an opaque black
// drew a box behind every digit (hudA2 / hudC shots, 2026-12-02). Sizes matched to the score's.
constexpr float kNumberSize = 21.0f; // Mario font size of the HUD's numbers
constexpr float kIconSize = 15.0f;

// The right column, top row first. Row 0 is the score / clock row; the level timer takes the
// clock's place there when the clock is removed (Unlimited time), else the row under it; the death
// counter (when it isn't in the lives row) takes the next row down.
struct RightRows {
    int timer = -1;  // -1: not drawn
    int deaths = -1;
};
RightRows Rows() noexcept;            // nsmbw_level_timer.cpp
bool DeathsInLivesRow() noexcept;     // Infinite lives + Death counter: per player, in the lives row
} // namespace nsmbw_hud_slots
