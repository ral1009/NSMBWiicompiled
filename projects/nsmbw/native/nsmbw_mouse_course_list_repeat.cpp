// Free Mode / Coin Battle course list, key repeat (0x8079B1C0, d_basesNP; dMultiCourseSelect_c,
// profile 701): structural copy of build/nsmbw-d_basesNP/functions/func_8079B1C0.cpp with one EDIT:
// the mouse jumps straight to a course card (2026-12-19, docs/futureplans.md 7f). 0x807994A0 turns
// the held direction into the next index (0-4 top row, 5-9 bottom; at a row's edge it turns the page,
// +1280); when the result differs from the current index (+1268) the old one goes to +1272 and the
// change (or page-turn) state follows. The EDIT replaces that result with the mouse's target.
// The key wait, 0x8079AF70, has the same code (nsmbw_mouse_course_list.cpp).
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

extern "C" void NsmbwCourseListKeyRepeat_8079B1C0(CpuContext* MKW_RESTRICT ctx)
{
    uint32_t cr0_0 = 0;
    uint32_t r0_rot_0 = 0;
    uint32_t r0_rot_1 = 0;
    uint32_t r0_rot_2 = 0;
    uint32_t r0_rot_3 = 0;

    uint32_t r0 = ctx->gpr[0];
    uint32_t r1 = ctx->gpr[1];
    uint32_t r3 = ctx->gpr[3];
    uint32_t r4 = ctx->gpr[4];
    uint32_t r5 = ctx->gpr[5];
    uint32_t r12 = ctx->gpr[12];
    uint32_t r29 = ctx->gpr[29];
    uint32_t r30 = ctx->gpr[30];
    uint32_t r31 = ctx->gpr[31];
    uint32_t cr = ctx->cr;
    uint32_t ctr = ctx->ctr;
    uint32_t xer = ctx->xer;

    goto loc_8079B1C0;

loc_8079B1C0:
{
    MemoryInline::FlatWriteRam32((r1 + -32), r1);
    r1 = (r1 + -32);
    r0 = ctx->lr;
    r4 = NSMBW_VA_PAIR(0x80430000u, -24016);
    MemoryInline::FlatWriteRam32((r1 + 36), r0);
    MemoryInline::FlatWriteRam32((r1 + 28), r31);
    r31 = NSMBW_VA_PAIR(0x80990000u, 13680);
    r31 = (r31 + 13680);
    MemoryInline::FlatWriteRam32((r1 + 24), r30);
    MemoryInline::FlatWriteRam32((r1 + 20), r29);
    r29 = r3;
    r3 = 0;
    r30 = MemoryInline::FlatRead32((r4 + -24016));
    ctx->lr = NSMBW_VA(0x8079B1F4u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[12] = r12;
    ctx->gpr[29] = r29;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    ctx->ctr = ctr;
    InvokeDirectCpu<NSMBW_VA(0x800B53F0u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r12 = ctx->gpr[12];
    r29 = ctx->gpr[29];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r3), static_cast<int32_t>(0));
}

loc_8079B1F8:
{
    if (((cr & 0x20000000u) == 0)) {
        goto loc_8079B21C;
    }
}

loc_8079B1FC:
{
    r3 = NSMBW_VA_PAIR(0x80430000u, -22716);
    r0 = MemoryInline::FlatRead32((r3 + -22716));
    r0_rot_1 = PpcRotl32Inline(static_cast<uint32_t>(r0), static_cast<uint32_t>(2));
    r0 = (r0_rot_1 & -4);
    r3 = (r30 + r0);
    r3 = MemoryInline::FlatRead32((r3 + 4));
    r0 = MemoryInline::FlatRead32((r3 + 28));
    r0 = (r0 & 16);
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r0), static_cast<int32_t>(0));
}

loc_8079B218:
{
    if (((cr & 0x20000000u) != 0)) {
        goto loc_8079B238;
    }
}

loc_8079B21C:
{
    r12 = MemoryInline::FlatRead32((r29 + 812));
    r3 = (r29 + 812);
    r4 = (r31 + 1136);
    r12 = MemoryInline::FlatRead32((r12 + 24));
    ctr = r12;
    ctx->lr = NSMBW_VA(0x8079B234u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[12] = r12;
    ctx->gpr[29] = r29;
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
    r12 = ctx->gpr[12];
    r29 = ctx->gpr[29];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    goto loc_8079B304;
}

loc_8079B238:
{
    r3 = MemoryInline::FlatRead32((r30 + 4));
    r0 = MemoryInline::FlatRead32((r29 + 1288));
    r5 = MemoryInline::FlatRead32((r3 + 20));
    r5 = (r5 & 15);
    SetCRResident(cr, xer, 0, static_cast<uint32_t>(r5), static_cast<uint32_t>(r0));
}

loc_8079B24C:
{
    if (((cr & 0x20000000u) != 0)) {
        goto loc_8079B26C;
    }
}

loc_8079B250:
{
    r12 = MemoryInline::FlatRead32((r29 + 812));
    r3 = (r29 + 812);
    r4 = (r31 + 368);
    r12 = MemoryInline::FlatRead32((r12 + 24));
    ctr = r12;
    ctx->lr = NSMBW_VA(0x8079B268u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[12] = r12;
    ctx->gpr[29] = r29;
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
    r12 = ctx->gpr[12];
    r29 = ctx->gpr[29];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    goto loc_8079B304;
}

loc_8079B26C:
{
    r3 = MemoryInline::FlatRead32((r29 + 1276));
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r3), static_cast<int32_t>(0));
}

