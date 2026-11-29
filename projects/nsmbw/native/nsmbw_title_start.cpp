// The title screen's biome (F10 > System > Title screen, 2026-11-29; nsmbw_title_biome.cpp).
//
// dScRestartCrsin_c::startTitle(isReplay, forceChange) (0x801018E0, NSMBW-Decomp
// d_s_restart_crsin_static.cpp) sets dScRestartCrsin_c::m_startGameInfo (0x80374060) to world 1,
// stage 39 (/Stage/01-40.arc) for the title, or to one of 15 courses for the idle demo, then asks
// for the RESTART_CRSIN scene, which loads the course. Called directly (InvokeDirectCpu) from
// 0x800E1EC0, 0x80102370 and 0x8015D850, so an override here catches every way to the title.
//
// Structural copy of build/nsmbw/functions/func_801018E0.cpp (2026-11-29); the only change is the
// line marked EDIT, on the title path (isReplay == 0) before the stores, which picks the biome while
// nothing is reading the title's file yet (it is read when the next scene starts).
#include "nsmbw_va.h"
#include <cstdint>
#include "hle_stubs.h"
#include "ppc_runtime.h"
#include "abi_bridge.h"
#include "memory.h"
#include "recomp_mod_loader.h"

extern "C" void NsmbwTitleBiomePick(); // runtime/src/product/nsmbw_title_biome.cpp

extern "C" void NsmbwTitleStart(CpuContext* MKW_RESTRICT ctx)
{
    uint32_t cr0_0 = 0;
    uint32_t r0_rot_0 = 0;
    uint32_t r0_rot_1 = 0;
    uint32_t r0_rot_2 = 0;
    uint32_t r3_addr_0 = 0;
    uint32_t r3_addr_1 = 0;
    uint32_t r3_addr_2 = 0;
    uint32_t r6_addr_0 = 0;
    uint32_t r6_addr_1 = 0;
    uint32_t r6_addr_2 = 0;

    uint32_t r0 = ctx->gpr[0];
    uint32_t r1 = ctx->gpr[1];
    uint32_t r3 = ctx->gpr[3];
    uint32_t r4 = ctx->gpr[4];
    uint32_t r5 = ctx->gpr[5];
    uint32_t r6 = ctx->gpr[6];
    uint32_t r7 = ctx->gpr[7];
    uint32_t r13 = ctx->gpr[13];
    uint32_t r31 = ctx->gpr[31];
    uint32_t cr = ctx->cr;
    uint32_t xer = ctx->xer;

    goto loc_801018E0;

loc_801018E0:
{
    MemoryInline::FlatWriteRam32((r1 + -16), r1);
    r1 = (r1 + -16);
    r0 = ctx->lr;
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r3), static_cast<int32_t>(0));
}

loc_801018EC:
{
    MemoryInline::FlatWriteRam32((r1 + 20), r0);
    MemoryInline::FlatWriteRam32((r1 + 12), r31);
    r31 = r4;
    if (((cr & 0x20000000u) == 0)) {
        goto loc_80101924;
    }
}

loc_801018FC:
{
    NsmbwTitleBiomePick(); // EDIT: point /Stage/01-40.arc at the chosen biome before the stage loads
    r4 = NSMBW_VA_PAIR(0x80370000u, 16480);
    r5 = 0;
    r4 = (r4 + 16480);
    r3 = 39;
    r0 = 2;
    MemoryInline::FlatWriteRam8((r4 + 12), static_cast<uint8_t>(r5));
    MemoryInline::FlatWriteRam8((r4 + 13), static_cast<uint8_t>(r3));
    MemoryInline::FlatWriteRam32((r4 + 8), r0);
    MemoryInline::FlatWriteRam8((r4 + 7), static_cast<uint8_t>(r5));
    goto loc_8010196C;
}

loc_80101924:
{
    r3 = NSMBW_VA_PAIR(0x80370000u, 17596);
    r0 = MemoryInline::FlatRead32((r13 + -NSMBW_SDA13(21672)));
    r3 = (r3 + 17596);
    r6 = NSMBW_VA_PAIR(0x802F0000u, 19664);
    r3_addr_1 = (r3 + r0);
    r0 = MemoryInline::FlatRead8(r3_addr_1);
    r5 = NSMBW_VA_PAIR(0x80370000u, 16480);
    r6 = (r6 + 19664);
    r3 = 3;
    r0_rot_1 = PpcRotl32Inline(static_cast<uint32_t>(r0), static_cast<uint32_t>(1));
    r0 = (r0_rot_1 & -2);
    r5 = (r5 + 16480);
    r4 = (r6 + r0);
    r6_addr_1 = (r6 + r0);
    r6 = MemoryInline::FlatRead8(r6_addr_1);
    r4 = MemoryInline::FlatRead8((r4 + 1));
    r0 = 1;
    MemoryInline::FlatWriteRam8((r5 + 12), static_cast<uint8_t>(r6));
    MemoryInline::FlatWriteRam8((r5 + 13), static_cast<uint8_t>(r4));
    MemoryInline::FlatWriteRam32((r5 + 8), r3);
    MemoryInline::FlatWriteRam8((r5 + 7), static_cast<uint8_t>(r0));
}

loc_8010196C:
{
    r7 = NSMBW_VA_PAIR(0x80370000u, 16480);
    r4 = 0;
    r7 = (r7 + 16480);
    r0 = 255;
    r6 = MemoryInline::FlatRead8((r7 + 12));
    r3 = 0;
    r5 = MemoryInline::FlatRead8((r7 + 13));
    MemoryInline::FlatWriteRam8((r7 + 14), static_cast<uint8_t>(r6));
    MemoryInline::FlatWriteRam8((r7 + 15), static_cast<uint8_t>(r5));
    MemoryInline::FlatWriteRam8((r7 + 6), static_cast<uint8_t>(r4));
    MemoryInline::FlatWriteRam8((r7 + 5), static_cast<uint8_t>(r0));
    ctx->lr = NSMBW_VA(0x8010199Cu);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[7] = r7;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    InvokeDirectCpu<NSMBW_VA(0x800B0DB0u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r6 = ctx->gpr[6];
    r7 = ctx->gpr[7];
    r13 = ctx->gpr[13];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    xer = ctx->xer;
    r0 = 1;
    MemoryInline::FlatWrite8((r13 + -NSMBW_SDA13(21744)), static_cast<uint8_t>(r0));
    r4 = r31;
    r5 = r31;
    r3 = 6;
    ctx->lr = NSMBW_VA(0x801019B4u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[7] = r7;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    InvokeDirectCpu<NSMBW_VA(0x800E1F50u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r6 = ctx->gpr[6];
    r7 = ctx->gpr[7];
    r13 = ctx->gpr[13];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    xer = ctx->xer;
    r0 = MemoryInline::FlatRead32((r1 + 20));
    r31 = MemoryInline::FlatRead32((r1 + 12));
    ctx->lr = r0;
    r1 = (r1 + 16);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[7] = r7;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    return;
}

}

PPC_NATIVE_OVERRIDE_VOID(801018E0, NsmbwTitleStart, (CpuContext* ctx), (ctx));
