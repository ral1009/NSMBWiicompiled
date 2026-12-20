// Level timer display (F10 > Gameplay > "Level timer"; HUD style 2026-12-02, corner stacking
// 2026-12-17). The frame count comes from the game thread (projects/nsmbw/native/nsmbw_practice.cpp,
// which explains when it starts, pauses and stops).
//
// Drawn like the HUD's own numbers: the Mario font (mj2d01_marioFont_64_IA4, the font of the clock's
// T_time_00), white, with the HUD's clock icon (im_timer_00) in front. It stacks in the picture's
// top-right corner, right-aligned to the clock's right edge: in the clock's place when the HUD
// left that place to it (Unlimited time + Level timer), otherwise on the first
// row under what the game draws there (nsmbw_hud_slots.h: the mask applied to the HUD decides).
// m:ss.cc at 60 game frames per second, each digit in a fixed-width cell so the time doesn't
// jitter; gold once a player has grabbed the goal pole, until the course is left.
//
// Not an official time: speedrun.com's NSMBW individual-level runs are timed by the difference of
// the game's own course timer, and full-game runs in real time (docs/MASTER_PLAN.md, 2026-11-30).
#include "nsmbw_level_timer.h"

#include "nsmbw_hud_slots.h"
#include "nsmbw_menu_art.h"
#include "nsmbw_menu_draw.h"
#include "runtime_config.h"
#include "settings_overlay.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string_view>

extern "C" uint32_t NsmbwLevelTimerFrames();
extern "C" bool NsmbwLevelTimerActive();
extern "C" bool NsmbwLevelTimerFinished();
extern "C" uint32_t NsmbwHudAppliedMask(); // nsmbw_hud_live.cpp

namespace nsmbw_hud_slots {

nsmbw_menu_draw::Canvas HudCanvas() noexcept {
    // Same rule as the options menu (nsmbw_options_menu.cpp): the picture's own shape when wider than
    // 16:9; the game's 4:3 mode and 16:9 use the 16:9 area.
    const auto& aspect = RuntimeConfigFile::RunningAspect();
    const float pictureAspect = aspect.fourThree || aspect.den == 0 ? 0.0f : float(aspect.num) / float(aspect.den);
    return nsmbw_menu_draw::Canvas(false, 1.0f, pictureAspect);
}

uint32_t ServedMask() noexcept { return NsmbwHudAppliedMask(); }

float Scale() noexcept { return RuntimeConfigFile::RunningAspect().fourThree ? kScale43 : 1.0f; }

int LeftRowsUsed(uint32_t m) noexcept {
    int rows = 0;
    if (!(m & kNoLives) || (m & kLivesRowUsed)) ++rows; // the lives row, shown or kept for the deaths
    if (!(m & kNoCoins)) ++rows;
    if (!(m & kNoStars)) ++rows;
    return rows;
}

int RightRowsUsed(uint32_t m) noexcept {
    // Row 0 holds the score and / or the clock; with kTimerInClock the clock's place is ours, but the
    // score may still be there, so the row counts as the game's only if neither is shown.
    return (!(m & kNoScore) || !(m & kNoClock)) ? 1 : 0;
}
} // namespace nsmbw_hud_slots

namespace nsmbw_level_timer {
namespace draw = nsmbw_menu_draw;
namespace art = nsmbw_menu_art;
namespace slots = nsmbw_hud_slots;

bool Shown() noexcept {
    return settings_overlay::settings::LevelTimer() && NsmbwLevelTimerActive() && NsmbwInNormalCourse();
}

void Draw() noexcept {
    if (!Shown() || !art::Load()) return;
    const uint32_t mask = slots::ServedMask();
    // The clock's place when the layout was built for it; else the first free row in the corner.
    const int row = (mask & slots::kTimerInClock) ? 0 : slots::RightRowsUsed(mask);
    const uint32_t frames = NsmbwLevelTimerFrames();
    const uint32_t cs = frames * 100u / 60u; // hundredths of a second, rounded down
    char text[32];
    std::snprintf(text, sizeof(text), "%u:%02u.%02u", cs / 6000u, cs / 100u % 60u, cs % 100u);

    const draw::Canvas c = slots::HudCanvas();
    const art::Font& font = art::MarioFont();
    const float k = slots::Scale(); // 1, or larger in the game's 4:3 mode
    const float size = slots::kNumberSize * k, y = slots::kRowY[row] * k, icon = slots::kIconSize * k;
    const float right = c.HalfWidthUnits() - slots::kRightInset;
    const draw::Color fill = NsmbwLevelTimerFinished() ? draw::Rgb(255, 201, 40) : draw::kWhite;
    const draw::TextStyle style{.font = &font, .white = fill, .align = draw::Align::Center};
    // Fixed cells: every digit as wide as the widest digit, punctuation at its own width.
    float digit = 0;
    for (char d = '0'; d <= '9'; ++d) digit = std::max(digit, c.Measure(std::string_view(&d, 1), size, &font));
    float w = 0;
    for (const char* p = text; *p; ++p) w += (*p >= '0' && *p <= '9') ? digit : c.Measure(std::string_view(p, 1), size, &font);
    float x = right - w;
    if (const art::Image& clock = art::Get(art::Art::HudClock); clock.width != 0) {
        c.Image(art::Tinted(clock, 0x00000000u, 0xFFFFFFFFu), x - icon / 2 - 3 * k, y, icon);
    }
    for (const char* p = text; *p; ++p) {
        const std::string_view ch(p, 1);
        const float cw = (*p >= '0' && *p <= '9') ? digit : c.Measure(ch, size, &font);
        c.Text(ch, x + cw / 2, y, size, style);
        x += cw;
    }
}

} // namespace nsmbw_level_timer
