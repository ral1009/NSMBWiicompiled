// Death counter (F10 > Gameplay > "Death counter", developer request 2026-11-30; restyled 2026-12-02 to
// the HUD plan in docs/MASTER_PLAN.md). "This level" counts the lives lost on this course since a
// different course was last entered, per player and in total; "All levels" (2026-12-20) every life
// lost in normal play since the game started (kept in memory only). The course is dInfo_c::m_startGameInfo's mWorld1 /
// mLevel1 (+12 / +13, d_info.hpp). It is not reset on the world map: in single player every death
// returns to the map (2026-11-30: death, createRoot(profile=0x3), course again).
//
// Where it is drawn (nsmbw_hud_slots.h; corner stacking since 2026-12-17): in the picture's top-left
// corner, the skull centred on the game's coin icon column (slots::CoinIconX, from the HUD layout).
//   - when the HUD kept the lives row for it (Infinite lives + Death counter): one entry per player
//     who is in the game, packed left to right along that row, each a skull and that player's count (with two or
//     more players a small player-number tag on the skull, in that player's character colour);
//   - otherwise one total, with the skull, on the first row under the game's left items.
// The skull is Microsoft's Fluent Emoji skull (MIT) with a dark outline, the size of the coin icon
// and centred where it is (2026-12-19). Numbers are in the HUD's own Mario font.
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
#include "nsmbw_course_records.h"

#include "nsmbw_hud_slots.h"
#include "nsmbw_menu_art.h"
#include "nsmbw_menu_draw.h"
#include "settings_overlay.h"

#include "memory.h"

#include <aurora/imgui.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>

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
std::array<std::atomic<uint32_t>, 4> g_playerAllDeaths{}; // per player since the game started (All levels)
std::atomic<uint32_t> g_courseDeaths{0};
std::atomic<uint32_t> g_course{0xFFFFFFFFu}; // world << 8 | level (0-based) the counts belong to
std::atomic<uint32_t> g_totalDeaths{0};      // since the game started (All levels, single-entry layout)

bool InNormalPlay() {
    uint32_t mode = 0;
    return Memory::TryRead32(kGameModeAddr, mode) && mode == kGameModeNormal;
}

uint32_t CurrentCourse() {
    uint32_t w = 0; // big-endian word: mWorld1, mLevel1, mWorld2, mLevel2
    return Memory::TryRead32(kCourseAddr, w) ? (w >> 16) : 0xFFFFFFFEu;
}

// Tag colour per character, indexed by daPyMng_c::mPlayerType (0 Mario, 1 Luigi, 2 Blue Toad,
// 3 Yellow Toad - nsmbw_p1_character.cpp has the evidence for 2/3; NSMBW-Decomp's names swap the
// Toads). Until 2026-12-20 this was indexed by player number, so player 1 as Yellow Toad got Mario's
// red tag (developer report with a 2-player screenshot).
constexpr ImU32 kCharacterColour[4] = {IM_COL32(229, 50, 45, 255), IM_COL32(47, 168, 79, 255), IM_COL32(47, 125, 225, 255),
                                       IM_COL32(240, 196, 25, 255)};
constexpr ImU32 kOutline = IM_COL32(16, 32, 44, 255); // the HUD art's dark outline

#include "nsmbw_hud_icons.inc" // kSkullPng

// The skull icon (developer request 2026-12-19: "a skull emoji", the size of the HUD's other icons,
// at their x). Microsoft's Fluent Emoji "Skull" in its 3D style (MIT; picked by the developer from
// nine open emoji, 2026-12-19), embedded as a 128 px PNG (projects/nsmbw/assets/hud/,
// gen_hud_icons.py). The game's HUD icons have a dark outline and the emoji has none, so the outline
// is the image drawn in the outline colour at eight offsets underneath. `h` units square, centred at
// (x, y).
void Skull(const draw::Canvas& c, float x, float y, float h) {
    static const ImTextureID texture = aurora_imgui_add_texture_png(kSkullPng, sizeof(kSkullPng), nullptr, nullptr);
    if (!texture) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 p = c.Px(x, y);
    const float half = h * c.Scale() / 2;
    const float o = std::max(1.5f, half * 0.12f); // outline width, pixels
    const auto at = [&](float dx, float dy, ImU32 tint) {
        dl->AddImage(texture, {p.x - half + dx, p.y - half + dy}, {p.x + half + dx, p.y + half + dy}, {0, 0}, {1, 1}, tint);
    };
    constexpr float kD = 0.7071f;
    for (const auto [dx, dy] : {std::pair{1.f, 0.f}, {-1.f, 0.f}, {0.f, 1.f}, {0.f, -1.f}, {kD, kD}, {-kD, kD}, {kD, -kD}, {-kD, -kD}})
        at(dx * o, dy * o, kOutline);
    at(0, 0, IM_COL32_WHITE);
}

