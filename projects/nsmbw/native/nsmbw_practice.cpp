// Practice tools on the game thread (docs/futureplans.md item 20, developer request 2026-11-30):
// the level timer's count and the "Restart course" action. Both are drawn / offered by the product
// side (runtime/src/product/nsmbw_level_timer.cpp, F10 > Gameplay).
//
// Level timer. Counts game frames, not wall time, so it is the same at any frame rate or
// interpolation setting. cCounter_c::m_exeFrame (0x8042A64C) is the game's own count of main-loop
// passes, but it also advances while paused (dSys_c's loop in NSMBW-Decomp d_system.cpp increments
// it after fManager_c::mainLoop whatever the stop flags), so this adds its delta each tick only while
// the pause bits of the game-stop word (0x8042A228: GAME_STOP_PAUSE 0x1, OTASUKE_PAUSE 0x4, the
// latter also set by F10) are clear. It starts at 0 when a STAGE scene (profile 5) in normal play
// (mGameMode 0) begins: entering a course or a restart does (both pass through the course-intro
// scene, profile 7); going through a pipe to another area does not (the profile stays 5). It stops when a player starts the goal-pole
// demo (initializeState_DemoGoal below), or in a castle / tower / airship, which have no goal pole,
// when the players start their boss-clear animation (nsmbw_boss_clear.cpp, 2026-12-21).
//
// Restart (the pause window's Restart button): the course starts again from its beginning with its
// music from the start, straight from the course - no world map and no "World 1-1 / lives" screen
// (developer, 2026-11-30). Three steps, on the game thread once nothing is paused:
//   1. Stop the course music the way the goal pole does: daPyDemoMng_c::stopBgmGoalDemo
//      (0x8005B810, translated body) is SndSceneMgr::fn_8019be60(SndSceneMgr::sInstance, 1)
//      (0x8019BE60, instance at 0x8042A788). The first restart left the music running: going
//      course -> course intro -> course with the same song never restarted it (developer report),
//      and a version that went through the world map to reset it was turned down.
//   2. dScCrsin_c::m_isDispOff (0x8042A490) = 1: the course-intro scene shows nothing, as for the
//      game's own restarts (dScRestartCrsin_c::startTitle / reStartPeachCastle set it).
//   3. dCyuukan_c::clear (0x8008EDB0) on dInfo_c::mCyuukan (+0x8) so it starts from the beginning,
//      not a checkpoint, then dFader_c::setFader(FADER_CIRCLE_MIDDLE) (0x800B0DB0) for the circle
//      wipe (developer request) and dInfo_c::startGame (0x800BB7D0, member of dInfo_c::m_instance
//      0x8042A25C) with dInfo_c::m_startGameInfo (0x80315E90), the way the map enters a course.
// Player input is held at nothing from the Restart press until the course is back
// (NsmbwRestartBlocksInput, read by nsmbw_controls.cpp).
//
// Everything goes back to how it was when the course was entered (developer request): coins, lives,
// score, power-ups, star coins. When a course is entered (not after a restart, not through a pipe)
// this copies
//   - the current save slot's in-memory data, dMj2dGame_c (0x980 bytes; current slot =
//     dSaveMng_c::m_instance 0x8042A320 + 0x6C0 + slot * 0x980, slot = s8 at +38, as
//     dSaveMng_c::getSaveGame 0x800E0470 computes it): the coin, life, power-up and item counts per
//     player, the score, the star coins and Super Guide death counts (d_mj2d_data.hpp);
//   - daPyMng_c's mPlayerMode / mCreateItem / mRest (0x80355170 / 0x80355180 / 0x80355190, 4 words
//     each), m_star_time / m_star_count (0x80429F90 / 0x80429F98, 4 halfwords each);
//   - dScStage_c::mCollectionCoin (0x803744B0, 3 words: who took each star coin).
// After a restart they are written back once the course intro (profile 7) has started: by then the
// old course's players are deleted, and dAcPy_c::setSceneChangeInfo (run as each is deleted) has
// already written their current power-up into daPyMng_c, which the copy then replaces.
#include "nsmbw_va.h"  // NSMBW_VA / NSMBW_FUNC: guest addresses are PAL rev 1, mapped per version
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "hle_stubs.h"
#include "ppc_runtime.h"
#include "abi_bridge.h"
#include "memory.h"
#include "recomp_mod_loader.h"

