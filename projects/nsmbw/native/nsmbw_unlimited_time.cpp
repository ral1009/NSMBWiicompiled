// Option: "Unlimited time" (F10 > Gameplay, developer request 2026-12-02). The course clock stays at
// its start value: no hurry-up, no time-up.
//
// 0x800E3A20 is the course clock's per-frame function (dStageTimer_c, unnamed in NSMBW-Decomp; the
// class has only m_instance 0x8042A350 and mTimeValue at +4, d_stage_timer.hpp). Found 2026-12-02 by
// watching mTimeValue (NSMBW_WATCH_WRITE on the object at 0x80D25A74 + 4 in 1-1): it fell by 0x5C a
// frame, and this is the only function that subtracts 92 from it. Read so far (not every branch):
//   early checks on r13-21632 / r13-21633, the course number (m_startGameInfo+13 against 40 and
//   35) and a virtual query on r13-21088 (not identified)
//   no countdown while the game-stop word (r13-22360) is set, while the "clock stopped" byte (+12)
//   is set (daPyMng_c::mStopTimerInfo is copied into it), or once mTimeValue (+4) is 0
//   mTimeValue -= 92 (12 fraction bits: one displayed unit is 4096 / 92, about 44.5 frames)
//   if it went below 0: set it to 0 and run the time-up check (inlined 0x800E3B50)
//   then checks on the flags at +10 / +11 (the hurry-up, by their place; not confirmed)
// With the option on, only the subtraction becomes "keep the value": the store, the hurry-up checks
// and everything else still run, and since the value never goes below 0, time-up never starts. The
// goal tally still pays out the (frozen) clock as usual.
//
// Structural copy of build/nsmbw-d_basesNP/functions/func_800E3A20.cpp (2026-12-02): only the line
// marked EDIT differs, and with the option off it does exactly what the original does. Reached only
// through the timer's vtable, so no caller can have inlined it.
#include "nsmbw_va.h"  // NSMBW_VA / NSMBW_FUNC: guest addresses are PAL rev 1, mapped per version
#include <cstdint>
#include "hle_stubs.h"
#include "ppc_runtime.h"
#include "abi_bridge.h"
#include "memory.h"
#include "recomp_mod_loader.h"

// Forward-declared instead of #include "settings_overlay.h" (SDL3 headers; see nsmbw_power_up_freeze.cpp).
namespace settings_overlay::settings {
bool UnlimitedTime() noexcept;
}

extern "C" void NsmbwStageTimerExecute_800E3A20(CpuContext* MKW_RESTRICT ctx)
{
    const bool unlimited = settings_overlay::settings::UnlimitedTime();
    uint32_t cr0_0 = 0;
    uint32_t r0_rot_0 = 0;
    uint32_t r0_rot_1 = 0;
    uint32_t r0_rot_2 = 0;

    uint32_t r0 = ctx->gpr[0];
    uint32_t r1 = ctx->gpr[1];
    uint32_t r3 = ctx->gpr[3];
    uint32_t r4 = ctx->gpr[4];
    uint32_t r12 = ctx->gpr[12];
    uint32_t r13 = ctx->gpr[13];
    uint32_t r31 = ctx->gpr[31];
    uint32_t cr = ctx->cr;
    uint32_t ctr = ctx->ctr;
    uint32_t xer = ctx->xer;

    goto loc_800E3A20;

loc_800E3A20:
{
    MemoryInline::FlatWriteRam32((r1 + -16), r1);
    r1 = (r1 + -16);
    r0 = ctx->lr;
    MemoryInline::FlatWriteRam32((r1 + 20), r0);
    MemoryInline::FlatWriteRam32((r1 + 12), r31);
    r31 = r3;
    r0 = MemoryInline::FlatRead32((r13 + -NSMBW_SDA13(21632)));
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r0), static_cast<int32_t>(0));
}

loc_800E3A3C:
{
    if (((cr & 0x20000000u) == 0)) {
        goto loc_800E3B38;
    }
}

