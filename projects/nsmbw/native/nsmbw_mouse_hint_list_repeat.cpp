// Hint movie list, second key state (0x807968C0, d_basesNP; dModelPlayManager_c, profile 729): structural copy of
// build/nsmbw-d_basesNP/functions/func_807968C0.cpp with one EDIT: the mouse jumps straight to an entry
// (2026-12-19, docs/futureplans.md 7f). Up / down go through 0x80795FC0, which returns the next entry
// (+2704, 0-4 on the page; down only to an entry that exists); when it differs from the current one
// it is stored, the cursor sound plays and the button-change state follows. The EDIT replaces that
// result with the mouse's target. 0x807965F0 has the same code (nsmbw_mouse_hint_list.cpp).
#include "nsmbw_va.h"  // NSMBW_VA / NSMBW_FUNC: guest addresses are PAL rev 1, mapped per version
#include <cstdint>
#include "hle_stubs.h"
#include "ppc_runtime.h"
#include "abi_bridge.h"
#include "memory.h"
#include "recomp_mod_loader.h"

// runtime/src/product/nsmbw_menu_mouse.cpp: the button the mouse wants this menu to go to
// (an index in the menu's own numbering), or -1. Taken once.
extern "C" int32_t NsmbwMenuMouseTakeJump(uint32_t menu);

extern "C" void NsmbwHintListKeyRepeat_807968C0(CpuContext* MKW_RESTRICT ctx)
{
    uint32_t cr0_0 = 0;

    uint32_t r0 = ctx->gpr[0];
    uint32_t r1 = ctx->gpr[1];
    uint32_t r3 = ctx->gpr[3];
    uint32_t r4 = ctx->gpr[4];
    uint32_t r5 = ctx->gpr[5];
    uint32_t r6 = ctx->gpr[6];
    uint32_t r12 = ctx->gpr[12];
    uint32_t r30 = ctx->gpr[30];
    uint32_t r31 = ctx->gpr[31];
    uint32_t cr = ctx->cr;
    uint32_t ctr = ctx->ctr;
    uint32_t xer = ctx->xer;

    goto loc_807968C0;

loc_807968C0:
{
    MemoryInline::FlatWriteRam32((r1 + -16), r1);
    r1 = (r1 + -16);
    r0 = ctx->lr;
    r4 = NSMBW_VA_PAIR(0x80430000u, -24016);
    MemoryInline::FlatWriteRam32((r1 + 20), r0);
    MemoryInline::FlatWriteRam32((r1 + 12), r31);
    r31 = NSMBW_VA_PAIR(0x80990000u, 12432);
    r31 = (r31 + 12432);
    MemoryInline::FlatWriteRam32((r1 + 8), r30);
    r30 = r3;
    r4 = MemoryInline::FlatRead32((r4 + -24016));
    r0 = MemoryInline::FlatRead32((r3 + 2744));
    r4 = MemoryInline::FlatRead32((r4 + 4));
    r5 = MemoryInline::FlatRead32((r4 + 20));
    r5 = (r5 & 15);
    SetCRResident(cr, xer, 0, static_cast<uint32_t>(r5), static_cast<uint32_t>(r0));
}

loc_807968FC:
{
    if (((cr & 0x20000000u) != 0)) {
        goto loc_80796918;
    }
}

loc_80796900:
{
    r3 = (r3 + 116);
    r12 = MemoryInline::FlatRead32(r3);
    r4 = (r31 + 168);
    r12 = MemoryInline::FlatRead32((r12 + 24));
    ctr = r12;
    ctx->lr = NSMBW_VA(0x80796914u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[12] = r12;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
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
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    goto loc_80796A48;
}

loc_80796918:
{
    r4 = MemoryInline::FlatRead32((r3 + 2740));
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r4), static_cast<int32_t>(0));
}

loc_80796920:
{
    if (((cr & 0x20000000u) != 0)) {
        goto loc_80796930;
    }
}

loc_80796924:
{
    r0 = (r4 + -1);
    MemoryInline::FlatWrite32((r3 + 2740), r0);
    goto loc_80796A48;
}

loc_80796930:
{
}

loc_80796934:
{
    if ((static_cast<uint32_t>(r5) != static_cast<uint32_t>(4))) {
        goto loc_80796990;
    }
}

loc_80796938:
{
    r4 = MemoryInline::FlatRead32((r3 + 2736));
    r6 = MemoryInline::FlatRead32((r3 + 2696));
    r0 = (r4 + -1);
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r6), static_cast<int32_t>(r0));
}

loc_80796948:
{
    if (((cr & NSMBW_VA(0x80000000u)) == 0)) {
        goto loc_80796990;
    }
}

loc_8079694C:
{
    r4 = (r6 + 1);
    r0 = 1;
    MemoryInline::FlatWrite32((r3 + 2700), r4);
    r5 = NSMBW_VA_PAIR(0x80430000u, -23128);
    r4 = 0;
    MemoryInline::FlatWrite32((r3 + 2680), r0);
    r3 = MemoryInline::FlatRead32((r5 + -23128));
    ctx->lr = NSMBW_VA(0x8079696Cu);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    ctx->ctr = ctr;
    InvokeDirectCpu<NSMBW_VA(0x8010C890u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r6 = ctx->gpr[6];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    r0 = 0;
    MemoryInline::FlatWrite8((r30 + 2689), static_cast<uint8_t>(r0));
    r3 = (r30 + 116);
    r4 = (r31 + 1000);
    r12 = MemoryInline::FlatRead32((r30 + 116));
    r12 = MemoryInline::FlatRead32((r12 + 24));
    ctr = r12;
    ctx->lr = NSMBW_VA(0x8079698Cu);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[12] = r12;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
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
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    goto loc_80796A48;
}

loc_80796990:
{
    SetCRResident(cr, xer, 0, static_cast<uint32_t>(r5), static_cast<uint32_t>(8));
}

loc_80796994:
{
    if (((cr & 0x20000000u) == 0)) {
        goto loc_807969E8;
    }
}

loc_80796998:
{
    r4 = MemoryInline::FlatRead32((r3 + 2696));
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r4), static_cast<int32_t>(0));
}

