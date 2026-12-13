// dSelectCursor_c::SetPane (0x8010C900), structural copy of build/nsmbw/functions/func_8010C900.cpp
// with one EDIT line: it records the pane each cursor slot is put on (mouse in the game's menus,
// docs/futureplans.md 7f step (b), 2026-12-02). The cursor itself copies only the pane's name, size
// and matrix; runtime/src/product/nsmbw_menu_mouse.cpp needs the pane to find its layout root and the
// menu's other buttons. Every menu sets its cursor through this function (d_SelectCursor.hpp).
#include "nsmbw_va.h"  // NSMBW_VA / NSMBW_FUNC: guest addresses are PAL rev 1, mapped per version
#include <cstdint>
#include "hle_stubs.h"
#include "ppc_runtime.h"
#include "abi_bridge.h"
#include "memory.h"
#include "recomp_mod_loader.h"

namespace {
constexpr uint32_t kSlots = 5; // dSelectCursor_c::LAYOUT_COUNT
uint32_t g_slotPane[kSlots] = {};
} // namespace

// The pane cursor slot `slot` was last put on (0 if never). The pane may since have been deleted
// with its menu: the caller checks it against the slot's copied name.
extern "C" uint32_t NsmbwSelectCursorSlotPane(uint32_t slot) { return slot < kSlots ? g_slotPane[slot] : 0; }

extern "C" void NsmbwSelectCursorSetPane_8010C900(CpuContext* MKW_RESTRICT ctx)
{
    uint32_t cr0_0 = 0;
    uint32_t r5_rot_0 = 0;
    uint32_t r5_rot_1 = 0;
    uint8_t* guest_range_0 = nullptr;
    uint8_t* guest_range_1 = nullptr;
    uint8_t* guest_range_2 = nullptr;

    uint32_t r0 = ctx->gpr[0];
    uint32_t r1 = ctx->gpr[1];
    uint32_t r2 = ctx->gpr[2];
    uint32_t r3 = ctx->gpr[3];
    uint32_t r4 = ctx->gpr[4];
    uint32_t r5 = ctx->gpr[5];
    uint32_t r6 = ctx->gpr[6];
    uint32_t r7 = ctx->gpr[7];
    uint32_t r8 = ctx->gpr[8];
    uint32_t r9 = ctx->gpr[9];
    uint32_t r10 = ctx->gpr[10];
    uint32_t r11 = ctx->gpr[11];
    uint32_t r12 = ctx->gpr[12];
    uint32_t r26 = ctx->gpr[26];
    uint32_t r27 = ctx->gpr[27];
    uint32_t r28 = ctx->gpr[28];
    uint32_t r29 = ctx->gpr[29];
    uint32_t r30 = ctx->gpr[30];
    uint32_t r31 = ctx->gpr[31];
    PPC_FPR f0 = ctx->fpr[0];
    PPC_FPR f1 = ctx->fpr[1];
    PPC_FPR f2 = ctx->fpr[2];
    uint32_t cr = ctx->cr;
    uint32_t xer = ctx->xer;

    goto loc_8010C900;

loc_8010C900:
{
    // EDIT: remember which pane this cursor slot is on (r4 = pane, r5 = slot), for the mouse.
    if (r5 < kSlots) g_slotPane[r5] = r4;
    guest_range_2 = MemoryInline::ResolveRangeHost((r1 + -80), 0, 88u, false, true);
    MemoryInline::WriteResolved32(guest_range_2, 0u, (r1 + -80), r1);
    r1 = (r1 + -80);
    r0 = ctx->lr;
    MemoryInline::WriteResolved32(guest_range_2, 84u, (r1 + 84), r0);
    r11 = (r1 + 80);
    // inline leaf 0x802DD060 (7 guest instruction(s))
    if (!MemoryInline::WriteResolvedPair32(guest_range_2, 56u, ((static_cast<uint64_t>(static_cast<uint32_t>(r26)) << 32) | static_cast<uint32_t>(r27)))) {
        MemoryInline::WriteResolved32(guest_range_2, 56u, (r11 + -24), r26);
        MemoryInline::WriteResolved32(guest_range_2, 60u, (r11 + -20), r27);
    }
    if (!MemoryInline::WriteResolvedPair32(guest_range_2, 64u, ((static_cast<uint64_t>(static_cast<uint32_t>(r28)) << 32) | static_cast<uint32_t>(r29)))) {
        MemoryInline::WriteResolved32(guest_range_2, 64u, (r11 + -16), r28);
        MemoryInline::WriteResolved32(guest_range_2, 68u, (r11 + -12), r29);
    }
    if (!MemoryInline::WriteResolvedPair32(guest_range_2, 72u, ((static_cast<uint64_t>(static_cast<uint32_t>(r30)) << 32) | static_cast<uint32_t>(r31)))) {
        MemoryInline::WriteResolved32(guest_range_2, 72u, (r11 + -8), r30);
        MemoryInline::WriteResolved32(guest_range_2, 76u, (r11 + -4), r31);
    }
    // end of inlined leaf 0x802DD060
    r26 = (r5 * 612);
    r30 = r3;
    r31 = r4;
    r0 = 1;
    r3 = (r3 + r26);
    r27 = r6;
    MemoryInline::FlatWrite8((r3 + 772), static_cast<uint8_t>(r0));
    r3 = (r3 + 773);
    r4 = (r4 + 188);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[7] = r7;
    ctx->gpr[8] = r8;
    ctx->cr = cr;
    InvokeDirectCpu<NSMBW_VA(0x802E1C28u)>(ctx);
    r0 = ctx->gpr[0];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r6 = ctx->gpr[6];
    r7 = ctx->gpr[7];
    r8 = ctx->gpr[8];
    cr = ctx->cr;
    xer = ctx->xer;
    r3 = (r30 + r26);
    guest_range_0 = MemoryInline::ResolveRangeHost((r31 + 76), 0, 111u, true, false);
    f0.d = MemoryInline::ReadResolvedFloat32(guest_range_0, 0u, (r31 + 76));
    guest_range_1 = MemoryInline::ResolveRangeHost((r3 + 336), 0, 597u, false, true);
    MemoryInline::WriteResolvedFloat32(guest_range_1, 540u, (r3 + 876), f0.d);
    r4 = 1431633920;
    r6 = (r4 + 21846);
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r27), static_cast<int32_t>(0));
}