extern "C" uint32_t g_nsmbwCurrentSceneProfile;
extern "C" uint32_t g_nsmbwCurrentViTick;
extern "C" void NsmbwHudLiveTick(); // nsmbw_hud_live.cpp
extern "C" void NsmbwCourseRecordGoal(uint32_t frames); // nsmbw_course_records.cpp

namespace {
constexpr uint32_t kExeFrameAddr = NSMBW_VA(0x8042A64Cu);   // cCounter_c::m_exeFrame
constexpr uint32_t kGameStopAddr = NSMBW_VA(0x8042A228u);
constexpr uint32_t kGameStopPauseMask = 0x1u | 0x4u;
constexpr uint32_t kStartGameInfo = NSMBW_VA(0x80315E90u);  // dInfo_c::m_startGameInfo
constexpr uint32_t kGameModeAddr = kStartGameInfo + 8u;
constexpr uint32_t kInfoInstance = NSMBW_VA(0x8042A25Cu);   // dInfo_c::m_instance
constexpr uint32_t kCyuukanClear = NSMBW_VA(0x8008EDB0u);   // dCyuukan_c::clear
constexpr uint32_t kStartGame = NSMBW_VA(0x800BB7D0u);      // dInfo_c::startGame
constexpr uint32_t kSndSceneMgrInstance = NSMBW_VA(0x8042A788u); // SndSceneMgr::sInstance
constexpr uint32_t kSndStopBgm = NSMBW_VA(0x8019BE60u);           // SndSceneMgr::fn_8019be60
constexpr uint32_t kCrsinDispOff = NSMBW_VA(0x8042A490u);         // dScCrsin_c::m_isDispOff
constexpr uint32_t kSetFader = NSMBW_VA(0x800B0DB0u);             // dFader_c::setFader
constexpr uint32_t kFaderCircleMiddle = 1; // nsmbw-va: not an address
constexpr uint32_t kSaveMngInstance = NSMBW_VA(0x8042A320u);      // dSaveMng_c::m_instance
constexpr uint32_t kSaveGameSize = 0x980;
// The state put back by a restart: {address, bytes}.
struct Region {
    uint32_t addr;
    uint32_t size;
};
constexpr Region kPlayerState[] = {
    {NSMBW_VA(0x80355170u), 16}, // daPyMng_c::mPlayerMode
    {NSMBW_VA(0x80355180u), 16}, // daPyMng_c::mCreateItem
    {NSMBW_VA(0x80355190u), 16}, // daPyMng_c::mRest
    {NSMBW_VA(0x80429F90u), 8},  // daPyMng_c::m_star_time
    {NSMBW_VA(0x80429F98u), 8},  // daPyMng_c::m_star_count
    {NSMBW_VA(0x803744B0u), 12}, // dScStage_c::mCollectionCoin
    // The counters the course itself changes (the save slot above only gets them when the course
    // ends): per-character coins, summed by 0x80060200 for the coin counter (not named in the
    // decomp; written right after mRest), and the score that daPyMng_c::addScore (0x80060690)
    // adds to at r13-23008.
    {NSMBW_VA(0x803551A0u), 16}, // coins, by PLAYER_TYPE_e
    {NSMBW_VA(0x80429FA0u), 4},  // score
};
constexpr uint32_t kProfileCourseIntro = 7;
constexpr uint32_t kProfileStage = 5;

std::atomic<uint32_t> g_frames{0};
std::atomic<bool> g_timing{false};   // a course timer exists (shown)
std::atomic<bool> g_finished{false}; // stopped at the goal pole
// The run began at a checkpoint flag, so its time is not a full run's and is not a best time
// (2026-12-20). dInfo_c::mCyuukan is dInfo_c::m_instance + 8 (dCyuukan_c, d_cyuukan.hpp: vtable,
// mActiveCheckpointIndex +4, mPlayerSetPos +8, mAmbushType +20, mWorldNo +24, mCourseNo +25); by the
// time the course runs, courseIN has cleared a checkpoint that doesn't apply, and Restart clears it.
bool g_fromCheckpoint = false;

bool StartedAtCheckpoint() {
    uint32_t info = 0;
    if (!Memory::TryRead32(kInfoInstance, info) || info == 0) return false;
    const uint32_t cyuukan = info + 8;
    return int32_t(Memory::Read32(cyuukan + 4)) != -1 && Memory::Read8(cyuukan + 24) == Memory::Read8(kStartGameInfo + 12) &&
           Memory::Read8(cyuukan + 25) == Memory::Read8(kStartGameInfo + 13);
}
std::atomic<bool> g_restartRequested{false};
// Set by the pause window's Restart: restart on the next tick even though the game is paused.
std::atomic<bool> g_restartWhilePaused{false};
bool g_wasInCourse = false;
uint32_t g_lastExe = 0;

bool Log() {
    static const bool log = std::getenv("NSMBW_LOG_PRACTICE") != nullptr;
    return log;
}

bool InNormalCourse() {
    uint32_t mode = 0;
    return g_nsmbwCurrentSceneProfile == kProfileStage && Memory::TryRead32(kGameModeAddr, mode) && mode == 0;
}

// The course-entry copy (see the header) and where the save slot was.
uint8_t g_saveCopy[kSaveGameSize];
uint8_t g_playerCopy[128];
uint32_t g_saveCopyAddr = 0;
bool g_haveCopy = false;
bool g_restartInProgress = false; // from the Restart press until the course is back
bool g_restorePending = false;    // restore when the course intro starts

// The coin counter's value: the four per-character counts, as 0x80060200 adds them.
uint32_t TotalCoins() {
    uint32_t sum = 0;
    for (uint32_t i = 0; i < 4; ++i) sum += Memory::Read32(kPlayerState[6].addr + 4 * i);
    return sum;
}

uint32_t CurrentSaveGame() {
    uint32_t mng = 0;
    if (!Memory::TryRead32(kSaveMngInstance, mng) || mng == 0) return 0;
    const int32_t slot = static_cast<int8_t>(Memory::Read8(mng + 38));
    return mng + 0x6C0u + static_cast<uint32_t>(slot) * kSaveGameSize;
}

constexpr uint32_t PlayerStateBytes() {
    uint32_t n = 0;
    for (const Region& r : kPlayerState) n += r.size;
    return n;
}
static_assert(PlayerStateBytes() <= sizeof(g_playerCopy), "g_playerCopy too small");

void CopyCourseEntryState() {
    g_saveCopyAddr = CurrentSaveGame();
    if (g_saveCopyAddr == 0) return;
    for (uint32_t i = 0; i < kSaveGameSize; ++i) g_saveCopy[i] = Memory::Read8(g_saveCopyAddr + i);
    uint32_t o = 0;
    for (const Region& r : kPlayerState) {
        for (uint32_t i = 0; i < r.size; ++i) g_playerCopy[o++] = Memory::Read8(r.addr + i);
    }
    g_haveCopy = true;
}

void RestoreCourseEntryState() {
    if (!g_haveCopy || g_saveCopyAddr != CurrentSaveGame()) return;
    uint32_t changed = 0;
    for (uint32_t i = 0; i < kSaveGameSize; ++i) {
        if (Memory::Read8(g_saveCopyAddr + i) != g_saveCopy[i]) ++changed;
        Memory::Write8(g_saveCopyAddr + i, g_saveCopy[i]);
    }
    const uint32_t livesBefore = Memory::Read32(kPlayerState[2].addr);
    const uint32_t coinsBefore = TotalCoins(), scoreBefore = Memory::Read32(kPlayerState[7].addr);
    uint32_t o = 0;
    for (const Region& r : kPlayerState) {
        for (uint32_t i = 0; i < r.size; ++i) Memory::Write8(r.addr + i, g_playerCopy[o++]);
    }
    if (Log()) std::fprintf(stderr, "[nsmbw][practice] restart: course-entry state restored (%u save-slot bytes had changed; P1 lives %u -> %u; coins %u -> %u; score %u -> %u)\n",
                            changed, livesBefore, Memory::Read32(kPlayerState[2].addr), coinsBefore, TotalCoins(),
                            scoreBefore, Memory::Read32(kPlayerState[7].addr));
}

void Restart() {
    uint32_t info = 0, snd = 0;
    if (!Memory::TryRead32(kInfoInstance, info) || info == 0) return;
    CpuContext* ctx = CurrentCpuContext();
    const CpuContext saved = *ctx;
    if (Memory::TryRead32(kSndSceneMgrInstance, snd) && snd != 0) {
        ctx->gpr[3] = snd;
        ctx->gpr[4] = 1;
        InvokeDirectCpu<kSndStopBgm>(ctx);
    }
    Memory::Write8(kCrsinDispOff, 1);
    ctx->gpr[3] = info + 0x8u; // &dInfo_c::mCyuukan
    InvokeDirectCpu<kCyuukanClear>(ctx);
    ctx->gpr[3] = kFaderCircleMiddle;
    InvokeDirectCpu<kSetFader>(ctx);
    g_restorePending = true;
    ctx->gpr[3] = info;
    ctx->gpr[4] = kStartGameInfo;
    InvokeDirectCpu<kStartGame>(ctx);
    *ctx = saved;
    if (Log()) std::fprintf(stderr, "[nsmbw][practice] restart: music stopped, startGame(course %u-%u) at tick %u\n",
                            Memory::Read8(kStartGameInfo + 12) + 1u, Memory::Read8(kStartGameInfo + 13) + 1u,
                            g_nsmbwCurrentViTick);
}
} // namespace

