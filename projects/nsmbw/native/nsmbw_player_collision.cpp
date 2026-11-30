// Option: "Player collision" (F10 > Gameplay; docs/futureplans.md item 18). Off = players in co-op
// pass through each other: no pushing, no bouncing off another player's head.
//
// dAcPy_c::ccCallBack (0x80141E10; address from NSMBW-Decomp's bin/wiimj2d.elf symbol table, source
// in d_a_player.cpp) is the player's body-collider callback, reached only through the collider data
// (sCcDatNewF), so no caller can have inlined it; it is listed in function_map.txt. In the original:
//   if the other collider is a player or a Yoshi, and either player is the other's mpNoHitPlayer
//      (+936): return                                     <- the game's own "can't collide" slot
//   ccCheckAttack (0x80141830)
//   other is a player: checkRideActor (inlined 0x80047580), ccCheckStamp (0x80141BA0, head bounce),
//      ccCheckSideHit (0x80141D30, push via setCcPlayerRev 0x80053940)
//   other is a Yoshi: ride check, stamp (also how an empty Yoshi is mounted), push if ridden
// The edit returns at the first step for player colliders with the option off. Yoshi's own callback
// (daYoshi_c) is not changed, so a ridden Yoshi can still push a player from its side (not tested).
//
// Structural copy of build/nsmbw/functions/func_80141E10.cpp (2026-11-30): only lines marked EDIT
// differ, and with the option on (the default) they do exactly what the original does.
#include "nsmbw_va.h"  // NSMBW_VA / NSMBW_FUNC: guest addresses are PAL rev 1, mapped per version
#include <cstdint>
#include "hle_stubs.h"
#include "ppc_runtime.h"
#include "abi_bridge.h"
#include "memory.h"
#include "recomp_mod_loader.h"

// Forward-declared instead of #include "settings_overlay.h" (SDL3 headers; see nsmbw_power_up_freeze.cpp).
namespace settings_overlay::settings {
bool PlayerCollision() noexcept;
}

