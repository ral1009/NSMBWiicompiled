// The level timer's finish line for courses without a goal pole (developer request 2026-12-21:
// castles, towers, airships and Bowser's castle, "when the player beats the boss").
//
// When a boss is beaten the players play a boss-clear animation: daPlBase_c's AnimePlay state with
// mDemoAnime (+1776, set from the state argument at +5280) = DEMO_ANIME_BOSS_GLAD (2),
// DEMO_ANIME_BOSS_KEY_GET (4) or DEMO_ANIME_BOSS_GLAD_2 (5, the final boss) - NSMBW-Decomp
// d_a_player_base.cpp, executeState_AnimePlay's scDemoAnmFunc table. 1 (BOSS_SET_UP) and 3 (BOSS_
// ATTENTION) are not a finish. Checked 2026-12-21 in 1-Tower (NSMBW_DEBUG_WARP=1-22, GOTO 2:1): the
// log showed 1 at the fight's start, then 2 when Larry was beaten (the developer watched the fight)
// with the timer stopped at 34.017 s, then 3. The timer stops when the first player enters that
// state - the cheer after the boss's defeat animation, the same point in every run, so times compare.
//
// Structural copy of the translated daPlBase_c::initializeState_AnimePlay (0x8004AA60, from
// build/nsmbw/functions/func_8004AA60.cpp) with one EDIT. It is reached only through the state
// machine's state ID, so no caller can have inlined it. (Not daPyDemoMng_c::setBossDownPlayerNo,
// 0x8005CB60, which the bosses call on defeat: it is a two-store leaf inlined into all its callers.)
#include "nsmbw_va.h"  // NSMBW_VA: guest addresses are PAL rev 1, mapped per version
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include "hle_stubs.h"
#include "ppc_runtime.h"
#include "abi_bridge.h"
#include "memory.h"
#include "recomp_mod_loader.h"

extern "C" void NsmbwPracticeFinish(const char* what); // nsmbw_practice.cpp

extern "C" void NsmbwInitAnimePlay_8004AA60(CpuContext* MKW_RESTRICT ctx)
{
    uint32_t cr0_0 = 0;
    uint32_t r0_rot_0 = 0;
    uint32_t r0_rot_1 = 0;
    uint32_t r4_rot_0 = 0;
    uint32_t r5_addze_src_0 = 0;
    uint32_t r5_ca_0 = 0;
    uint32_t r6_rot_0 = 0;

    uint32_t r0 = ctx->gpr[0];
    uint32_t r3 = ctx->gpr[3];
    uint32_t r4 = ctx->gpr[4];
    uint32_t r5 = ctx->gpr[5];
    uint32_t r6 = ctx->gpr[6];
    uint32_t cr = ctx->cr;
    uint32_t xer = ctx->xer;

    goto loc_8004AA60;

loc_8004AA60:
{
    // EDIT: a boss-clear animation stops the level timer and records the time (see the header).
    if (const uint32_t anim = MemoryInline::FlatRead32(r3 + 5280); anim == 2 || anim == 4 || anim == 5) NsmbwPracticeFinish("boss clear");
    else if (anim != 0 && std::getenv("NSMBW_LOG_PRACTICE")) std::fprintf(stderr, "[nsmbw][practice] player demo animation %u (not a finish)\n", anim);
    r0 = MemoryInline::FlatRead32((r3 + 5280));
    MemoryInline::FlatWrite32((r3 + 1776), r0);
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r0), static_cast<int32_t>(0));
}

loc_8004AA6C:
{
    if (((cr & 0x20000000u) != 0)) {
        goto loc_return;
    }
}

loc_8004AA70:
{
    r4 = 3;
    // inline leaf 0x80056C70 (15 guest instruction(s))
    {
        const uint32_t ppcCarryValue = static_cast<uint32_t>(r4);
        const uint32_t ppcCarryShift = static_cast<uint32_t>(5) & 0x3Fu;
        const bool ppcCarryNegative = (ppcCarryValue & 0x80000000u) != 0; // nsmbw-va: not an address
        const uint32_t ppcCarry = ppcCarryShift == 0 ? 0u : (ppcCarryShift >= 32 ? (ppcCarryNegative && ppcCarryValue != 0 ? 1u : 0u) : (ppcCarryNegative && (ppcCarryValue & ((1u << ppcCarryShift) - 1u)) != 0 ? 1u : 0u));
        xer = (xer & 0xDFFFFFFFu) | (ppcCarry << 29);
    }
    r5 = (static_cast<int32_t>(r4) >> 5);
    r0_rot_0 = PpcRotl32Inline(static_cast<uint32_t>(r4), static_cast<uint32_t>(27));
    r0 = (r0_rot_0 & -134217728);
    r5_addze_src_0 = r5;
    r5_ca_0 = (xer >> 29) & 1u;
    r5 = (r5_addze_src_0 + r5_ca_0);
    {
        const uint64_t ppcCarryWide = static_cast<uint64_t>(static_cast<uint32_t>(r5_addze_src_0)) + static_cast<uint64_t>(static_cast<uint32_t>(0)) + (static_cast<uint64_t>(static_cast<uint32_t>(r5_ca_0)) & 1u);
        xer = (xer & 0xDFFFFFFFu) | (static_cast<uint32_t>((ppcCarryWide >> 32) & 1u) << 29);
    }
    r4_rot_0 = PpcRotl32Inline(static_cast<uint32_t>(r4), static_cast<uint32_t>(1));
    r4 = (r4_rot_0 & 1);
    r6_rot_0 = PpcRotl32Inline(static_cast<uint32_t>(r5), static_cast<uint32_t>(2));
    r6 = (r6_rot_0 & -4);
    r0 = (r0 - r4);
    r5 = 1;
    r6 = (r3 + r6);
    r0_rot_1 = PpcRotl32Inline(static_cast<uint32_t>(r0), static_cast<uint32_t>(5));
    r0 = (r0_rot_1 & -1);
    r3 = MemoryInline::FlatRead32((r6 + 4116));
    r0 = (r0 + r4);
    r0 = PPC_Slw(static_cast<uint32_t>(r5), static_cast<uint32_t>(r0));
    r0 = (r3 | r0);
    MemoryInline::FlatWrite32((r6 + 4116), r0);
    // end of inlined leaf 0x80056C70
    ctx->gpr[0] = r0;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->cr = cr;
    ctx->xer = xer;
    return;
}

loc_return:
{
    ctx->gpr[0] = r0;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->cr = cr;
    ctx->xer = xer;
    return;
}

}

PPC_NATIVE_OVERRIDE_VOID(8004AA60, NsmbwInitAnimePlay_8004AA60, (CpuContext* ctx), (ctx));
