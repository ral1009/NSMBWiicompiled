// Ultrawide: grow EGG::TextureBuffer's memory pool with the canvas width.
//
// dSys_c::create (0x800E49C0) calls EGG::TextureBuffer::initialize (0x802D3780) once at boot with a
// fixed pool of 2,752,512 bytes (0x2A0000) and a heap. Screen effects take their render-to-texture
// buffers out of that pool (0x802D39F0 pops one of 128 buffer objects, 0x802D38B0 carves the bytes
// out of the pool's free chunks). The pool is sized for the 16:9 canvas; at 21:9 the canvas is
// 1.3125x wider and so are screen-sized buffers (the crash asked for 420x228 where 16:9 asks for
// 320x228).
//
// What failed (World 2-2 at 21:9, 2026-11-29): 0x802D38B0 found no free chunk big enough and
// returned without linking the buffer anywhere. The effect drew from a buffer with no memory (the
// broken background) and its object never went back to the free list; after 128 such frames the
// list was empty and 0x802D39F0's virtual call through a null object jumped to guest address 0:
//   missing_target - guest address 0x0 was called ... (caller LR=0x802d3a50)
//
// Fix: scale the pool size by the canvas width factor (RunningAspect / 16:9, never below 1) before
// the original body runs. 16:9 and 4:3 keep the exact original size.
//
// Structural copy of build/nsmbw/functions/func_802D3780.cpp (2026-11-29); the only change is the
// line marked EDIT. It keeps every store the original makes (the pool globals at r13-18228..-18248).
#include "nsmbw_va.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include "hle_stubs.h"
#include "ppc_runtime.h"
#include "abi_bridge.h"
#include "memory.h"
#include "recomp_mod_loader.h"

// Canvas width / 16:9 width (1.3125 at 21:9); 1.0 for 16:9 and 4:3. Set by nsmbw_product.cpp when
// the window opens, which is before the game's entry point, so before dSys_c::create.
extern "C" float g_nsmbwAspectWidthFactor;

namespace {
uint32_t ScaledPoolSize(uint32_t size) {
    const double factor = g_nsmbwAspectWidthFactor;
    if (factor <= 1.001) return size;
    // Round up to the 32-byte alignment the pool's own allocations use (0x802D38B0: (n + 31) & ~31).
    const uint32_t scaled = (static_cast<uint32_t>(std::ceil(size * factor)) + 31u) & ~31u;
    std::fprintf(stderr, "[nsmbw] TextureBuffer pool %u -> %u bytes (width factor %.4f)\n", size, scaled, factor);
    return scaled;
}
} // namespace

