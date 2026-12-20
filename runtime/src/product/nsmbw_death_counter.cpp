// Death counter (F10 > Gameplay > "Death counter", developer request 2026-11-30; restyled 2026-12-02 to
// the HUD plan in docs/MASTER_PLAN.md). Counts the lives lost on this course since a different course
// was last entered, per player and in total. The course is dInfo_c::m_startGameInfo's mWorld1 /
// mLevel1 (+12 / +13, d_info.hpp). It is not reset on the world map: in single player every death
// returns to the map (2026-11-30: death, createRoot(profile=0x3), course again).
//
// Where it is drawn (nsmbw_hud_slots.h; corner stacking since 2026-12-17): in the picture's top-left
// corner, measured from its left edge.
//   - when the HUD kept the lives row for it (Infinite lives + Death counter): one entry per player who is in the game, at that row's slots, each a player badge with
//     a small miss mark and that player's count;
//   - otherwise one total, with the miss mark, on the first row under the game's left items.
// The badge and the miss mark are generated placeholders (coloured circles), not game art. Numbers
// are in the HUD's own Mario font.
//
// Where deaths come from: the decRest override (projects/nsmbw/native/nsmbw_infinite_lives.cpp)
// calls NsmbwDeathCounterRecord once per life the game takes, on the game thread. That function is
// reached only from dAcPy_c::initPlayerDownCommon, which skips the Item Toad.
//
// Only deaths in normal play count: dInfo_c::m_startGameInfo.mGameMode (0x80315E98) must be 0,
// GAME_MODE_NORMAL (d_info.hpp). The title's idle demo (3), the Super Guide (1) and hint movies (4)
// are replays and would count deaths the player never made.
//
// NSMBW_LOG_DEATHS=1 logs each death with the lives the player had before it (mRest[mPlayerType]),
// which is how "Infinite lives" is checked: with it on, the number stays the same from death to death.
#include "nsmbw_va.h"  // NSMBW_VA: guest addresses are PAL rev 1, mapped per version
#include "nsmbw_death_counter.h"

#include "nsmbw_hud_slots.h"
#include "nsmbw_menu_art.h"
#include "nsmbw_menu_draw.h"
#include "settings_overlay.h"

#include "memory.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

extern "C" uint32_t g_nsmbwCurrentSceneProfile;

