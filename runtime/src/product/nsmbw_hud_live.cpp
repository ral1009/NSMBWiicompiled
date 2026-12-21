// The course HUD switches, applied live (developer request 2026-12-18: "why does the level have to be
// restarted"). F10 > Gameplay can remove parts of the game's course HUD: the lives row with Infinite
// lives, the clock with Unlimited time, and coins, Star Coins and score by their Show switches. Until
// 2026-12-18 that was a modified copy of Layout/gameScene/gameScene.arc served at the next course load;
// now the game's own HUD panes are changed in memory every frame, so a switch shows on the next frame.
//
// Finding the HUD. The course HUD is a dGameDisplay_c object (profile GAMEDISPLAY, number 708:
// d_profile.hpp's line minus 3, the rule nsmbw_menu_mouse.cpp uses). Each frame we walk the game's
// execute list (0x80377D34; each node: next +4, owner +8; an object's profile is the high half of its
// +8 word) for that object, then find in it a pointer to a parentless pane named "RootPane" whose tree
// holds N_areaZanki_00. The pointer's offset is remembered, so after the first frame of a course this
// is one read. If the object is gone (another scene), nothing is written: the walk is what keeps us
// from writing into a freed layout.
//
// The panes (nw4r::lyt::Pane, NSMBW-Decomp lyt_pane.h: parent +0x0C, child list +0x10 (node at +0x14,
// each child's own node at child + 4), translation +0x2C / +0x30, flags +0xBB (bit 0 visible), name
// +0xBC):
//   N_areaZanki_00   lives row                always hidden with Infinite lives
//   P_timer_00, T_time_00  the clock's icon and number; hidden with Unlimited time. Not N_time_00: the
//                    game sets that one visible itself (2026-12-02, hudA / hudB shots).
//   N_coin_00        coin count                Show coins
//   N_collection_00  the Star Coins            Show Star Coins
//   N_areaScore_00   score                     Show score
// Shown left-column parts move up into the rows left empty; the score moves to the right edge when it
// is alone on its row, or left when the level timer takes the clock's place. Positions are always
// written as the layout's own value plus our offset, the layout's values read when a HUD is first
// found. A pane is made visible again only if we hid it, so the game's own visibility changes are left
// alone.
//
// NSMBW_LOG_HUD=1 logs when a HUD is found and each change of the applied mask.
#include "nsmbw_va.h"  // NSMBW_VA: guest addresses are PAL rev 1, mapped per version
#include "nsmbw_hud_slots.h"
#include "settings_overlay.h"

#include "memory.h"

#include <array>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

extern "C" uint32_t g_nsmbwCurrentSceneProfile;