extern "C" void NsmbwTextureBufferInitialize(CpuContext* MKW_RESTRICT ctx)
{
    uint32_t r0 = ctx->gpr[0];
    uint32_t r1 = ctx->gpr[1];
    uint32_t r3 = ctx->gpr[3];
    uint32_t r4 = ctx->gpr[4];
    uint32_t r5 = ctx->gpr[5];
    uint32_t r12 = ctx->gpr[12];
    uint32_t r13 = ctx->gpr[13];
    uint32_t r28 = ctx->gpr[28];
    uint32_t r29 = ctx->gpr[29];
    uint32_t r30 = ctx->gpr[30];
    uint32_t r31 = ctx->gpr[31];
    uint32_t cr = ctx->cr;
    uint32_t ctr = ctx->ctr;
    uint32_t xer = ctx->xer;

    r3 = ScaledPoolSize(r3); // EDIT: the pool size (first argument); the original uses it as given

loc_802D3780:
{
    MemoryInline::FlatWriteRam32((r1 + -32), r1);
    r1 = (r1 + -32);
    r0 = ctx->lr;
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r4), static_cast<int32_t>(0));
}
loc_802D378C:
{
    MemoryInline::FlatWriteRam32((r1 + 36), r0);
    MemoryInline::FlatWriteRam32((r1 + 28), r31);
    MemoryInline::FlatWriteRam32((r1 + 24), r30);
    MemoryInline::FlatWriteRam32((r1 + 20), r29);
    MemoryInline::FlatWriteRam32((r1 + 16), r28);
    r28 = r3;
    if (((cr & 0x20000000u) == 0)) {
        goto loc_802D37AC;
    }
}
{
    r4 = MemoryInline::FlatRead32((r13 + -NSMBW_SDA13(18576)));
}
loc_802D37AC:
{
    MemoryInline::FlatWrite32((r13 + -NSMBW_SDA13(18236)), r3);
    r3 = r28;
    r5 = 32;
    ctx->lr = NSMBW_VA(0x802D37BCu);
    ctx->gpr[0] = r0; ctx->gpr[1] = r1; ctx->gpr[3] = r3; ctx->gpr[4] = r4; ctx->gpr[5] = r5;
    ctx->gpr[12] = r12; ctx->gpr[28] = r28; ctx->gpr[29] = r29; ctx->gpr[30] = r30; ctx->gpr[31] = r31;
    ctx->cr = cr; ctx->ctr = ctr;
    InvokeDirectCpu<NSMBW_VA(0x802B93B0u)>(ctx);
    r0 = ctx->gpr[0]; r1 = ctx->gpr[1]; r3 = ctx->gpr[3]; r4 = ctx->gpr[4]; r5 = ctx->gpr[5];
    r12 = ctx->gpr[12]; r13 = ctx->gpr[13]; r28 = ctx->gpr[28]; r29 = ctx->gpr[29]; r30 = ctx->gpr[30];
    r31 = ctx->gpr[31]; cr = ctx->cr; ctr = ctx->ctr; xer = ctx->xer;
    r31 = 0;
    r30 = NSMBW_VA(0x80424BF0u); // 0x80420000 + 19440: the 128-entry buffer-object pointer array
    MemoryInline::FlatWrite32((r13 + -NSMBW_SDA13(18240)), r3);
    r29 = 0;
    MemoryInline::FlatWrite32((r13 + -NSMBW_SDA13(18232)), r28);
    MemoryInline::FlatWrite32((r13 + -NSMBW_SDA13(18228)), r28);
    MemoryInline::FlatWrite32((r13 + -NSMBW_SDA13(18244)), r31);
}
loc_802D37DC:
{
    r3 = 60;
    ctx->lr = NSMBW_VA(0x802D37E4u);
    ctx->gpr[0] = r0; ctx->gpr[1] = r1; ctx->gpr[3] = r3; ctx->gpr[4] = r4; ctx->gpr[5] = r5;
    ctx->gpr[12] = r12; ctx->gpr[28] = r28; ctx->gpr[29] = r29; ctx->gpr[30] = r30; ctx->gpr[31] = r31;
    ctx->cr = cr; ctx->ctr = ctr;
    InvokeDirectCpu<NSMBW_VA(0x802B9350u)>(ctx);
    r0 = ctx->gpr[0]; r1 = ctx->gpr[1]; r3 = ctx->gpr[3]; r4 = ctx->gpr[4]; r5 = ctx->gpr[5];
    r12 = ctx->gpr[12]; r13 = ctx->gpr[13]; r28 = ctx->gpr[28]; r29 = ctx->gpr[29]; r30 = ctx->gpr[30];
    r31 = ctx->gpr[31]; cr = ctx->cr; ctr = ctx->ctr; xer = ctx->xer;
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r3), static_cast<int32_t>(0));
    if (((cr & 0x20000000u) != 0)) {
        goto loc_802D37F0;
    }
    ctx->lr = NSMBW_VA(0x802D37F0u);
    ctx->gpr[0] = r0; ctx->gpr[1] = r1; ctx->gpr[3] = r3; ctx->gpr[4] = r4; ctx->gpr[5] = r5;
    ctx->gpr[31] = r31;
    InvokeDirectCpu<NSMBW_VA(0x802D3590u)>(ctx);
    r0 = ctx->gpr[0]; r1 = ctx->gpr[1]; r3 = ctx->gpr[3]; r4 = ctx->gpr[4]; r5 = ctx->gpr[5];
    r31 = ctx->gpr[31];
}
loc_802D37F0:
{
    MemoryInline::FlatWrite32(r30, r3);
    r12 = MemoryInline::FlatRead32(r3);
    r12 = MemoryInline::FlatRead32((r12 + 12));
    ctr = r12;
    ctx->lr = NSMBW_VA(0x802D3804u);
    ctx->gpr[0] = r0; ctx->gpr[1] = r1; ctx->gpr[3] = r3; ctx->gpr[4] = r4; ctx->gpr[5] = r5;
    ctx->gpr[12] = r12; ctx->gpr[28] = r28; ctx->gpr[29] = r29; ctx->gpr[30] = r30; ctx->gpr[31] = r31;
    ctx->cr = cr; ctx->ctr = ctr;
    InvokeIndirectCpu(ctr, ctx);
    r0 = ctx->gpr[0]; r1 = ctx->gpr[1]; r3 = ctx->gpr[3]; r4 = ctx->gpr[4]; r5 = ctx->gpr[5];
    r12 = ctx->gpr[12]; r13 = ctx->gpr[13]; r28 = ctx->gpr[28]; r29 = ctx->gpr[29]; r30 = ctx->gpr[30];
    r31 = ctx->gpr[31]; cr = ctx->cr; ctr = ctx->ctr; xer = ctx->xer;
    r4 = MemoryInline::FlatRead32((r13 + -NSMBW_SDA13(18244)));
    r3 = MemoryInline::FlatRead32(r30);
    if (r4 != 0) {
        MemoryInline::FlatWrite32((r4 + 52), r3);
    }
    r0 = MemoryInline::FlatRead32((r13 + -NSMBW_SDA13(18244)));
    r29 = (r29 + 1);
    MemoryInline::FlatWrite32((r3 + 56), r0);
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r29), static_cast<int32_t>(128));
    r30 = (r30 + 4);
    MemoryInline::FlatWrite32((r3 + 52), r31);
    MemoryInline::FlatWrite32((r13 + -NSMBW_SDA13(18244)), r3);
    if (((cr & 0x80000000u) != 0)) { // nsmbw-va: not an address (CR0 "less than", r29 < 128)
        goto loc_802D37DC;
    }
}
{
    // inline leaf 0x802D3880: pop the first object off the free list
    r3 = MemoryInline::FlatRead32((r13 + -NSMBW_SDA13(18244)));
    r4 = MemoryInline::FlatRead32((r3 + 56));
    MemoryInline::FlatWrite32((r13 + -NSMBW_SDA13(18244)), r4);
    if (r4 != 0) {
        r0 = 0;
        MemoryInline::FlatWrite32((r4 + 52), r0);
    }
    r0 = 0;
    MemoryInline::FlatWrite32((r3 + 56), r0);
    // it becomes the one chunk covering the whole pool
    MemoryInline::FlatWrite32((r13 + -NSMBW_SDA13(18248)), r3);
    r0 = 0;
    MemoryInline::FlatWrite32((r3 + 48), r0);
    r3 = MemoryInline::FlatRead32((r13 + -NSMBW_SDA13(18248)));
    MemoryInline::FlatWrite32((r3 + 44), r28);
    r3 = MemoryInline::FlatRead32((r13 + -NSMBW_SDA13(18248)));
    r4 = MemoryInline::FlatRead32((r13 + -NSMBW_SDA13(18240)));
    // inline leaf 0x802C0E30
    if (r4 != 0) {
        MemoryInline::FlatWrite32((r3 + 16), r4);
    }
    r0 = MemoryInline::FlatRead8((r3 + 8));
    r0 = (r0 & 253);
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r0), static_cast<int32_t>(0));
    MemoryInline::FlatWrite8((r3 + 8), static_cast<uint8_t>(r0));
    r0 = MemoryInline::FlatRead32((r1 + 36));
    r31 = MemoryInline::FlatRead32((r1 + 28));
    r30 = MemoryInline::FlatRead32((r1 + 24));
    r29 = MemoryInline::FlatRead32((r1 + 20));
    r28 = MemoryInline::FlatRead32((r1 + 16));
    ctx->lr = r0;
    r1 = (r1 + 32);
    ctx->gpr[0] = r0; ctx->gpr[1] = r1; ctx->gpr[3] = r3; ctx->gpr[4] = r4; ctx->gpr[5] = r5;
    ctx->gpr[12] = r12; ctx->gpr[28] = r28; ctx->gpr[29] = r29; ctx->gpr[30] = r30; ctx->gpr[31] = r31;
    ctx->cr = cr; ctx->ctr = ctr;
    return;
}
}

PPC_NATIVE_OVERRIDE_VOID(802D3780, NsmbwTextureBufferInitialize, (CpuContext* ctx), (ctx));