namespace nsmbw_death_counter {
namespace {
namespace draw = nsmbw_menu_draw;
namespace art = nsmbw_menu_art;
namespace slots = nsmbw_hud_slots;

constexpr uint32_t kGameModeAddr = NSMBW_VA(0x80315E90u) + 8u;
constexpr uint32_t kCourseAddr = NSMBW_VA(0x80315E90u) + 12u; // mWorld1, mLevel1 (u8 each), then mWorld2, mLevel2
constexpr uint32_t kPlayerEntryAddr = NSMBW_VA(0x80355150u); // daPyMng_c::mPlayerEntry[4]: player i is in the game
constexpr uint32_t kPlayerTypeAddr = NSMBW_VA(0x80355160u); // daPyMng_c::mPlayerType[4]
constexpr uint32_t kRestAddr = NSMBW_VA(0x80355190u);       // daPyMng_c::mRest[4], by player type
constexpr uint32_t kProfileStage = 5, kGameModeNormal = 0;

std::array<std::atomic<uint32_t>, 4> g_playerDeaths{};
std::atomic<uint32_t> g_courseDeaths{0};
std::atomic<uint32_t> g_course{0xFFFFFFFFu}; // world << 8 | level (0-based) the counts belong to
std::atomic<uint32_t> g_totalDeaths{0};      // since the game started; logged only

bool InNormalPlay() {
    uint32_t mode = 0;
    return Memory::TryRead32(kGameModeAddr, mode) && mode == kGameModeNormal;
}

uint32_t CurrentCourse() {
    uint32_t w = 0; // big-endian word: mWorld1, mLevel1, mWorld2, mLevel2
    return Memory::TryRead32(kCourseAddr, w) ? (w >> 16) : 0xFFFFFFFEu;
}

// Placeholder colours per player number (not the characters' own colours).
constexpr ImU32 kPlayerColour[4] = {IM_COL32(229, 50, 45, 255), IM_COL32(47, 168, 79, 255), IM_COL32(240, 196, 25, 255),
                                    IM_COL32(47, 125, 225, 255)};

// A red disc with a white cross, `size` units across, centred at (x, y): the miss mark.
void MissMark(const draw::Canvas& c, float x, float y, float size) {
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 p = c.Px(x, y);
    const float r = size * c.Scale() / 2;
    dl->AddCircleFilled(p, r, IM_COL32(16, 32, 44, 255));
    dl->AddCircleFilled(p, r * 0.82f, IM_COL32(229, 50, 45, 255));
    const float a = r * 0.38f, t = std::max(1.5f, r * 0.22f);
    dl->AddLine({p.x - a, p.y - a}, {p.x + a, p.y + a}, IM_COL32_WHITE, t);
    dl->AddLine({p.x + a, p.y - a}, {p.x - a, p.y + a}, IM_COL32_WHITE, t);
}

// A coloured disc with the player number: the per-player badge.
void Badge(const draw::Canvas& c, int player, float x, float y, float size) {
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 p = c.Px(x, y);
    const float r = size * c.Scale() / 2;
    dl->AddCircleFilled(p, r, IM_COL32(16, 32, 44, 255));
    dl->AddCircleFilled(p, r * 0.84f, kPlayerColour[player]);
    const std::string n = std::to_string(player + 1);
    c.Text(n, x, y, size * 0.8f, {.font = &art::MarioFont(), .white = draw::kWhite});
}
} // namespace

void Draw() noexcept {
    if (!settings_overlay::settings::DeathCounter()) return;
    if (g_nsmbwCurrentSceneProfile != kProfileStage || !InNormalPlay()) return;
    if (!art::Load()) return;
    const draw::Canvas c = slots::HudCanvas();
    const art::Font& font = art::MarioFont();
    const float k = slots::Scale(); // 1, or larger in the game's 4:3 mode
    const float size = slots::kNumberSize * k, icon = slots::kIconSize * k;
    const float left = -c.HalfWidthUnits(); // the picture's left edge
    const bool thisCourse = CurrentCourse() == g_course; // a new course shows 0 until its first death
    const draw::TextStyle style{.font = &font, .white = draw::kWhite, .align = draw::Align::Left};
    const uint32_t mask = slots::ServedMask();

    if (mask & slots::kLivesRowUsed) { // the HUD kept the (hidden) lives row for us
        int slot = 0;
        for (int i = 0; i < 4; ++i) {
            uint32_t entry = 0;
            if (!Memory::TryRead32(kPlayerEntryAddr + uint32_t(i) * 4, entry) || entry == 0) continue;
            const float x = left + slots::kLivesIconInset[slot++] * k, y = slots::kRowY[0] * k;
            Badge(c, i, x, y, icon);
            MissMark(c, x + icon * 0.4f, y - icon * 0.35f, icon * 0.55f);
            const uint32_t n = thisCourse ? g_playerDeaths[size_t(i)].load() : 0;
            c.Text(std::to_string(n), x + icon * 0.75f, y, size, style);
        }
        return;
    }
    // Otherwise one total on the first free row of the top-left corner.
    const int row = std::min(slots::LeftRowsUsed(mask), 3);
    const float x = left + slots::kLeftIconInset * k, y = slots::kRowY[row] * k;
    MissMark(c, x, y, icon);
    c.Text(std::to_string(thisCourse ? g_courseDeaths.load() : 0), x + icon * 0.75f, y, size, style);
}

} // namespace nsmbw_death_counter

using namespace nsmbw_death_counter;

extern "C" void NsmbwDeathCounterRecord(uint32_t playerNo) {
    if (!InNormalPlay()) return;
    if (const uint32_t course = CurrentCourse(); course != g_course) {
        g_course = course;
        g_courseDeaths = 0;
        for (auto& d : g_playerDeaths) d = 0;
    }
    ++g_courseDeaths;
    ++g_totalDeaths;
    if (playerNo < 4) ++g_playerDeaths[playerNo];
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