loc_800E3A40:
{
    r3 = NSMBW_VA_PAIR(0x80310000u, 24208);
    r3 = (r3 + 24208);
    r3 = MemoryInline::FlatRead8((r3 + 13));
    SetCRResident(cr, xer, 0, static_cast<uint32_t>(r3), static_cast<uint32_t>(40));
}

loc_800E3A50:
{
    if (((cr & 0x20000000u) != 0)) {
        goto loc_800E3B38;
    }
}

loc_800E3A54:
{
    r0 = MemoryInline::FlatRead8((r13 + -NSMBW_SDA13(21633)));
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r0), static_cast<int32_t>(0));
}

loc_800E3A5C:
{
    if (((cr & 0x20000000u) == 0)) {
        goto loc_800E3B38;
    }
}

loc_800E3A60:
{
    SetCRResident(cr, xer, 0, static_cast<uint32_t>(r3), static_cast<uint32_t>(35));
}

loc_800E3A64:
{
    if (((cr & 0x20000000u) == 0)) {
        goto loc_800E3A6C;
    }
}

loc_800E3A68:
{
    goto loc_800E3B38;
}

loc_800E3A6C:
{
    r3 = MemoryInline::FlatRead32((r13 + -NSMBW_SDA13(21088)));
    r12 = MemoryInline::FlatRead32(r3);
    r12 = MemoryInline::FlatRead32((r12 + 16));
    ctr = r12;
    ctx->lr = NSMBW_VA(0x800E3A80u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[12] = r12;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    ctx->ctr = ctr;
    ctx->xer = xer;
    InvokeIndirectCpu(ctr, ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r12 = ctx->gpr[12];
    r13 = ctx->gpr[13];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
    r0 = (r3 + -1);
    r0 = PPC_CntlzwInline(static_cast<uint32_t>(r0));
    r0_rot_1 = PpcRotl32Inline(static_cast<uint32_t>(r0), static_cast<uint32_t>(27));
    r0 = (r0_rot_1 & 134217727);
}

loc_800E3A8C:
{
    if ((static_cast<int32_t>(r0) == static_cast<int32_t>(0))) {
        goto loc_800E3B18;
    }
}

loc_800E3A90:
{
    r3 = -1;
    // inline leaf 0x800B3B50 (3 guest instruction(s))
    r0 = MemoryInline::FlatRead32((r13 + -NSMBW_SDA13(22360)));
    r3 = (r0 & r3);
    // end of inlined leaf 0x800B3B50
}

loc_800E3A9C:
{
    if ((static_cast<int32_t>(r3) != static_cast<int32_t>(0))) {
        goto loc_800E3B18;
    }
}

loc_800E3AA0:
{
    r0 = MemoryInline::FlatRead8((r31 + 12));
}

loc_800E3AA8:
{
    if ((static_cast<int32_t>(r0) != static_cast<int32_t>(0))) {
        goto loc_800E3B18;
    }
}

loc_800E3AAC:
{
    r3 = MemoryInline::FlatRead32((r31 + 4));
}

loc_800E3AB4:
{
    if ((static_cast<int32_t>(r3) == static_cast<int32_t>(0))) {
        goto loc_800E3B18;
    }
}

loc_800E3AB8:
{
    r0 = unlimited ? r3 : (r3 + -92); // EDIT: was (r3 + -92), one frame off the clock
    {
        const uint64_t ppcCarryWide = static_cast<uint64_t>(static_cast<uint32_t>(r3)) + static_cast<uint64_t>(static_cast<uint32_t>(-92)) + (static_cast<uint64_t>(static_cast<uint32_t>(0)) & 1u);
        xer = (xer & 0xDFFFFFFFu) | (static_cast<uint32_t>((ppcCarryWide >> 32) & 1u) << 29);
    }
}

loc_800E3ABC:
{
    MemoryInline::FlatWrite32((r31 + 4), r0);
    if ((static_cast<int32_t>(r0) >= static_cast<int32_t>(0))) {
        goto loc_800E3AD4;
    }
}

loc_800E3AC4:
{
    r0 = 0;
    MemoryInline::FlatWrite32((r31 + 4), r0);
    r3 = r31;
    // inline leaf 0x800E3B50 (17 guest instruction(s))
}

loc_inl1_0x800E3B50:
{
    r4 = MemoryInline::FlatRead32((r13 + -NSMBW_SDA13(22872)));
    r0 = MemoryInline::FlatRead8((r4 + 3018));
}

loc_inl1_0x800E3B5C:
{
    if ((static_cast<int32_t>(r0) != static_cast<int32_t>(0))) {
        goto loc_inl1_return;
    }
}

loc_inl1_0x800E3B60:
{
    r3 = MemoryInline::FlatRead32((r3 + 4));
    r4 = MemoryInline::FlatRead32((r13 + -NSMBW_SDA13(21720)));
    r0 = (r3 + 4095);
    {
        const uint32_t ppcCarryValue = static_cast<uint32_t>(r0);
        const uint32_t ppcCarryShift = static_cast<uint32_t>(12) & 0x3Fu;
        const bool ppcCarryNegative = (ppcCarryValue & NSMBW_VA(0x80000000u)) != 0;
        const uint32_t ppcCarry = ppcCarryShift == 0 ? 0u : (ppcCarryShift >= 32 ? (ppcCarryNegative && ppcCarryValue != 0 ? 1u : 0u) : (ppcCarryNegative && (ppcCarryValue & ((1u << ppcCarryShift) - 1u)) != 0 ? 1u : 0u));
        xer = (xer & 0xDFFFFFFFu) | (ppcCarry << 29);
    }
    r0 = (static_cast<int32_t>(r0) >> 12);
    r0 = (static_cast<int32_t>(static_cast<int16_t>(r0)));
    if ((static_cast<int32_t>(r0) > static_cast<int32_t>(0))) {
        goto loc_inl1_return;
    }
}

loc_inl1_0x800E3B78:
{
    r3 = MemoryInline::FlatRead32((r4 + 4580));
    r0 = MemoryInline::FlatRead8((r3 + 890));
}

loc_inl1_0x800E3B84:
{
    if ((static_cast<int32_t>(r0) != static_cast<int32_t>(0))) {
        goto loc_inl1_return;
    }
}

loc_inl1_0x800E3B88:
{
    r0 = 1;
    MemoryInline::FlatWrite8((r3 + 889), static_cast<uint8_t>(r0));
    goto loc_inl1_cont_800E3B50;
}

loc_inl1_return:
{
}

loc_inl1_cont_800E3B50:
{
    // end of inlined leaf 0x800E3B50
}

loc_800E3AD4:
{
    r0 = MemoryInline::FlatRead8((r31 + 10));
}

loc_800E3ADC:
{
    if ((static_cast<int32_t>(r0) != static_cast<int32_t>(0))) {
        goto loc_800E3B18;
    }
}

loc_800E3AE0:
{
    r3 = MemoryInline::FlatRead32((r31 + 4));
    r0 = (r3 + 4095);
    {
        const uint32_t ppcCarryValue = static_cast<uint32_t>(r0);
        const uint32_t ppcCarryShift = static_cast<uint32_t>(12) & 0x3Fu;
        const bool ppcCarryNegative = (ppcCarryValue & NSMBW_VA(0x80000000u)) != 0;
        const uint32_t ppcCarry = ppcCarryShift == 0 ? 0u : (ppcCarryShift >= 32 ? (ppcCarryNegative && ppcCarryValue != 0 ? 1u : 0u) : (ppcCarryNegative && (ppcCarryValue & ((1u << ppcCarryShift) - 1u)) != 0 ? 1u : 0u));
        xer = (xer & 0xDFFFFFFFu) | (ppcCarry << 29);
    }
    r0 = (static_cast<int32_t>(r0) >> 12);
    r0 = (static_cast<int32_t>(static_cast<int16_t>(r0)));
}

loc_800E3AF4:
{
    if ((static_cast<int32_t>(r0) > static_cast<int32_t>(100))) {
        goto loc_800E3B18;
    }
}

loc_800E3AF8:
{
    r0 = MemoryInline::FlatRead8((r31 + 11));
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r0), static_cast<int32_t>(0));
}