loc_8010C954:
{
    f1.d = MemoryInline::ReadResolvedFloat32(guest_range_0, 4u, (r31 + 80));
    r4 = 255;
    MemoryInline::WriteResolvedFloat32(guest_range_1, 544u, (r3 + 880), f1.d);
    r0 = 0;
    f0.d = MemoryInline::FlatReadFloat32((r2 + -NSMBW_SDA2(23928)));
    r5 = MemoryInline::ReadResolved32(guest_range_0, 68u, (r31 + 144));
    MemoryInline::FlatWriteRam32((r1 + 20), r5);
    {
        const auto resolved_pair = MemoryInline::ReadResolvedPair32(guest_range_0, 56u);
        if (resolved_pair.valid) {
            r8 = resolved_pair.first;
            r26 = resolved_pair.second;
        } else {
            r8 = MemoryInline::ReadResolved32(guest_range_0, 56u, (r31 + 132));
            r26 = MemoryInline::ReadResolved32(guest_range_0, 60u, (r31 + 136));
        }
    }
    r27 = MemoryInline::ReadResolved32(guest_range_0, 64u, (r31 + 140));
    {
        const auto resolved_pair = MemoryInline::ReadResolvedPair32(guest_range_0, 72u);
        if (resolved_pair.valid) {
            r28 = resolved_pair.first;
            r7 = resolved_pair.second;
        } else {
            r28 = MemoryInline::ReadResolved32(guest_range_0, 72u, (r31 + 148));
            r7 = MemoryInline::ReadResolved32(guest_range_0, 76u, (r31 + 152));
        }
    }
    {
        const auto resolved_pair = MemoryInline::ReadResolvedPair32(guest_range_0, 80u);
        if (resolved_pair.valid) {
            r29 = resolved_pair.first;
            r5 = resolved_pair.second;
        } else {
            r29 = MemoryInline::ReadResolved32(guest_range_0, 80u, (r31 + 156));
            r5 = MemoryInline::ReadResolved32(guest_range_0, 84u, (r31 + 160));
        }
    }
    {
        const auto resolved_pair = MemoryInline::ReadResolvedPair32(guest_range_0, 88u);
        if (resolved_pair.valid) {
            r12 = resolved_pair.first;
            r11 = resolved_pair.second;
        } else {
            r12 = MemoryInline::ReadResolved32(guest_range_0, 88u, (r31 + 164));
            r11 = MemoryInline::ReadResolved32(guest_range_0, 92u, (r31 + 168));
        }
    }
    {
        const auto resolved_pair = MemoryInline::ReadResolvedPair32(guest_range_0, 96u);
        if (resolved_pair.valid) {
            r10 = resolved_pair.first;
            r9 = resolved_pair.second;
        } else {
            r10 = MemoryInline::ReadResolved32(guest_range_0, 96u, (r31 + 172));
            r9 = MemoryInline::ReadResolved32(guest_range_0, 100u, (r31 + 176));
        }
    }
    MemoryInline::FlatWriteRam32((r1 + 36), r5);
    f1.d = MemoryInline::FlatReadFloat32((r1 + 20));
    MemoryInline::WriteResolvedFloat32(guest_range_1, 564u, (r3 + 900), f1.d);
    f2.d = MemoryInline::FlatReadFloat32((r1 + 36));
    MemoryInline::FlatWriteRam32((r1 + 8), r8);
    MemoryInline::WriteResolvedFloat32(guest_range_1, 568u, (r3 + 904), f2.d);
    f1.d = MemoryInline::FlatReadFloat32((r1 + 8));
    MemoryInline::FlatWriteRam32((r1 + 28), r7);
    MemoryInline::WriteResolvedFloat32(guest_range_1, 556u, (r3 + 892), f1.d);
    f1.d = MemoryInline::FlatReadFloat32((r1 + 28));
    MemoryInline::WriteResolvedFloat32(guest_range_1, 560u, (r3 + 896), f1.d);
    r8 = MemoryInline::ReadResolved8(guest_range_0, 110u, (r31 + 186));
    MemoryInline::FlatWriteRam32((r1 + 12), r26);
    r7 = (static_cast<int32_t>((static_cast<int64_t>(static_cast<int32_t>(r6)) * static_cast<int64_t>(static_cast<int32_t>(r8))) >> 32));
    MemoryInline::FlatWriteRam32((r1 + 16), r27);
    MemoryInline::FlatWriteRam32((r1 + 24), r28);
    r5_rot_0 = PpcRotl32Inline(static_cast<uint32_t>(r7), static_cast<uint32_t>(1));
    r5 = (r5_rot_0 & 1);
    MemoryInline::FlatWriteRam32((r1 + 32), r29);
    r5 = (r7 + r5);
    r5 = (r5 * 3);
    MemoryInline::FlatWriteRam32((r1 + 40), r12);
    MemoryInline::FlatWriteRam32((r1 + 44), r11);
    r5 = (r8 - r5);
    MemoryInline::WriteResolved8(guest_range_1, 588u, (r3 + 924), static_cast<uint8_t>(r5));
    r5 = MemoryInline::ReadResolved8(guest_range_0, 110u, (r31 + 186));
    MemoryInline::FlatWriteRam32((r1 + 48), r10);
    r6 = (static_cast<int32_t>((static_cast<int64_t>(static_cast<int32_t>(r6)) * static_cast<int64_t>(static_cast<int32_t>(r5))) >> 32));
    MemoryInline::FlatWriteRam32((r1 + 52), r9);
    r5_rot_1 = PpcRotl32Inline(static_cast<uint32_t>(r6), static_cast<uint32_t>(1));
    r5 = (r5_rot_1 & 1);
    r5 = (r6 + r5);
    MemoryInline::WriteResolved8(guest_range_1, 589u, (r3 + 925), static_cast<uint8_t>(r5));
    if (!MemoryInline::WriteResolvedPair32(guest_range_1, 548u, ((static_cast<uint64_t>(PpcBitCastToU32Inline(static_cast<float>(f0.d))) << 32) | PpcBitCastToU32Inline(static_cast<float>(f0.d))))) {
        MemoryInline::WriteResolvedFloat32(guest_range_1, 548u, (r3 + 884), f0.d);
        MemoryInline::WriteResolvedFloat32(guest_range_1, 552u, (r3 + 888), f0.d);
    }
    if (!MemoryInline::WriteResolvedPair32(guest_range_1, 576u, ((static_cast<uint64_t>(PpcBitCastToU32Inline(static_cast<float>(f0.d))) << 32) | PpcBitCastToU32Inline(static_cast<float>(f0.d))))) {
        MemoryInline::WriteResolvedFloat32(guest_range_1, 576u, (r3 + 912), f0.d);
        MemoryInline::WriteResolvedFloat32(guest_range_1, 580u, (r3 + 916), f0.d);
    }
    MemoryInline::WriteResolvedFloat32(guest_range_1, 584u, (r3 + 920), f0.d);
    MemoryInline::WriteResolved32(guest_range_1, 592u, (r3 + 928), r4);
    MemoryInline::WriteResolved8(guest_range_1, 596u, (r3 + 932), static_cast<uint8_t>(r0));
    if (((cr & 0x20000000u) != 0)) {
        goto loc_8010CA44;
    }
}