namespace {
using namespace nsmbw_hud_slots;

constexpr uint32_t kExecuteListAddr = NSMBW_VA(0x80377D34u);
constexpr uint16_t kProfileGameDisplay = 708;
constexpr uint32_t kOwnerScanBytes = 0x1000;
constexpr uint32_t kPaneParent = 0x0C, kPaneChildNode = 0x14, kPaneLink = 0x04;
constexpr uint32_t kPaneX = 0x2C, kPaneY = 0x30, kPaneScaleX = 0x44, kPaneFlag = 0xBB, kPaneName = 0xBC;
constexpr uint32_t kPaneGlbA = 0x84, kPaneGlbTx = 0x84 + 12; // mGlbMtx (MTX34 at +0x84): x scale, x translation

// Row offsets for the left column, in layout units (icon centres of the lives / coin / Star Coin rows).
constexpr float kLayoutRowY[3] = {189.0f, 153.0f, 120.0f};
// Score x offsets (N_areaScore_00 is at x -49 in N_proportionR_00), measured from screenshots.
constexpr float kScoreDxAlone = 84.0f;     // right edge, where the clock's number ends
constexpr float kScoreDxForTimer = -50.0f; // room for the wider "0:00.00" and its icon

enum Part { kLives, kClockIcon, kClockText, kCoins, kStars, kScore, kPartCount };
constexpr const char* kPartName[kPartCount] = {"N_areaZanki_00", "P_timer_00", "T_time_00",
                                               "N_coin_00", "N_collection_00", "N_areaScore_00"};

struct PaneState {
    uint32_t addr = 0;
    float x0 = 0, y0 = 0; // the layout's own position
    bool hiddenByUs = false;
};

std::array<PaneState, kPartCount> g_panes;
uint32_t g_coinIcon = 0; // P_coin_00, the coin icon inside N_coin_00
std::atomic<float> g_coinIconX{0.0f};
uint32_t g_root = 0, g_rootOffset = 0;
std::atomic<uint32_t> g_applied{0};
uint32_t g_lastLogged = 0xFFFFFFFFu;

bool Log() {
    static const bool log = std::getenv("NSMBW_LOG_HUD") != nullptr;
    return log;
}

bool InGuestRam(uint32_t a) { return a >= 0x80000000u && a < 0x81800000u; } // nsmbw-va: not an address

bool NameIs(uint32_t addr, const char* want) {
    for (uint32_t i = 0;; ++i) {
        const char c = char(Memory::Read8(addr + i));
        if (c != want[i]) return false;
        if (c == 0) return true;
        if (i >= 16) return false;
    }
}

template <typename F>
void ForEachPane(uint32_t pane, int& budget, F&& f) {
    if (!InGuestRam(pane) || --budget < 0) return;
    f(pane);
    const uint32_t head = pane + kPaneChildNode;
    uint32_t node = Memory::Read32(head);
    for (int n = 0; n < 256 && node != head && InGuestRam(node) && budget > 0; ++n) {
        ForEachPane(node - kPaneLink, budget, f);
        node = Memory::Read32(node);
    }
}

// The HUD object's address, or 0 when none is alive.
uint32_t FindOwner() {
    uint32_t node = Memory::Read32(kExecuteListAddr);
    for (uint32_t n = 0; InGuestRam(node) && n < 4096; ++n) {
        const uint32_t owner = Memory::Read32(node + 8u);
        if (InGuestRam(owner) && uint16_t(Memory::Read32(owner + 8u) >> 16) == kProfileGameDisplay) return owner;
        node = Memory::Read32(node + 4u);
    }
    return 0;
}

// Fills g_panes from a root pane; false when the tree is not the course HUD.
bool ReadPanes(uint32_t root) {
    std::array<uint32_t, kPartCount> found{};
    int budget = 512;
    ForEachPane(root, budget, [&](uint32_t pane) {
        for (int i = 0; i < kPartCount; ++i) {
            if (found[size_t(i)] == 0 && NameIs(pane + kPaneName, kPartName[i])) found[size_t(i)] = pane;
        }
    });
    if (found[kLives] == 0) return false;
    g_coinIcon = 0;
    if (found[kCoins] != 0) {
        int b = 64;
        ForEachPane(found[kCoins], b, [&](uint32_t pane) {
            if (g_coinIcon == 0 && NameIs(pane + kPaneName, "P_coin_00")) g_coinIcon = pane;
        });
    }
    for (int i = 0; i < kPartCount; ++i) {
        PaneState& p = g_panes[size_t(i)];
        p = PaneState{};
        p.addr = found[size_t(i)];
        if (p.addr != 0) {
            p.x0 = Memory::ReadFloat32(p.addr + kPaneX);
            p.y0 = Memory::ReadFloat32(p.addr + kPaneY);
        }
    }
    return true;
}

uint32_t FindRoot(uint32_t owner) {
    if (g_rootOffset != 0) {
        const uint32_t r = Memory::Read32(owner + g_rootOffset);
        if (r == g_root && r != 0) return r; // the same HUD as last frame
    }
    for (uint32_t off = 0; off + 4 <= kOwnerScanBytes; off += 4) {
        const uint32_t r = Memory::Read32(owner + off);
        if (!InGuestRam(r) || Memory::Read32(r + kPaneParent) != 0 || !NameIs(r + kPaneName, "RootPane")) continue;
        if (!ReadPanes(r)) continue;
        g_root = r;
        g_rootOffset = off;
        if (Log()) std::fprintf(stderr, "[nsmbw][hud] course HUD found: object %08X, root pane %08X at +0x%X\n", owner, r, off);
        return r;
    }
    return 0;
}

uint32_t MaskFromSettings() {
    namespace s = settings_overlay::settings;
    uint32_t m = 0;
    if (s::InfiniteLives()) m |= kNoLives;
    if (s::InfiniteLives() && s::DeathCounter()) m |= kLivesRowUsed;
    if (s::UnlimitedTime()) m |= kNoClock;
    if (s::UnlimitedTime() && s::LevelTimer()) m |= kTimerInClock;
    if (!s::HudCoins()) m |= kNoCoins;
    if (!s::HudStarCoins()) m |= kNoStars;
    if (!s::HudScore()) m |= kNoScore;
    return m;
}

void SetShown(PaneState& p, bool shown) {
    if (p.addr == 0) return;
    const uint8_t flag = Memory::Read8(p.addr + kPaneFlag);
    if (!shown) {
        if (flag & 1) Memory::Write8(p.addr + kPaneFlag, uint8_t(flag & ~1u));
        p.hiddenByUs = true;
    } else if (p.hiddenByUs) {
        Memory::Write8(p.addr + kPaneFlag, uint8_t(flag | 1u));
        p.hiddenByUs = false;
    }
}

// The coin icon's centre x in the HUD layout's screen space, for the death counter's skull
// (2026-12-20). That space is 608 units across the whole picture at every aspect ratio (the game lays
// out in 4:3 and squeezes the left/right groups horizontally for wider pictures), so an inset in
// canvas units measured at one aspect was wrong at another: the skull sat ~9 units right of the
// coin at 16:9 after being measured at 21:9. Logged (NSMBW_LOG_HUD_PANES=1): P_coin_00's global
// x is -268.46 at 16:9 and -270.26 at 21:9; times HalfWidthUnits / 304 that is 35.5 / 44.3 units from
// the left edge, matching both screenshots.
// Read from the icon's own global matrix (mGlbMtx). The game doesn't update the matrix of a hidden
// pane, so with coins hidden the last value is kept; if coins were hidden from the course's first
// frame there is none, and the parent's matrix and the local positions give an estimate. That
// estimate misses a horizontal factor in N_coin_00's global scale that isn't in its parent's matrix
// or its own mScale (16:9: global 0.548 = 0.750 x 0.731) and is ~3 units off at 16:9; where the 0.731
// comes from is not known.
void StoreCoinIconX() {
    const uint32_t coin = g_panes[kCoins].addr;
    if (coin == 0 || g_coinIcon == 0) return;
    float x = Memory::ReadFloat32(g_coinIcon + kPaneGlbTx);
    const bool own = Memory::ReadFloat32(g_coinIcon + kPaneGlbA) != 0.0f && x != 0.0f;
    if (!own) {
        const uint32_t parent = Memory::Read32(coin + kPaneParent);
        if (!InGuestRam(parent)) return;
        x = Memory::ReadFloat32(parent + kPaneGlbTx) +
            Memory::ReadFloat32(parent + kPaneGlbA) *
                (Memory::ReadFloat32(coin + kPaneX) +
                 Memory::ReadFloat32(coin + kPaneScaleX) * Memory::ReadFloat32(g_coinIcon + kPaneX));
    }
    if (x > -400.0f && x < 0.0f) g_coinIconX = x;
    static const bool log = std::getenv("NSMBW_LOG_HUD_PANES") != nullptr;
    if (log) {
        static int frames = 0;
        if (++frames % 120 == 0)
            std::fprintf(stderr, "[nsmbw][hud-pane] coin icon x %.2f (%s)\n", x, own ? "its matrix" : "estimate");
    }
}

void Place(const PaneState& p, float dx, float dy) {
    if (p.addr == 0) return;
    Memory::WriteFloat32(p.addr + kPaneX, p.x0 + dx);
    Memory::WriteFloat32(p.addr + kPaneY, p.y0 + dy);
}
} // namespace