extern "C" uint32_t NsmbwLevelTimerFrames() { return g_frames; }
extern "C" bool NsmbwLevelTimerActive() { return g_timing; }
extern "C" bool NsmbwLevelTimerFinished() { return g_finished; }
extern "C" bool NsmbwInNormalCourse() { return InNormalCourse(); }
// True from a Restart press until the course is back: nsmbw_controls.cpp then reports no buttons
// and no tilt for every player.
extern "C" bool NsmbwRestartBlocksInput() { return g_restartInProgress; }

extern "C" void NsmbwRequestCourseRestart();
extern "C" void NsmbwRequestCourseRestartNow() {
    g_restartWhilePaused = true;
    NsmbwRequestCourseRestart();
}

extern "C" void NsmbwRequestCourseRestart() {
    g_restartRequested = true;
    g_restartInProgress = true;
    if (Log()) std::fprintf(stderr, "[nsmbw][practice] restart requested at tick %u\n", g_nsmbwCurrentViTick);
}

// Every frame, from the VI pump (nsmbw_tick_read_pump.cpp).
extern "C" void NsmbwPracticeTick() {
    uint32_t exe = 0, stop = 0;
    Memory::TryRead32(kExeFrameAddr, exe);
    Memory::TryRead32(kGameStopAddr, stop);
    const bool inCourse = InNormalCourse();
    // The F10 HUD switches, applied to the game's course HUD panes every frame (nsmbw_hud_live.cpp).
    NsmbwHudLiveTick();
    if (g_restorePending && g_nsmbwCurrentSceneProfile == kProfileCourseIntro) {
        g_restorePending = false;
        RestoreCourseEntryState();
    }
    // NSMBW_DEBUG_RESTART_GIFT=1 (test only): 60 ticks into a course entered from the map, adds 7
    // coins to player 1's character and 1000 to the score, so a Restart has something to undo.
    static const bool gift = std::getenv("NSMBW_DEBUG_RESTART_GIFT") != nullptr;
    static uint32_t giftAt = 0;
    if (gift && giftAt != 0 && inCourse && g_nsmbwCurrentViTick >= giftAt) {
        giftAt = 0;
        const uint32_t type = Memory::Read32(NSMBW_VA(0x80355160u)); // daPyMng_c::mPlayerType[0]
        const uint32_t coin = kPlayerState[6].addr + 4 * (type & 3);
        Memory::Write32(coin, Memory::Read32(coin) + 7);
        Memory::Write32(kPlayerState[7].addr, Memory::Read32(kPlayerState[7].addr) + 1000);
        if (Log()) std::fprintf(stderr, "[nsmbw][practice] test gift: coins now %u, score %u\n", TotalCoins(),
                                Memory::Read32(kPlayerState[7].addr));
    }
    if (inCourse && !g_wasInCourse) {
        if (gift && !g_restartInProgress) giftAt = g_nsmbwCurrentViTick + 60;
        // A course entered from the map (or the title): copy what a restart puts back. After a
        // restart the copy from the first entry stays.
        if (!g_restartInProgress) CopyCourseEntryState();
        g_restartInProgress = false;
        g_frames = 0;
        g_finished = false;
        g_timing = true;
        g_fromCheckpoint = StartedAtCheckpoint();
        // intro-hidden: dScCrsin_c::m_isDispOff when the course begins (Restart sets it; checks
        // that the course intro clears it again, so a later entry from the map shows its screen).
        if (Log()) std::fprintf(stderr, "[nsmbw][practice] timer start: course %u-%u, tick %u, intro-hidden %u, game-stop 0x%X\n",
                                Memory::Read8(kStartGameInfo + 12) + 1u, Memory::Read8(kStartGameInfo + 13) + 1u,
                                g_nsmbwCurrentViTick, Memory::Read8(kCrsinDispOff), stop);
    } else if (inCourse && !g_finished && !(stop & kGameStopPauseMask)) {
        g_frames += exe - g_lastExe;
    }
    if (!inCourse) g_timing = false;
    g_wasInCourse = inCourse;
    g_lastExe = exe;

    // NSMBW_LOG_PLAYER_X=1 (test only): players 1 and 2's x (dActor_c mPos.x, +0xAC) every 10 ticks in a
    // course, through daPyMng_c::getPlayer (0x8005F900). Tests "Player collision": with it off a
    // player walking into another passes it; with it on the two stay apart.
    static const bool logX = std::getenv("NSMBW_LOG_PLAYER_X") != nullptr;
    if (logX && inCourse && g_nsmbwCurrentViTick % 10 == 0) {
        float x[2] = {0, 0};
        CpuContext* ctx = CurrentCpuContext();
        const CpuContext saved = *ctx;
        for (uint32_t i = 0; i < 2; ++i) {
            ctx->gpr[3] = i;
            InvokeDirectCpu<NSMBW_VA(0x8005F900u)>(ctx);
            uint32_t p = ctx->gpr[3], bits = 0;
            if (p != 0 && Memory::TryRead32(p + 0xAC, bits)) std::memcpy(&x[i], &bits, 4);
        }
        *ctx = saved;
        std::fprintf(stderr, "[nsmbw][practice] x: p1 %.1f p2 %.1f (tick %u)\n", x[0], x[1], g_nsmbwCurrentViTick);
    }

    if (g_restartRequested) {
        if (!inCourse) {
            g_restartRequested = false; // asked outside a course: nothing to restart
            g_restartInProgress = false;
        } else if (!(stop & kGameStopPauseMask) || g_restartWhilePaused) {
            g_restartRequested = false;
            g_restartWhilePaused = false;
            Restart();
        }
    }
}

