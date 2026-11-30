// Level timer display (F10 > Gameplay > "Level timer", developer request 2026-11-30). The frame
// count comes from the game thread (projects/nsmbw/native/nsmbw_practice.cpp, which explains when
// it starts, pauses and stops). Shown bottom-left as m:ss.cc at 60 game frames per second; it turns
// green once a player has grabbed the goal pole and stays there until the course is left.
//
// Not an official time: speedrun.com's NSMBW individual-level runs are timed by the difference of
// the game's own course timer, and full-game runs in real time (docs/MASTER_PLAN.md, 2026-11-30).
#include "nsmbw_level_timer.h"

#include "nsmbw_menu_art.h"
#include "nsmbw_menu_draw.h"
#include "settings_overlay.h"

#include <cstdint>
#include <cstdio>

extern "C" uint32_t NsmbwLevelTimerFrames();
extern "C" bool NsmbwLevelTimerActive();
extern "C" bool NsmbwLevelTimerFinished();

namespace nsmbw_level_timer {
namespace draw = nsmbw_menu_draw;

bool Shown() noexcept {
    return settings_overlay::settings::LevelTimer() && NsmbwLevelTimerActive() && NsmbwInNormalCourse();
}

void Draw() noexcept {
    if (!Shown() || !nsmbw_menu_art::Load()) return;
    const uint32_t frames = NsmbwLevelTimerFrames();
    const uint32_t cs = frames * 100u / 60u; // hundredths of a second, rounded down
    char text[32];
    std::snprintf(text, sizeof(text), "%u:%02u.%02u", cs / 6000u, cs / 100u % 60u, cs % 100u);
    const draw::Canvas c;
    // Same corner and look as the death counter (nsmbw_death_counter.cpp); the timer takes the
    // bottom line. Digits are drawn one width each, so the box doesn't change size as they change.
    constexpr float kSize = 17, kY = -150, kLeft = -280;
    const float digit = c.Measure("0", kSize);
    float w = 0;
    for (const char* p = text; *p; ++p) w += (*p >= '0' && *p <= '9') ? digit : c.Measure(std::string_view(p, 1), kSize);
    c.Rect(kLeft + w / 2, kY, w + 20, 30, draw::Rgb(0, 0, 0, 110), draw::Rgb(0, 0, 0, 110));
    const draw::Color fill = NsmbwLevelTimerFinished() ? draw::Rgb(120, 255, 120) : draw::kWhite;
    float x = kLeft;
    for (const char* p = text; *p; ++p) {
        const std::string_view ch(p, 1);
        const bool isDigit = *p >= '0' && *p <= '9';
        const float cw = isDigit ? digit : c.Measure(ch, kSize);
        // Centre each digit in its fixed cell.
        c.Text(ch, x + cw / 2, kY, kSize, {.white = fill, .align = draw::Align::Center, .outline = true});
        x += cw;
    }
}

} // namespace nsmbw_level_timer