// Every frame from the game thread (nsmbw_practice.cpp, the VI pump).
extern "C" void NsmbwCourseRecordsMapTick(); // nsmbw_course_records.cpp

extern "C" void NsmbwHudLiveTick() {
    NsmbwCourseRecordsMapTick();
    const uint32_t owner = FindOwner();
    const uint32_t root = owner != 0 ? FindRoot(owner) : 0;
    if (root == 0) {
        g_root = 0;
        g_applied = 0;
        return;
    }
    const uint32_t m = MaskFromSettings();
    // With Infinite lives the game's lives count is never shown. With the death counter as well
    // (kLivesRowUsed) only the row's space is kept for the deaths: the left items below don't move
    // up into it. Showing the pane then drew the game's lives under our deaths (developer, 2026-12-19).
    SetShown(g_panes[kLives], !(m & kNoLives));
    SetShown(g_panes[kClockIcon], !(m & kNoClock));
    SetShown(g_panes[kClockText], !(m & kNoClock));
    SetShown(g_panes[kCoins], !(m & kNoCoins));
    SetShown(g_panes[kStars], !(m & kNoStars));
    SetShown(g_panes[kScore], !(m & kNoScore));
    int row = (m & kNoLives) && !(m & kLivesRowUsed) ? 0 : 1;
    Place(g_panes[kCoins], 0, (m & kNoCoins) ? 0 : kLayoutRowY[row] - kLayoutRowY[1]);
    if (!(m & kNoCoins)) ++row;
    Place(g_panes[kStars], 0, kLayoutRowY[row] - kLayoutRowY[2]);
    const float scoreDx = !(m & kNoClock) ? 0 : (m & kTimerInClock) ? kScoreDxForTimer : kScoreDxAlone;
    Place(g_panes[kScore], scoreDx, 0);
    g_applied = m;
    StoreCoinIconX();
    if (Log() && m != g_lastLogged) {
        g_lastLogged = m;
        std::fprintf(stderr, "[nsmbw][hud] course HUD mask 0x%02x applied (scene %u)\n", m, g_nsmbwCurrentSceneProfile);
    }
}

// The mask applied to the HUD on screen (bits in nsmbw_hud_slots.h); 0 when there is no course HUD.
extern "C" uint32_t NsmbwHudAppliedMask() { return g_applied; }
// The coin icon's centre x in layout units (608 across the picture), 0 before the first course HUD.
extern "C" float NsmbwHudCoinIconX() { return g_coinIconX; }