extern "C" void NsmbwPlayerCollision_CcCallBack_80141E10(CpuContext* MKW_RESTRICT ctx)
{
    const bool collide = settings_overlay::settings::PlayerCollision();
    uint32_t addr_lfsx_80141F3C_loc_0 = 0;
    uint32_t cr0_0 = 0;
    uint32_t r0_rot_0 = 0;
    uint32_t r0_rot_1 = 0;
    uint32_t r0_rot_2 = 0;

    uint32_t r0 = ctx->gpr[0];
    uint32_t r1 = ctx->gpr[1];
    uint32_t r3 = ctx->gpr[3];
    uint32_t r4 = ctx->gpr[4];
    uint32_t r5 = ctx->gpr[5];
    uint32_t r6 = ctx->gpr[6];
    uint32_t r12 = ctx->gpr[12];
    uint32_t r28 = ctx->gpr[28];
    uint32_t r29 = ctx->gpr[29];
    uint32_t r30 = ctx->gpr[30];
    uint32_t r31 = ctx->gpr[31];
    PPC_FPR f1 = ctx->fpr[1];
    uint32_t cr = ctx->cr;
    uint32_t ctr = ctx->ctr;
    uint32_t xer = ctx->xer;

    goto loc_80141E10;

loc_80141E10:
{
    MemoryInline::FlatWriteRam32((r1 + -32), r1);
    r1 = (r1 + -32);
    r0 = ctx->lr;
    MemoryInline::FlatWriteRam32((r1 + 36), r0);
    MemoryInline::FlatWriteRam32((r1 + 28), r31);
    MemoryInline::FlatWriteRam32((r1 + 24), r30);
    MemoryInline::FlatWriteRam32((r1 + 20), r29);
    r29 = r4;
    MemoryInline::FlatWriteRam32((r1 + 16), r28);
    r28 = r3;
    r0 = MemoryInline::FlatRead8((r4 + 44));
    r30 = MemoryInline::FlatRead32((r3 + 4));
}

loc_80141E40:
{
    r31 = MemoryInline::FlatRead32((r4 + 4));
    if ((static_cast<int32_t>(r0) == static_cast<int32_t>(0))) {
        goto loc_80141E50;
    }
}

loc_80141E48:
{
    SetCRResident(cr, xer, 0, static_cast<uint32_t>(r0), static_cast<uint32_t>(2));
}

loc_80141E4C:
{
    if (((cr & 0x20000000u) == 0)) {
        goto loc_80141E6C;
    }
}

loc_80141E50:
{
    // EDIT: added. r0 = the other collider's kind (0 player, 2 Yoshi), r31 = its owner. With the
    // option off, a player's collider, or a Yoshi someone rides (m_94 != 0), is ignored as if it were
    // this player's mpNoHitPlayer. An empty Yoshi (m_94 == 0) still gets through: landing on it is
    // how a player mounts it (ccCheckStamp -> 0x8014EB70).
    if (!collide) {
        if (r0 == 0 && MemoryInline::FlatRead8((r31 + 908)) == 1) goto loc_80141F50; // mKind == STAGE_ACTOR_PLAYER
        if (r0 == 2 && MemoryInline::FlatRead32((r31 + 5412)) != 0) goto loc_80141F50;
    }
    r0 = MemoryInline::FlatRead32((r31 + 936));
    SetCRResident(cr, xer, 0, static_cast<uint32_t>(r30), static_cast<uint32_t>(r0));
}

loc_80141E58:
{
    if (((cr & 0x20000000u) != 0)) {
        goto loc_80141F50;
    }
}

loc_80141E5C:
{
    r0 = MemoryInline::FlatRead32((r30 + 936));
    SetCRResident(cr, xer, 0, static_cast<uint32_t>(r31), static_cast<uint32_t>(r0));
}

loc_80141E64:
{
    if (((cr & 0x20000000u) == 0)) {
        goto loc_80141E6C;
    }
}

loc_80141E68:
{
    goto loc_80141F50;
}

loc_80141E6C:
{
    r3 = r28;
    r4 = r29;
    ctx->lr = NSMBW_VA(0x80141E78u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[12] = r12;
    ctx->gpr[28] = r28;
    ctx->gpr[29] = r29;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->fpr[1] = f1;
    ctx->cr = cr;
    ctx->ctr = ctr;
    InvokeDirectCpu<NSMBW_VA(0x80141830u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r6 = ctx->gpr[6];
    r12 = ctx->gpr[12];
    r28 = ctx->gpr[28];
    r29 = ctx->gpr[29];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    f1 = ctx->fpr[1];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r3), static_cast<int32_t>(0));
}

loc_80141E7C:
{
    if (((cr & 0x20000000u) == 0)) {
        goto loc_80141F50;
    }
}

loc_80141E80:
{
    r0 = MemoryInline::FlatRead8((r29 + 44));
}

loc_80141E88:
{
    if ((static_cast<int32_t>(r0) != static_cast<int32_t>(0))) {
        goto loc_80141ED4;
    }
}

loc_80141E8C:
{
    r0 = MemoryInline::FlatRead8((r31 + 908));
}

loc_80141E94:
{
    if ((static_cast<uint32_t>(r0) != static_cast<uint32_t>(1))) {
        goto loc_80141ED4;
    }
}

loc_80141E98:
{
    r3 = r30;
    r4 = r31;
    // inline leaf 0x80047580 (12 guest instruction(s))
}

loc_inl0_0x80047580:
{
    r5 = MemoryInline::FlatRead32((r3 + 4104));
    r0 = MemoryInline::FlatRead32(r4);
}

loc_inl0_0x8004758C:
{
    if ((static_cast<int32_t>(r5) == static_cast<int32_t>(r0))) {
        goto loc_inl0_0x800475A0;
    }
}

loc_inl0_0x80047590:
{
    r4 = MemoryInline::FlatRead32((r4 + 4104));
    r0 = MemoryInline::FlatRead32(r3);
}

loc_inl0_0x8004759C:
{
    if ((static_cast<int32_t>(r4) != static_cast<int32_t>(r0))) {
        goto loc_inl0_0x800475A8;
    }
}

loc_inl0_0x800475A0:
{
    r3 = 1;
    goto loc_inl0_cont_80047580;
}

loc_inl0_0x800475A8:
{
    r3 = 0;
}

loc_inl0_cont_80047580:
{
    // end of inlined leaf 0x80047580
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r3), static_cast<int32_t>(0));
}

loc_80141EA8:
{
    if (((cr & 0x20000000u) == 0)) {
        goto loc_80141F50;
    }
}

loc_80141EAC:
{
    r3 = r28;
    r4 = r29;
    ctx->lr = NSMBW_VA(0x80141EB8u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[12] = r12;
    ctx->gpr[28] = r28;
    ctx->gpr[29] = r29;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->fpr[1] = f1;
    ctx->cr = cr;
    ctx->ctr = ctr;
    InvokeDirectCpu<NSMBW_VA(0x80141BA0u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r6 = ctx->gpr[6];
    r12 = ctx->gpr[12];
    r28 = ctx->gpr[28];
    r29 = ctx->gpr[29];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    f1 = ctx->fpr[1];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r3), static_cast<int32_t>(0));
}

loc_80141EBC:
{
    if (((cr & 0x20000000u) == 0)) {
        goto loc_80141F50;
    }
}

loc_80141EC0:
{
    r3 = r28;
    r4 = r29;
    ctx->lr = NSMBW_VA(0x80141ECCu);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[12] = r12;
    ctx->gpr[28] = r28;
    ctx->gpr[29] = r29;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->fpr[1] = f1;
    ctx->cr = cr;
    ctx->ctr = ctr;
    InvokeDirectCpu<NSMBW_VA(0x80141D30u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r6 = ctx->gpr[6];
    r12 = ctx->gpr[12];
    r28 = ctx->gpr[28];
    r29 = ctx->gpr[29];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    f1 = ctx->fpr[1];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r3), static_cast<int32_t>(0));
}

loc_80141ED0:
{
    if (((cr & 0x20000000u) == 0)) {
        goto loc_80141F50;
    }
}

