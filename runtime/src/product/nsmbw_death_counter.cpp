// Death counter (F10 > Gameplay > "Death counter", developer request 2026-11-30; docs/futureplans.md
// item 20). Shows "Deaths N" in the bottom-left corner of a course: N counts the lives lost (all
// players together) on this course since a different course was last entered. The course is
// dInfo_c::m_startGameInfo's mWorld1 / mLevel1 (+12 / +13, d_info.hpp). It is not reset on the world
// map: in single player every death returns to the map (scene log of the first test, 2026-11-30:
// death, createRoot(profile=0x3), course again), so a map reset never let the count pass 1.
//
// Where deaths come from: the decRest override (projects/nsmbw/native/nsmbw_infinite_lives.cpp)
// calls NsmbwDeathCounterRecord once per life the game takes, on the game thread. That function is
// reached only from dAcPy_c::initPlayerDownCommon, which skips the Item Toad, so the Toad House
// helper's falls are not counted, as the game does not take a life for them.
//
// Only deaths in normal play count: dInfo_c::m_startGameInfo.mGameMode (0x80315E98) must be 0,
// GAME_MODE_NORMAL (d_info.hpp). The title's idle demo (3), the Super Guide (1) and hint movies (4)
// are replays and would count deaths the player never made.
//
// NSMBW_LOG_DEATHS=1 logs each death with the lives the player had before it (mRest[mPlayerType]),
// which is how "Infinite lives" is checked: with it on, the number stays the same from death to death.
#include "nsmbw_va.h"  // NSMBW_VA: guest addresses are PAL rev 1, mapped per version
#include "nsmbw_death_counter.h"
#include "nsmbw_level_timer.h"

#include "nsmbw_menu_art.h"
#include "nsmbw_menu_draw.h"
#include "nsmbw_menu_text.h"
#include "settings_overlay.h"

#include "memory.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

extern "C" uint32_t g_nsmbwCurrentSceneProfile;

namespace nsmbw_death_counter {
namespace {
namespace draw = nsmbw_menu_draw;

constexpr uint32_t kGameModeAddr = NSMBW_VA(0x80315E90u) + 8u;
constexpr uint32_t kCourseAddr = NSMBW_VA(0x80315E90u) + 12u; // mWorld1, mLevel1 (u8 each), then mWorld2, mLevel2
constexpr uint32_t kPlayerTypeAddr = NSMBW_VA(0x80355160u); // daPyMng_c::mPlayerType[4]
constexpr uint32_t kRestAddr = NSMBW_VA(0x80355190u);       // daPyMng_c::mRest[4], by player type
constexpr uint32_t kProfileStage = 5, kGameModeNormal = 0;

std::atomic<uint32_t> g_courseDeaths{0};
std::atomic<uint32_t> g_course{0xFFFFFFFFu}; // world << 8 | level (0-based) the count belongs to
std::atomic<uint32_t> g_totalDeaths{0};      // since the game started; logged only

bool InNormalPlay() {
    uint32_t mode = 0;
    return Memory::TryRead32(kGameModeAddr, mode) && mode == kGameModeNormal;
}

uint32_t CurrentCourse() {
    uint32_t w = 0; // big-endian word: mWorld1, mLevel1, mWorld2, mLevel2
    return Memory::TryRead32(kCourseAddr, w) ? (w >> 16) : 0xFFFFFFFEu;
}
} // namespace

void Draw() noexcept {
    if (!settings_overlay::settings::DeathCounter()) return;
    if (g_nsmbwCurrentSceneProfile != kProfileStage || !InNormalPlay()) return;
    if (!nsmbw_menu_art::Load()) return;
    const draw::Canvas c;
    // Bottom-left: the course HUD uses the top edge, and the cutscene-skip and quit prompts the
    // bottom-right (nsmbw_movie_skip.cpp, kY = -150). One line up when the level timer takes the bottom one.
    constexpr float kSize = 17, kLeft = -280;
    const float kY = nsmbw_level_timer::Shown() ? -116 : -150;
    const uint32_t deaths = CurrentCourse() == g_course ? g_courseDeaths.load() : 0; // a new course shows 0
    const std::string text = std::string(nsmbw_menu_text::T("Deaths")) + " " + std::to_string(deaths);
    const float w = c.Measure(text, kSize);
    c.Rect(kLeft + w / 2, kY, w + 20, 30, draw::Rgb(0, 0, 0, 110), draw::Rgb(0, 0, 0, 110));
    c.Text(text, kLeft, kY, kSize, {.align = draw::Align::Left, .outline = true});
}

} // namespace nsmbw_death_counter

using namespace nsmbw_death_counter;

extern "C" void NsmbwDeathCounterRecord(uint32_t playerNo) {
    if (!InNormalPlay()) return;
    if (const uint32_t course = CurrentCourse(); course != g_course) {
        g_course = course;
        g_courseDeaths = 0;
    }
    ++g_courseDeaths;
    ++g_totalDeaths;
    static const bool log = std::getenv("NSMBW_LOG_DEATHS") != nullptr;
    if (!log) return;
    uint32_t type = 0, rest = 0;
    const bool ok = playerNo < 4 && Memory::TryRead32(kPlayerTypeAddr + playerNo * 4, type) && type < 4 &&
                    Memory::TryRead32(kRestAddr + type * 4, rest);
    const uint32_t course = g_course;
    std::fprintf(stderr,
                 "[nsmbw][deaths] player %u died in course %u-%u: course deaths %u, total %u, lives before %d, infinite lives %s\n",
                 playerNo, (course >> 8) + 1, (course & 0xFF) + 1, g_courseDeaths.load(), g_totalDeaths.load(),
                 ok ? int(rest) : -1, settings_overlay::settings::InfiniteLives() ? "on" : "off");
}
