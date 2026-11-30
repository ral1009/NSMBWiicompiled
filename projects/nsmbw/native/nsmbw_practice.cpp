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
// demo (initializeState_DemoGoal below). Castle / tower / airship ends have no goal pole: there the
// timer keeps running until the scene changes (not handled yet).
//
// Restart course. Re-enters the current course the way the world map enters one: dInfo_c::startGame
// (0x800BB7D0, member of dInfo_c::m_instance 0x8042A25C) with dInfo_c::m_startGameInfo (0x80315E90)
// as the argument, which copies the info onto itself and requests the course-intro scene. First
// dCyuukan_c::clear (0x8008EDB0) on dInfo_c::mCyuukan (+0x8, d_info.hpp) so the course starts from
// the beginning: dCyuukan_c::courseIN keeps a checkpoint taken in the same course (d_cyuukan.cpp).
// Runs only once nothing is paused (the F10 menu that asked for it has finished closing).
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

namespace {
constexpr uint32_t kExeFrameAddr = NSMBW_VA(0x8042A64Cu);   // cCounter_c::m_exeFrame
constexpr uint32_t kGameStopAddr = NSMBW_VA(0x8042A228u);
constexpr uint32_t kGameStopPauseMask = 0x1u | 0x4u;
constexpr uint32_t kStartGameInfo = NSMBW_VA(0x80315E90u);  // dInfo_c::m_startGameInfo
constexpr uint32_t kGameModeAddr = kStartGameInfo + 8u;
constexpr uint32_t kInfoInstance = NSMBW_VA(0x8042A25Cu);   // dInfo_c::m_instance
constexpr uint32_t kCyuukanClear = NSMBW_VA(0x8008EDB0u);   // dCyuukan_c::clear
constexpr uint32_t kStartGame = NSMBW_VA(0x800BB7D0u);      // dInfo_c::startGame
constexpr uint32_t kProfileStage = 5;

std::atomic<uint32_t> g_frames{0};
std::atomic<bool> g_timing{false};   // a course timer exists (shown)
std::atomic<bool> g_finished{false}; // stopped at the goal pole
std::atomic<bool> g_restartRequested{false};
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

void Restart() {
    uint32_t info = 0;
    if (!Memory::TryRead32(kInfoInstance, info) || info == 0) return;
    CpuContext* ctx = CurrentCpuContext();
    const CpuContext saved = *ctx;
    ctx->gpr[3] = info + 0x8u; // &dInfo_c::mCyuukan
    InvokeDirectCpu<kCyuukanClear>(ctx);
    ctx->gpr[3] = info;
    ctx->gpr[4] = kStartGameInfo;
    InvokeDirectCpu<kStartGame>(ctx);
    *ctx = saved;
    if (Log()) std::fprintf(stderr, "[nsmbw][practice] restart: startGame(course %u-%u) at tick %u\n",
                            Memory::Read8(kStartGameInfo + 12) + 1u, Memory::Read8(kStartGameInfo + 13) + 1u,
                            g_nsmbwCurrentViTick);
}
} // namespace

extern "C" uint32_t NsmbwLevelTimerFrames() { return g_frames; }
extern "C" bool NsmbwLevelTimerActive() { return g_timing; }
extern "C" bool NsmbwLevelTimerFinished() { return g_finished; }
extern "C" bool NsmbwInNormalCourse() { return InNormalCourse(); }
extern "C" void NsmbwRequestCourseRestart() {
    g_restartRequested = true;
    if (Log()) std::fprintf(stderr, "[nsmbw][practice] restart requested\n");
}

// Every frame, from the VI pump (nsmbw_tick_read_pump.cpp).
extern "C" void NsmbwPracticeTick() {
    uint32_t exe = 0, stop = 0;
    Memory::TryRead32(kExeFrameAddr, exe);
    Memory::TryRead32(kGameStopAddr, stop);
    const bool inCourse = InNormalCourse();
    if (inCourse && !g_wasInCourse) {
        g_frames = 0;
        g_finished = false;
        g_timing = true;
        if (Log()) std::fprintf(stderr, "[nsmbw][practice] timer start: course %u-%u, tick %u\n",
                                Memory::Read8(kStartGameInfo + 12) + 1u, Memory::Read8(kStartGameInfo + 13) + 1u,
                                g_nsmbwCurrentViTick);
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
        } else if (!(stop & kGameStopPauseMask)) {
            g_restartRequested = false;
            Restart();
        }
    }
}

// daPlBase_c::initializeState_DemoGoal (0x80051400): entered when a player grabs the goal pole.
// The original is one tail call through the player's vtable (+648, initDemoGoalBase); this records
// the time, then makes the same call. Reached only through the state machine's state ID, so no
// caller can have inlined it.
extern "C" void NsmbwInitDemoGoal_80051400(CpuContext* MKW_RESTRICT ctx) {
    if (g_timing && !g_finished) {
        g_finished = true;
        if (Log()) std::fprintf(stderr, "[nsmbw][practice] goal: %u frames (%.3f s)\n", g_frames.load(), g_frames.load() / 60.0);
    }
    uint32_t r12 = MemoryInline::FlatRead32(ctx->gpr[3] + 96);
    r12 = MemoryInline::FlatRead32(r12 + 648);
    ctx->gpr[12] = r12;
    ctx->ctr = r12;
    InvokeIndirectJump(r12, ctx);
}

PPC_NATIVE_OVERRIDE_VOID(80051400, NsmbwInitDemoGoal_80051400, (CpuContext* ctx), (ctx));