loc_8079B274:
{
    if (((cr & 0x20000000u) != 0)) {
        goto loc_8079B284;
    }
}

loc_8079B278:
{
    r0 = (r3 + -1);
    MemoryInline::FlatWrite32((r29 + 1276), r0);
    goto loc_8079B304;
}

loc_8079B284:
{
    r30 = MemoryInline::FlatRead32((r29 + 1280));
    r3 = r29;
    r4 = MemoryInline::FlatRead32((r29 + 1268));
    ctx->lr = NSMBW_VA(0x8079B294u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    ctx->ctr = ctr;
    InvokeDirectCpu<NSMBW_VA(0x807994A0u)>(ctx);
    // EDIT: the mouse wants another card on this page: go straight there (nsmbw_menu_mouse.cpp). Only
    // when the game's own pick kept the page, and only for a card 0x807994A0 itself would move to
    // (one of its two panes at +584 / +588 shown).
    if (const int32_t jump = NsmbwMenuMouseTakeJump(6); jump >= 0 && jump <= 9 && MemoryInline::FlatRead32((r29 + 1280)) == r30) {
        if (const uint32_t card = MemoryInline::FlatRead32((r29 + 732 + 4 * uint32_t(jump))); card != 0) {
            const uint32_t a = MemoryInline::FlatRead32((card + 584)), b = MemoryInline::FlatRead32((card + 588));
            if (((MemoryInline::FlatRead8((a + 187)) | MemoryInline::FlatRead8((b + 187))) & 1) != 0) ctx->gpr[3] = static_cast<uint32_t>(jump);
        }
    }
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    r4 = MemoryInline::FlatRead32((r29 + 1268));
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r3), static_cast<int32_t>(r4));
}

loc_8079B29C:
{
    if (((cr & 0x20000000u) != 0)) {
        goto loc_8079B2EC;
    }
}

loc_8079B2A0:
{
    r0 = MemoryInline::FlatRead32((r29 + 1280));
    MemoryInline::FlatWrite32((r29 + 1272), r4);
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r30), static_cast<int32_t>(r0));
}

loc_8079B2AC:
{
    MemoryInline::FlatWrite32((r29 + 1268), r3);
    if (((cr & 0x20000000u) == 0)) {
        goto loc_8079B2D0;
    }
}

loc_8079B2B4:
{
    r12 = MemoryInline::FlatRead32((r29 + 812));
    r3 = (r29 + 812);
    r4 = (r31 + 304);
    r12 = MemoryInline::FlatRead32((r12 + 24));
    ctr = r12;
    ctx->lr = NSMBW_VA(0x8079B2CCu);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[12] = r12;
    ctx->gpr[29] = r29;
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
    r12 = ctx->gpr[12];
    r29 = ctx->gpr[29];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    goto loc_8079B304;
}

loc_8079B2D0:
{
    r12 = MemoryInline::FlatRead32((r29 + 812));
    r3 = (r29 + 812);
    r4 = (r31 + 816);
    r12 = MemoryInline::FlatRead32((r12 + 24));
    ctr = r12;
    ctx->lr = NSMBW_VA(0x8079B2E8u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[12] = r12;
    ctx->gpr[29] = r29;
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
    r12 = ctx->gpr[12];
    r29 = ctx->gpr[29];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    goto loc_8079B304;
}

loc_8079B2EC:
{
    r12 = MemoryInline::FlatRead32((r29 + 812));
    r3 = (r29 + 812);
    r4 = (r31 + 368);
    r12 = MemoryInline::FlatRead32((r12 + 24));
    ctr = r12;
    ctx->lr = NSMBW_VA(0x8079B304u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[12] = r12;
    ctx->gpr[29] = r29;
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
    r12 = ctx->gpr[12];
    r29 = ctx->gpr[29];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
}

loc_8079B304:
{
    r0 = MemoryInline::FlatRead32((r1 + 36));
    r31 = MemoryInline::FlatRead32((r1 + 28));
    r30 = MemoryInline::FlatRead32((r1 + 24));
    r29 = MemoryInline::FlatRead32((r1 + 20));
    ctx->lr = r0;
    r1 = (r1 + 32);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[12] = r12;
    ctx->gpr[29] = r29;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    ctx->ctr = ctr;
    return;
}

}

// RECOMP_GUEST_ABI gpr_read=0xFFFFFFFF gpr_write=0xFFFFFFFF gpr_return=0x00000018 fpr_read=0xFFFFFFFF fpr_write=0xFFFFFFFF fpr_return=0x00000002 cr_read=0xFF cr_write=0xFF xer_read=1 xer_write=1 fence=1
// RECOMP_REGISTRATION base 0x8079B1C0 func_8079B1C0 preserves=true fpr_mask=0x00000000

PPC_NATIVE_OVERRIDE_VOID(8079B1C0, NsmbwCourseListKeyRepeat_8079B1C0, (CpuContext* ctx), (ctx));