// daPlBase_c::initializeState_DemoGoal (0x80051400): entered when a player grabs the goal pole.
// The original is one tail call through the player's vtable (+648, initDemoGoalBase); this records
// the time, then makes the same call. Reached only through the state machine's state ID, so no
// caller can have inlined it.
// Stops the level timer at a course's finish and records the time as a best time: the goal pole
// (below) or a boss clear (nsmbw_boss_clear.cpp). Game thread.
extern "C" void NsmbwPracticeFinish(const char* what) {
    if (!g_timing || g_finished) return;
    g_finished = true;
    if (Log())
        std::fprintf(stderr, "[nsmbw][practice] %s: %u frames (%.3f s)%s\n", what, g_frames.load(), g_frames.load() / 60.0,
                     g_fromCheckpoint ? ", started at a checkpoint: not a record" : "");
    if (!g_fromCheckpoint) NsmbwCourseRecordGoal(g_frames.load());
}

extern "C" void NsmbwInitDemoGoal_80051400(CpuContext* MKW_RESTRICT ctx) {
    NsmbwPracticeFinish("goal");
    uint32_t r12 = MemoryInline::FlatRead32(ctx->gpr[3] + 96);
    r12 = MemoryInline::FlatRead32(r12 + 648);
    ctx->gpr[12] = r12;
    ctx->ctr = r12;
    InvokeIndirectJump(r12, ctx);
}

PPC_NATIVE_OVERRIDE_VOID(80051400, NsmbwInitDemoGoal_80051400, (CpuContext* ctx), (ctx));
