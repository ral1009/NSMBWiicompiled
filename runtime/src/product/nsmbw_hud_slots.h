#pragma once

#include "nsmbw_menu_draw.h"

#include <cstdint>

// Where the level timer and the death counter sit on the course HUD. Shared by nsmbw_level_timer.cpp,
// nsmbw_death_counter.cpp and nsmbw_layout_patch.cpp (which serves the HUD layout).
//
// Rule (developer, 2026-12-17, after the first version broke at 21:9 and when switches changed
// mid-course): each stat stacks in a top corner of the picture, under whatever the game's HUD
// shows there - the level timer top-right, the death counter top-left. Positions are measured from
// the picture's edges, not from the centre, because the game's HUD panes (N_proportionL_00 /
// N_proportionR_00) follow the edges at every aspect ratio.
//
// Which rows the game's HUD uses comes from the mask nsmbw_hud_live.cpp applied to the HUD on screen
// this frame (ServedMask), so the overlay and the game's HUD always agree. (Before 2026-12-18 the HUD
// changed only at the next course load and the overlay followed the switches at once, which drew the
// timer over the score after a mid-course change.)
namespace nsmbw_hud_slots {

// The HUD's parts as nsmbw_hud_live.cpp applies them.
enum : uint32_t {
    kNoLives = 1,        // lives row hidden
    kNoClock = 2,        // clock hidden
    kNoCoins = 4,
    kNoStars = 8,
    kNoScore = 16,
    kTimerInClock = 32,  // the score moved left to leave the clock's place to the level timer
    kLivesRowUsed = 64,  // lives hidden but the row kept for the death counter (left items not moved up)
};

// Canvas units (nsmbw_menu_draw: 342 units tall, y up, origin at the picture's centre). Rows measured
// from 16:9 screenshots of 1-1 (2026-12-02): the HUD's top row at 9.2% of the height from the top,
// coins at 16.5%, Star Coins at 23.7%; one more row below at the same spacing.
constexpr float kRowY[4] = {139.5f, 114.6f, 89.9f, 65.2f};
// Horizontal positions as distances from the picture's edges (608 - 2 x 273.6 at 16:9): the clock's
// number ends 30.4 units from the right edge; the lives icons sit 38 / 111 / 186 / 263 units from the
// left edge (N_areaZanki_00's four slots at layout x -266 / -193 / -118 / -41).
constexpr float kRightInset = 30.4f;
constexpr float kLivesIconInset[4] = {38.0f, 111.0f, 186.0f, 263.0f};
constexpr float kLeftIconInset = 38.0f; // the left column's icons (coin, lives)
// Text colours as the HUD's: transparent black (the TextStyle default) so the Mario font's own dark
// outline shows; an opaque black drew a box behind every digit (2026-12-02). Sizes match the score.
constexpr float kNumberSize = 21.0f;
constexpr float kIconSize = 15.0f;
// The coin icon (N_coin_00), measured 2026-12-19 from a 21:9 screenshot of 1-1 (picture 857 px tall,
// 2.506 px per unit): 17.6 x 20.7 units, centred 43.9 units from the left edge, 6 right of the
// lives icon's 38. The death counter's skull uses that height and centre.
constexpr float kSkullSize = 20.0f;
constexpr float kCoinIconDx = 6.0f;

// The game's 4:3 mode (F10 > Graphics > Aspect ratio "4:3 (letterboxed)") draws its HUD larger, about
// the picture's top corners: measured 2026-12-17 in the same 640x480 window (ar169 / ar43 shots), the
// score, coin and Star Coin rows sit 1.133 / 1.133 / 1.131 times as far above the centre, the Star
// Coins are 80 px wide instead of 69, while the coin icon's left edge (x 37 / 38) and the end of the
// clock's digits (614 / 616) stay put. Where 1.133 comes from in the game's 4:3 layout code is not
// known; it is a measurement. Scale() is that factor in 4:3 mode and 1 otherwise; rows, sizes and the
// left insets are multiplied by it, the right inset is not.
constexpr float kScale43 = 1.133f;
float Scale() noexcept;
// The coin icon's centre x on the HUD canvas (origin at the centre), from the game's own HUD layout
// (nsmbw_hud_live.cpp, 2026-12-20). The death counter's skull is centred on it.
float CoinIconX(const nsmbw_menu_draw::Canvas& c) noexcept;

// The canvas for the course HUD: the running picture's shape (21:9 wider than the window's 16:9
// area, letterboxed), as the options menu lays out, so HalfWidthUnits() is the picture's half width.
nsmbw_menu_draw::Canvas HudCanvas() noexcept;
// The mask applied to the HUD on screen; 0 (the game's own HUD) when there is no course HUD.
uint32_t ServedMask() noexcept;

// How much of the picture the game's scene fader leaves visible, 0..1 (2026-12-20). Our HUD additions
// are drawn over the game by ImGui, so the fader (mFader_c::mFader, drawn by the game under our
// overlay) never covers them: they stayed on screen through a wipe while the game's own HUD went with
// it (developer report). 1 when the fader is HIDDEN, 0 when OPAQUE, ramping near the end of a fade-in
// or fade-out (see nsmbw_level_timer.cpp).
float FaderVisibility() noexcept;
// The fader is closing (FADE_OUT): the picture is still partly in view.
bool FaderFadingOut() noexcept;

// Multiplies the alpha of everything drawn to ImGui's foreground list while it is alive.
class AlphaScope {
public:
    explicit AlphaScope(float alpha) noexcept;
    ~AlphaScope();
    AlphaScope(const AlphaScope&) = delete;
    AlphaScope& operator=(const AlphaScope&) = delete;

private:
    float m_alpha;
    int m_start;
};

// Rows in each top corner, counted from the top, that the game's HUD uses with that mask.
int LeftRowsUsed(uint32_t mask) noexcept;
int RightRowsUsed(uint32_t mask) noexcept;
} // namespace nsmbw_hud_slots