loc_800E3B00:
{
    if (((cr & 0x20000000u) == 0)) {
        goto loc_800E3B18;
    }
}

loc_800E3B04:
{
    r0 = 1;
    MemoryInline::FlatWrite8((r31 + 11), static_cast<uint8_t>(r0));
    r4 = 16;
    r3 = MemoryInline::FlatRead32((r13 + -NSMBW_SDA13(20984)));
    ctx->lr = NSMBW_VA(0x800E3B18u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[12] = r12;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    ctx->ctr = ctr;
    ctx->xer = xer;
    InvokeDirectCpu<NSMBW_VA(0x8019BD90u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r12 = ctx->gpr[12];
    r13 = ctx->gpr[13];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
}

loc_800E3B18:
{
    // inline leaf 0x80101A70 (10 guest instruction(s))
}

loc_inl2_0x80101A70:
{
    r3 = MemoryInline::FlatRead32((r13 + -NSMBW_SDA13(21720)));
}

loc_inl2_0x80101A78:
{
    if ((static_cast<int32_t>(r3) != static_cast<int32_t>(0))) {
        goto loc_inl2_0x80101A84;
    }
}

loc_inl2_0x80101A7C:
{
    r3 = 0;
    goto loc_inl2_cont_80101A70;
}

loc_inl2_0x80101A84:
{
    r3 = MemoryInline::FlatRead32((r3 + 4564));
}

loc_inl2_0x80101A8C:
{
    if ((static_cast<int32_t>(r3) != static_cast<int32_t>(0))) {
        goto loc_inl2_return;
    }
}

loc_inl2_0x80101A90:
{
    r3 = 0;
    goto loc_inl2_cont_80101A70;
}

loc_inl2_return:
{
}

loc_inl2_cont_80101A70:
{
    // end of inlined leaf 0x80101A70
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r3), static_cast<int32_t>(0));
}