// NSMBW_DEBUG_DEATH_COUNTS=<p1>,<p2>,... (test switch, 2026-12-20) shows those per-player counts in
// place of the real ones, to check the layout with long numbers without dying that often.
const std::array<int, 4>& DebugCounts() {
    static const std::array<int, 4> counts = [] {
        std::array<int, 4> a{-1, -1, -1, -1};
        if (const char* e = std::getenv("NSMBW_DEBUG_DEATH_COUNTS"))
            std::sscanf(e, "%d,%d,%d,%d", &a[0], &a[1], &a[2], &a[3]);
        return a;
    }();
    return counts;
}

// A small disc with the player number in that player's character colour, at the skull's lower right
// when more than one player plays.
void PlayerTag(const draw::Canvas& c, int player, float x, float y, float size) {
    uint32_t type = 0;
    if (!Memory::TryRead32(kPlayerTypeAddr + uint32_t(player) * 4, type) || type > 3) type = uint32_t(player);
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 p = c.Px(x, y);
    const float r = size * c.Scale() / 2;
    dl->AddCircleFilled(p, r, kOutline);
    dl->AddCircleFilled(p, r * 0.82f, kCharacterColour[type]);
    c.Text(std::to_string(player + 1), x, y, size * 0.8f, {.font = &art::MarioFont(), .white = draw::kWhite});
}
} // namespace

void Draw() noexcept {
    if (!settings_overlay::settings::DeathCounter()) return;
    if (g_nsmbwCurrentSceneProfile != kProfileStage || !InNormalPlay()) return;
    if (!art::Load()) return;
    const float fade = slots::FaderVisibility();
    if (fade <= 0.0f) return;
    const slots::AlphaScope alpha(fade); // goes with the game's scene wipe
    const draw::Canvas c = slots::HudCanvas();
    const art::Font& font = art::MarioFont();
    const float k = slots::Scale(); // 1, or larger in the game's 4:3 mode
    const float size = slots::kNumberSize * k, skull = slots::kSkullSize * k;
    // F10 "All levels": every death since the game started; "This level": the current course only.
    const bool all = settings_overlay::settings::DeathCounterAllLevels();
    const bool thisCourse = all || CurrentCourse() == g_course; // a new course shows 0 until its first death
    const draw::TextStyle style{.font = &font, .white = draw::kWhite, .align = draw::Align::Left};
    const uint32_t mask = slots::ServedMask();
    // The skull is centred on the coin icon's column; the number starts just right of it.
    const float numDx = skull * 0.5f + 1.5f * k;
    // Space between one player's number and the next player's skull: enough that the player tag
    // (which sticks out past the skull's right side) doesn't touch the previous number.
    constexpr float kEntryGap = 12.0f;

    if (mask & slots::kLivesRowUsed) { // the HUD kept the (hidden) lives row for us
        int players = 0;
        for (int i = 0; i < 4; ++i) {
            uint32_t entry = 0;
            players += Memory::TryRead32(kPlayerEntryAddr + uint32_t(i) * 4, entry) && entry != 0;
        }
        // Entries are packed left to right: each skull starts kEntryGap after the previous number.
        // (Until 2026-12-20 they sat at the lives row's own slots, kLivesIconInset, 73 units apart -
        // spaced for the game's "icon x 05" entries, so a skull and one digit left a ~40-unit hole.)
        const float y = slots::kRowY[0] * k;
        float x = slots::CoinIconX(c);
        for (int i = 0; i < 4; ++i) {
            uint32_t entry = 0;
            if (!Memory::TryRead32(kPlayerEntryAddr + uint32_t(i) * 4, entry) || entry == 0) continue;
            Skull(c, x, y, skull);
            if (players > 1) PlayerTag(c, i, x + skull * 0.38f, y - skull * 0.38f, skull * 0.5f);
            uint32_t n = !thisCourse ? 0 : all ? g_playerAllDeaths[size_t(i)].load() : g_playerDeaths[size_t(i)].load();
            if (DebugCounts()[size_t(i)] >= 0) n = uint32_t(DebugCounts()[size_t(i)]);
            // Packed by the drawn width, so later entries move right as a count gains a digit. Reserving
            // two digits' width was tried and turned down (developer, 2026-12-20): it leaves a gap
            // after one-digit counts and still moves at 100.
            const float w = c.Text(std::to_string(n), x + numDx, y, size, style);
            x += numDx + w + kEntryGap * k + skull * 0.5f;
        }
        return;
    }
    // Otherwise one total on the first free row of the top-left corner.
    const int row = std::min(slots::LeftRowsUsed(mask), 3);
    const float x = slots::CoinIconX(c), y = slots::kRowY[row] * k;
    Skull(c, x, y, skull);
    const uint32_t total = !thisCourse ? 0 : all ? g_totalDeaths.load() : g_courseDeaths.load();
    c.Text(std::to_string(total), x + numDx, y, size, style);
}

void DrawSkull(const draw::Canvas& c, float x, float y, float h) { Skull(c, x, y, h); }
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
    NsmbwCourseRecordDeath(); // the saved per-course count (world map rows)
    if (playerNo < 4) {
        ++g_playerDeaths[playerNo];
        ++g_playerAllDeaths[playerNo];
    }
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
