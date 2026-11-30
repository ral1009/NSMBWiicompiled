// Options: "Infinite lives" and the death counter (F10 > Gameplay; nsmbw_death_counter.cpp draws it).
//
// daPyMng_c::decRest(int plrNo) (0x80060600) is where a life is taken. Its only caller is
// dAcPy_c::initPlayerDownCommon (0x8013D920; NSMBW-Decomp d_a_player.cpp), the first step of every
// "player went down" state (pit, lava, crush, enemy...), and it skips the call for the Item Toad.
// So one call here is one death, and counting at entry gives the death counter for free.
//
// What the translated body does (build/nsmbw/functions/func_80060600.cpp; the C++ body is not
// decompiled yet):
//   changeItemKinopioPlrNo(&plrNo)     0x80060170
//   0x80069530, then 0x801954C0(*(r13-21016), 181, plrNo)   (unchanged, not identified)
//   rest = mRest[mPlayerType[plrNo]]   (0x80355190 indexed by 0x80355160)
//   if (rest > 0) { mRest[type] = rest - 1; if (type == 0) *(r13-22968) = 0; return rest - 1; }
//   return 0;
// With the option on, only the store to mRest is skipped and the unchanged count is returned
// (initPlayerDownCommon ignores the return value). Every other call and store is kept, including
// the unidentified word at r13-22968 (0x80429FC8 in PAL, a daPyMng_c static next to
// mKinopioCarryCount). Not inlined anywhere: the function calls three others, and the translator
// inlines only leaf functions; checked 2026-11-30 (its only caller in the DOL shards is
// 0x8013D920, through InvokeDirectCpu).
//
// Structural copy of build/nsmbw/functions/func_80060600.cpp (2026-11-30): only lines marked EDIT
// differ, and with the option off they do exactly what the original does.
#include "nsmbw_va.h"  // NSMBW_VA / NSMBW_FUNC: guest addresses are PAL rev 1, mapped per version
#include <cstdint>
#include "hle_stubs.h"
#include "ppc_runtime.h"
#include "abi_bridge.h"
#include "memory.h"
#include "recomp_mod_loader.h"

// Forward-declared instead of #include "settings_overlay.h" (it pulls in SDL3 headers, which are not
// on the native sources' include path; same as nsmbw_power_up_freeze.cpp).
namespace settings_overlay::settings {
bool InfiniteLives() noexcept;
}
extern "C" void NsmbwDeathCounterRecord(uint32_t playerNo); // nsmbw_death_counter.cpp

extern "C" void NsmbwDecRest_80060600(CpuContext* MKW_RESTRICT ctx)
{
    const bool infinite = settings_overlay::settings::InfiniteLives();
    NsmbwDeathCounterRecord(ctx->gpr[3]); // EDIT: added; r3 = the player number, before changeItemKinopioPlrNo
    uint32_t cr0_0 = 0;
    uint32_t r0_rot_0 = 0;
    uint32_t r3_addr_0 = 0;
    uint32_t r3_addr_1 = 0;
    uint32_t r3_addr_2 = 0;
    uint32_t r4_addr_0 = 0;
    uint32_t r4_rot_0 = 0;

    uint32_t r0 = ctx->gpr[0];
    uint32_t r1 = ctx->gpr[1];
    uint32_t r3 = ctx->gpr[3];
    uint32_t r4 = ctx->gpr[4];
    uint32_t r5 = ctx->gpr[5];
    uint32_t r13 = ctx->gpr[13];
    uint32_t cr = ctx->cr;
    uint32_t xer = ctx->xer;

    goto loc_80060600;

loc_80060600:
{
    MemoryInline::FlatWriteRam32((r1 + -16), r1);
    r1 = (r1 + -16);
    r0 = ctx->lr;
    MemoryInline::FlatWriteRam32((r1 + 20), r0);
    MemoryInline::FlatWriteRam32((r1 + 8), r3);
    r3 = (r1 + 8);
    ctx->lr = NSMBW_VA(0x80060618u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->cr = cr;
    InvokeDirectCpu<NSMBW_VA(0x80060170u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r13 = ctx->gpr[13];
    cr = ctx->cr;
    xer = ctx->xer;
    r3 = MemoryInline::FlatRead32((r1 + 8));
    ctx->lr = NSMBW_VA(0x80060620u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->cr = cr;
    InvokeDirectCpu<NSMBW_VA(0x80069530u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    cr = ctx->cr;
    r5 = r3;
    r3 = MemoryInline::FlatRead32((r13 + -NSMBW_SDA13(21016)));
    r4 = 181;
    ctx->lr = NSMBW_VA(0x80060630u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->cr = cr;
    InvokeDirectCpu<NSMBW_VA(0x801954C0u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r13 = ctx->gpr[13];
    cr = ctx->cr;
    xer = ctx->xer;
    r0 = MemoryInline::FlatRead32((r1 + 8));
    r4 = NSMBW_VA_PAIR(0x80350000u, 20832);
    r3 = NSMBW_VA_PAIR(0x80350000u, 20880);
    r0_rot_0 = PpcRotl32Inline(static_cast<uint32_t>(r0), static_cast<uint32_t>(2));
    r0 = (r0_rot_0 & -4);
    r4 = (r4 + 20832);
    r4_addr_0 = (r4 + r0);
    r0 = MemoryInline::FlatRead32(r4_addr_0);
    r3 = (r3 + 20880);
    r4_rot_0 = PpcRotl32Inline(static_cast<uint32_t>(r0), static_cast<uint32_t>(2));
    r4 = (r4_rot_0 & -4);
    r3_addr_0 = (r3 + r4);
    r5 = MemoryInline::FlatRead32(r3_addr_0);
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r5), static_cast<int32_t>(0));
}

loc_80060658:
{
    if (((cr & 0x40000000u) != 0)) {
        goto loc_80060664;
    }
}

loc_8006065C:
{
    r3 = 0;
    goto loc_80060680;
}

loc_80060664:
{
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r0), static_cast<int32_t>(0));
}

loc_80060668:
{
    r0 = (r5 + -1);
    r3_addr_1 = (r3 + r4);
    if (!infinite) MemoryInline::FlatWrite32(r3_addr_1, r0); // EDIT: was unconditional (mRest[type] = rest - 1)
    if (((cr & 0x20000000u) == 0)) {
        goto loc_8006067C;
    }
}

loc_80060674:
{
    r0 = 0;
    MemoryInline::FlatWrite32((r13 + -NSMBW_SDA13(22968)), r0);
}

loc_8006067C:
{
    r3 = infinite ? r5 : (r5 + -1); // EDIT: was (r5 + -1); the lives left after this call
}

loc_80060680:
{
    r0 = MemoryInline::FlatRead32((r1 + 20));
    ctx->lr = r0;
    r1 = (r1 + 16);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->cr = cr;
    return;
}

}

PPC_NATIVE_OVERRIDE_VOID(80060600, NsmbwDecRest_80060600, (CpuContext* ctx), (ctx));
