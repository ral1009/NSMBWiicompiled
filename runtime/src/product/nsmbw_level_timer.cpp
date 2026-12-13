// Level timer display (F10 > Gameplay > "Level timer"; restyled 2026-12-02 to the HUD plan in
// docs/MASTER_PLAN.md). The frame count comes from the game thread (projects/nsmbw/native/
// nsmbw_practice.cpp, which explains when it starts, pauses and stops).
//
// Drawn like the HUD's own numbers: the Mario font (mj2d01_marioFont_64_IA4, the font of the clock's
// T_time_00), white, right-aligned, with the HUD's clock icon (im_timer_00) in front. With Unlimited
// time the HUD layout has no clock (nsmbw_layout_patch.cpp) and the timer takes its place, on the
// score's row; otherwise it goes on the row under the clock. m:ss.cc at 60 game frames per second,
// each digit in a fixed-width cell so the time doesn't jitter; gold once a player has grabbed the
// goal pole, until the course is left.
//
// Not an official time: speedrun.com's NSMBW individual-level runs are timed by the difference of
// the game's own course timer, and full-game runs in real time (docs/MASTER_PLAN.md, 2026-11-30).
#include "nsmbw_level_timer.h"

#include "nsmbw_hud_slots.h"
#include "nsmbw_menu_art.h"
#include "nsmbw_menu_draw.h"
#include "settings_overlay.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string_view>

extern "C" uint32_t NsmbwLevelTimerFrames();
extern "C" bool NsmbwLevelTimerActive();
extern "C" bool NsmbwLevelTimerFinished();

namespace nsmbw_hud_slots {
namespace s = settings_overlay::settings;

bool DeathsInLivesRow() noexcept { return s::InfiniteLives() && s::DeathCounter(); }

RightRows Rows() noexcept {
    RightRows r;
    const bool clockGone = s::UnlimitedTime();
    const bool topTaken = s::HudScore() || !clockGone; // the game draws something on row 0
    int next = topTaken ? 1 : 0;
    if (nsmbw_level_timer::Shown()) {
        r.timer = clockGone ? 0 : 1; // the clock's place, or under it
        next = r.timer + 1;
    }
    if (s::DeathCounter() && !DeathsInLivesRow()) r.deaths = next;
    return r;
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
    const int row = slots::Rows().timer;
    if (row < 0) return;
    const uint32_t frames = NsmbwLevelTimerFrames();
    const uint32_t cs = frames * 100u / 60u; // hundredths of a second, rounded down
    char text[32];
    std::snprintf(text, sizeof(text), "%u:%02u.%02u", cs / 6000u, cs / 100u % 60u, cs % 100u);

    const draw::Canvas c;
    const art::Font& font = art::MarioFont();
    const float size = slots::kNumberSize, y = slots::kRowY[row];
    const draw::Color fill = NsmbwLevelTimerFinished() ? draw::Rgb(255, 201, 40) : draw::kWhite;
    const draw::TextStyle style{.font = &font, .white = fill, .align = draw::Align::Center};
    // Fixed cells: every digit as wide as the widest digit, punctuation at its own width.
    float digit = 0;
    for (char d = '0'; d <= '9'; ++d) digit = std::max(digit, c.Measure(std::string_view(&d, 1), size, &font));
    float w = 0;
    for (const char* p = text; *p; ++p) w += (*p >= '0' && *p <= '9') ? digit : c.Measure(std::string_view(p, 1), size, &font);
    float x = slots::kRightEdge - w;
    if (const art::Image& clock = art::Get(art::Art::HudClock); clock.width != 0) {
        c.Image(art::Tinted(clock, 0x00000000u, 0xFFFFFFFFu), x - slots::kIconSize / 2 - 3, y, slots::kIconSize);
    }
    for (const char* p = text; *p; ++p) {
        const std::string_view ch(p, 1);
        const float cw = (*p >= '0' && *p <= '9') ? digit : c.Measure(ch, size, &font);
        c.Text(ch, x + cw / 2, y, size, style);
        x += cw;
    }
}

} // namespace nsmbw_level_timer