loc_807969A0:
{
    if (((cr & 0x40000000u) == 0)) {
        goto loc_807969E8;
    }
}

loc_807969A4:
{
    r4 = (r4 + -1);
    r0 = 2;
    MemoryInline::FlatWrite32((r3 + 2700), r4);
    r5 = NSMBW_VA_PAIR(0x80430000u, -23128);
    r4 = 0;
    MemoryInline::FlatWrite32((r3 + 2680), r0);
    r3 = MemoryInline::FlatRead32((r5 + -23128));
    ctx->lr = NSMBW_VA(0x807969C4u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    ctx->ctr = ctr;
    InvokeDirectCpu<NSMBW_VA(0x8010C890u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r6 = ctx->gpr[6];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    r0 = 0;
    MemoryInline::FlatWrite8((r30 + 2689), static_cast<uint8_t>(r0));
    r3 = (r30 + 116);
    r4 = (r31 + 1000);
    r12 = MemoryInline::FlatRead32((r30 + 116));
    r12 = MemoryInline::FlatRead32((r12 + 24));
    ctr = r12;
    ctx->lr = NSMBW_VA(0x807969E4u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[12] = r12;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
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
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    goto loc_80796A48;
}

loc_807969E8:
{
    r4 = MemoryInline::FlatRead32((r30 + 2704));
    r3 = r30;
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->cr = cr;
    InvokeDirectCpu<NSMBW_VA(0x80795FC0u)>(ctx);
    // EDIT: the mouse wants another entry on this page: go straight there (nsmbw_menu_mouse.cpp).
    // Only to an entry 0x80795FC0 itself would move to: the first, or one whose word at
    // +468 + 32 * (page * 5 + entry) is set (page at +2696).
    if (const int32_t jump = NsmbwMenuMouseTakeJump(7); jump >= 0 && jump <= 4) {
        const uint32_t page = MemoryInline::FlatRead32((r30 + 2696));
        if (jump == 0 || MemoryInline::FlatRead32((r30 + 468 + 32 * (page * 5 + uint32_t(jump)))) != 0) ctx->gpr[3] = static_cast<uint32_t>(jump);
    }
    r0 = ctx->gpr[0];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    cr = ctx->cr;
    r0 = MemoryInline::FlatRead32((r30 + 2704));
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r3), static_cast<int32_t>(r0));
}

loc_807969FC:
{
    if (((cr & 0x20000000u) != 0)) {
        goto loc_80796A48;
    }
}

loc_80796A00:
{
    MemoryInline::FlatWrite32((r30 + 2704), r3);
    r3 = NSMBW_VA_PAIR(0x80430000u, -22680);
    r4 = 120;
    r5 = 1;
    r3 = MemoryInline::FlatRead32((r3 + -22680));
    ctx->lr = NSMBW_VA(0x80796A18u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[12] = r12;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    ctx->ctr = ctr;
    InvokeDirectCpu<NSMBW_VA(0x801954C0u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r6 = ctx->gpr[6];
    r12 = ctx->gpr[12];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    r3 = NSMBW_VA_PAIR(0x80430000u, -23128);
    r4 = 0;
    r3 = MemoryInline::FlatRead32((r3 + -23128));
    ctx->lr = NSMBW_VA(0x80796A28u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    ctx->ctr = ctr;
    InvokeDirectCpu<NSMBW_VA(0x8010C890u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r6 = ctx->gpr[6];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    r0 = 0;
    MemoryInline::FlatWrite8((r30 + 2689), static_cast<uint8_t>(r0));
    r3 = (r30 + 116);
    r4 = (r31 + 1128);
    r12 = MemoryInline::FlatRead32((r30 + 116));
    r12 = MemoryInline::FlatRead32((r12 + 24));
    ctr = r12;
    ctx->lr = NSMBW_VA(0x80796A48u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[12] = r12;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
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
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
}

loc_80796A48:
{
    r0 = MemoryInline::FlatRead32((r1 + 20));
    r31 = MemoryInline::FlatRead32((r1 + 12));
    r30 = MemoryInline::FlatRead32((r1 + 8));
    ctx->lr = r0;
    r1 = (r1 + 16);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[12] = r12;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    ctx->ctr = ctr;
    return;
}

}

// RECOMP_GUEST_ABI gpr_read=0xFFFFFFFF gpr_write=0xFFFFFFFF gpr_return=0x00000018 fpr_read=0xFFFFFFFF fpr_write=0xFFFFFFFF fpr_return=0x00000002 cr_read=0xFF cr_write=0xFF xer_read=1 xer_write=1 fence=1
// RECOMP_REGISTRATION base 0x807968C0 func_807968C0 preserves=true fpr_mask=0x00000000

PPC_NATIVE_OVERRIDE_VOID(807968C0, NsmbwHintListKeyRepeat_807968C0, (CpuContext* ctx), (ctx));