loc_80141ED4:
{
    r0 = MemoryInline::FlatRead8((r29 + 44));
    SetCRResident(cr, xer, 0, static_cast<uint32_t>(r0), static_cast<uint32_t>(2));
}

loc_80141EDC:
{
    if (((cr & 0x20000000u) == 0)) {
        goto loc_80141F50;
    }
}

loc_80141EE0:
{
    r3 = r30;
    r4 = r31;
    // inline leaf 0x80047580 (12 guest instruction(s))
}

loc_inl1_0x80047580:
{
    r5 = MemoryInline::FlatRead32((r3 + 4104));
    r0 = MemoryInline::FlatRead32(r4);
}

loc_inl1_0x8004758C:
{
    if ((static_cast<int32_t>(r5) == static_cast<int32_t>(r0))) {
        goto loc_inl1_0x800475A0;
    }
}

loc_inl1_0x80047590:
{
    r4 = MemoryInline::FlatRead32((r4 + 4104));
    r0 = MemoryInline::FlatRead32(r3);
}

loc_inl1_0x8004759C:
{
    if ((static_cast<int32_t>(r4) != static_cast<int32_t>(r0))) {
        goto loc_inl1_0x800475A8;
    }
}

loc_inl1_0x800475A0:
{
    r3 = 1;
    goto loc_inl1_cont_80047580;
}

loc_inl1_0x800475A8:
{
    r3 = 0;
}

loc_inl1_cont_80047580:
{
    // end of inlined leaf 0x80047580
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r3), static_cast<int32_t>(0));
}

loc_80141EF0:
{
    if (((cr & 0x20000000u) == 0)) {
        goto loc_80141F50;
    }
}

loc_80141EF4:
{
    r3 = r28;
    r4 = r29;
    ctx->lr = NSMBW_VA(0x80141F00u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[12] = r12;
    ctx->gpr[28] = r28;
    ctx->gpr[29] = r29;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->fpr[1] = f1;
    ctx->cr = cr;
    ctx->ctr = ctr;
    InvokeDirectCpu<NSMBW_VA(0x80141BA0u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r6 = ctx->gpr[6];
    r12 = ctx->gpr[12];
    r28 = ctx->gpr[28];
    r29 = ctx->gpr[29];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    f1 = ctx->fpr[1];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r3), static_cast<int32_t>(0));
}

loc_80141F04:
{
    if (((cr & 0x20000000u) == 0)) {
        goto loc_80141F50;
    }
}

loc_80141F08:
{
    r0 = MemoryInline::FlatRead32((r31 + 5412));
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r0), static_cast<int32_t>(0));
}

loc_80141F10:
{
    if (((cr & 0x20000000u) != 0)) {
        goto loc_80141F50;
    }
}

loc_80141F14:
{
    r12 = MemoryInline::FlatRead32((r30 + 96));
    r3 = r30;
    r4 = -1;
    r12 = MemoryInline::FlatRead32((r12 + 232));
    ctr = r12;
    ctx->lr = NSMBW_VA(0x80141F2Cu);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[12] = r12;
    ctx->gpr[28] = r28;
    ctx->gpr[29] = r29;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->fpr[1] = f1;
    ctx->cr = cr;
    ctx->ctr = ctr;
    InvokeIndirectCpu(ctr, ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r6 = ctx->gpr[6];
    r12 = ctx->gpr[12];
    r28 = ctx->gpr[28];
    r29 = ctx->gpr[29];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    f1 = ctx->fpr[1];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    r4 = NSMBW_VA_PAIR(0x802F0000u, 21552);
    r0_rot_1 = PpcRotl32Inline(static_cast<uint32_t>(r3), static_cast<uint32_t>(2));
    r0 = (r0_rot_1 & 1020);
    r4 = (r4 + 21552);
    r3 = r30;
    addr_lfsx_80141F3C_loc_0 = (r4 + r0);
    f1.d = MemoryInline::FlatReadFloat32(addr_lfsx_80141F3C_loc_0);
    r4 = r28;
    r5 = r29;
    r6 = 2;
    ctx->lr = NSMBW_VA(0x80141F50u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->fpr[1] = f1;
    ctx->cr = cr;
    InvokeDirectCpu<NSMBW_VA(0x80053940u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r6 = ctx->gpr[6];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    f1 = ctx->fpr[1];
    cr = ctx->cr;
    xer = ctx->xer;
}

loc_80141F50:
{
    r0 = MemoryInline::FlatRead32((r1 + 36));
    r31 = MemoryInline::FlatRead32((r1 + 28));
    r30 = MemoryInline::FlatRead32((r1 + 24));
    r29 = MemoryInline::FlatRead32((r1 + 20));
    r28 = MemoryInline::FlatRead32((r1 + 16));
    ctx->lr = r0;
    r1 = (r1 + 32);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[12] = r12;
    ctx->gpr[28] = r28;
    ctx->gpr[29] = r29;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->fpr[1] = f1;
    ctx->cr = cr;
    ctx->ctr = ctr;
    return;
}

}

PPC_NATIVE_OVERRIDE_VOID(80141E10, NsmbwPlayerCollision_CcCallBack_80141E10, (CpuContext* ctx), (ctx));