loc_800E3B20:
{
    if (((cr & 0x20000000u) != 0)) {
        goto loc_800E3B38;
    }
}

loc_800E3B24:
{
    r4 = MemoryInline::FlatRead32((r31 + 4));
    r0 = (r4 + 4095);
    {
        const uint32_t ppcCarryValue = static_cast<uint32_t>(r0);
        const uint32_t ppcCarryShift = static_cast<uint32_t>(12) & 0x3Fu;
        const bool ppcCarryNegative = (ppcCarryValue & NSMBW_VA(0x80000000u)) != 0;
        const uint32_t ppcCarry = ppcCarryShift == 0 ? 0u : (ppcCarryShift >= 32 ? (ppcCarryNegative && ppcCarryValue != 0 ? 1u : 0u) : (ppcCarryNegative && (ppcCarryValue & ((1u << ppcCarryShift) - 1u)) != 0 ? 1u : 0u));
        xer = (xer & 0xDFFFFFFFu) | (ppcCarry << 29);
    }
    r0 = (static_cast<int32_t>(r0) >> 12);
    r4 = (static_cast<int32_t>(static_cast<int16_t>(r0)));
    ctx->lr = NSMBW_VA(0x800E3B38u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[12] = r12;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    ctx->ctr = ctr;
    ctx->xer = xer;
    InvokeDirectCpu<NSMBW_VA(0x80159C00u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r12 = ctx->gpr[12];
    r13 = ctx->gpr[13];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    ctr = ctx->ctr;
    xer = ctx->xer;
}

loc_800E3B38:
{
    r0 = MemoryInline::FlatRead32((r1 + 20));
    r31 = MemoryInline::FlatRead32((r1 + 12));
    ctx->lr = r0;
    r1 = (r1 + 16);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[12] = r12;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    ctx->ctr = ctr;
    ctx->xer = xer;
    return;
}

}

PPC_NATIVE_OVERRIDE_VOID(800E3A20, NsmbwStageTimerExecute_800E3A20, (CpuContext* ctx), (ctx));