loc_8010CA38:
{
    r0 = 152;
    MemoryInline::WriteResolved8(guest_range_1, 0u, (r3 + 336), static_cast<uint8_t>(r0));
    goto loc_8010CA98;
}

loc_8010CA44:
{
    r0 = 147;
    r3 = 14;
}

loc_8010CA58:
{
    MemoryInline::FlatWrite8((r30 + 336), static_cast<uint8_t>(r0));
}

loc_8010CA68:
{
    MemoryInline::FlatWrite8((r30 + 948), static_cast<uint8_t>(r0));
}

loc_8010CA78:
{
    MemoryInline::FlatWrite8((r30 + 1560), static_cast<uint8_t>(r0));
}

loc_8010CA88:
{
    MemoryInline::FlatWrite8((r30 + 2172), static_cast<uint8_t>(r0));
    MemoryInline::FlatWrite8((r30 + 2784), static_cast<uint8_t>(r3));
}

loc_8010CA98:
{
    r11 = (r1 + 80);
    // inline leaf 0x802DD0AC (7 guest instruction(s))
    r26 = MemoryInline::FlatRead32((r11 + -24));
    r27 = MemoryInline::FlatRead32((r11 + -20));
    r28 = MemoryInline::FlatRead32((r11 + -16));
    r29 = MemoryInline::FlatRead32((r11 + -12));
    r30 = MemoryInline::FlatRead32((r11 + -8));
    r31 = MemoryInline::FlatRead32((r11 + -4));
    // end of inlined leaf 0x802DD0AC
    r0 = MemoryInline::FlatRead32((r1 + 84));
    ctx->lr = r0;
    r1 = (r1 + 80);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[7] = r7;
    ctx->gpr[8] = r8;
    ctx->gpr[9] = r9;
    ctx->gpr[10] = r10;
    ctx->gpr[11] = r11;
    ctx->gpr[12] = r12;
    ctx->gpr[26] = r26;
    ctx->gpr[27] = r27;
    ctx->gpr[28] = r28;
    ctx->gpr[29] = r29;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->fpr[0] = f0;
    ctx->fpr[1] = f1;
    ctx->fpr[2] = f2;
    ctx->cr = cr;
    return;
}

}

// RECOMP_GUEST_ABI gpr_read=0xFC0001FE gpr_write=0xFC001FFB gpr_return=0x00000018 fpr_read=0x00000000 fpr_write=0x00000007 fpr_return=0x00000002 cr_read=0x01 cr_write=0x01 xer_read=1 xer_write=1 fence=0
// RECOMP_REGISTRATION base 0x8010C900 func_8010C900 preserves=true fpr_mask=0x00000000

PPC_NATIVE_OVERRIDE_VOID(8010C900, NsmbwSelectCursorSetPane_8010C900, (CpuContext* ctx), (ctx));
