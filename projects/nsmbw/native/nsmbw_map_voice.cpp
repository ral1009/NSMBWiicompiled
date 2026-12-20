// World-map player voices for characters other than Mario (developer report 2026-12-19: no voice
// entering a course with player 1 as Luigi or a Toad, alone).
//
// The map plays player voices through dWmSeManager_c (0x801050E0, this function): it maps a map voice
// id to a VOICE_e (0x80105BC0) and plays it on one of four SndObjctPly objects, one per character
// (character at +172; picked by the model's character byte, +337). That part is right for every
// character. The silence is in the game's sound archive: in wii_mj2d_sound.brsar the entries
// SE_VOC_{LU,KO,KO2}_CS_COURSE_IN and _CS_COURSE_IN_HARD have volume 0 (Mario's: 124), because in
// the original game only Mario was ever alone on the map; every character's _CS_COURSE_IN_MULTI is
// audible (Luigi 64, Blue Toad 84, Yellow Toad 64). Seen in the mixer (temporary per-voice log in
// ax_mix.cpp): with Mario the course-in voice reached the mix (peak 26475), with Luigi no voice was
// mixed at all although the sound started. So for those characters VOICE_CS_COURSE_IN (5) and
// VOICE_CS_COURSE_IN_HARD (7) are played as VOICE_CS_COURSE_IN_MULTI (6).
// Structural copy of build/nsmbw/functions/func_801050E0.cpp; one EDIT line. The original's
// state-free fast path for 0x80105CA0 is replaced by its ordinary call (same function).
#include "nsmbw_va.h"  // NSMBW_VA / NSMBW_FUNC: guest addresses are PAL rev 1, mapped per version
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include "hle_stubs.h"
#include "ppc_runtime.h"
#include "abi_bridge.h"
#include "memory.h"
#include "recomp_mod_loader.h"

namespace {
constexpr uint32_t kVoiceCourseIn = 5, kVoiceCourseInMulti = 6, kVoiceCourseInHard = 7; // VOICE_e // nsmbw-va: not an address
uint32_t AudibleMapVoice(uint32_t voice, uint32_t character) {
    if (character == 0 || (voice != kVoiceCourseIn && voice != kVoiceCourseInHard)) return voice;
    static const bool log = std::getenv("NSMBW_LOG_P1_CHARACTER") != nullptr;
    if (log) std::fprintf(stderr, "[nsmbw][p1chara] map voice %u for character %u played as %u (the archive has it at volume 0)\n", voice, character, kVoiceCourseInMulti);
    return kVoiceCourseInMulti;
}
} // namespace

extern "C" void NsmbwMapVoice_801050E0(CpuContext* MKW_RESTRICT ctx)
{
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
    uint32_t r7 = ctx->gpr[7];
    uint32_t r28 = ctx->gpr[28];
    uint32_t r29 = ctx->gpr[29];
    uint32_t r30 = ctx->gpr[30];
    uint32_t r31 = ctx->gpr[31];
    uint32_t cr = ctx->cr;
    uint32_t xer = ctx->xer;

    goto loc_801050E0;

loc_801050E0:
{
    MemoryInline::FlatWriteRam32((r1 + -32), r1);
    r1 = (r1 + -32);
    r0 = ctx->lr;
    MemoryInline::FlatWriteRam32((r1 + 36), r0);
    MemoryInline::FlatWriteRam32((r1 + 28), r31);
    MemoryInline::FlatWriteRam32((r1 + 24), r30);
    r30 = r6;
    MemoryInline::FlatWriteRam32((r1 + 20), r29);
    r29 = r5;
    MemoryInline::FlatWriteRam32((r1 + 16), r28);
    r28 = r3;
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->cr = cr;
    InvokeDirectCpu<NSMBW_VA(0x80105BC0u)>(ctx);
    r0 = ctx->gpr[0];
    r3 = ctx->gpr[3];
    cr = ctx->cr;
    SetCRResident(cr, xer, 0, static_cast<int32_t>(r3), static_cast<int32_t>(71));
}

loc_80105110:
{
    r31 = r3;
    if (((cr & 0x20000000u) != 0)) {
        goto loc_80105144;
    }
}

loc_80105118:
{
    r3 = r28;
    r4 = r30;
    ctx->gpr[1] = r1;
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[7] = r7;
    ctx->gpr[28] = r28;
    ctx->gpr[29] = r29;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    InvokeDirectCpu<NSMBW_VA(0x80105CA0u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r6 = ctx->gpr[6];
    r7 = ctx->gpr[7];
    r28 = ctx->gpr[28];
    r29 = ctx->gpr[29];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    xer = ctx->xer;
    r0_rot_1 = PpcRotl32Inline(static_cast<uint32_t>(r29), static_cast<uint32_t>(2));
    r0 = (r0_rot_1 & -4);
    r4 = r31;
    r7 = (r28 + r0);
    r5 = 0;
    r6 = MemoryInline::FlatRead32((r7 + 16));
    MemoryInline::FlatWrite32((r6 + 176), r3);
    r4 = AudibleMapVoice(r4, MemoryInline::FlatRead32((r6 + 172))); // EDIT: was r4 = r31 (set above)
    r3 = MemoryInline::FlatRead32((r7 + 16));
    ctx->lr = NSMBW_VA(0x80105144u);
    ctx->gpr[0] = r0;
    ctx->gpr[1] = r1;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[7] = r7;
    ctx->gpr[28] = r28;
    ctx->gpr[29] = r29;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    InvokeDirectCpu<NSMBW_VA(0x8019AAB0u)>(ctx);
    r0 = ctx->gpr[0];
    r1 = ctx->gpr[1];
    r3 = ctx->gpr[3];
    r4 = ctx->gpr[4];
    r5 = ctx->gpr[5];
    r6 = ctx->gpr[6];
    r7 = ctx->gpr[7];
    r28 = ctx->gpr[28];
    r29 = ctx->gpr[29];
    r30 = ctx->gpr[30];
    r31 = ctx->gpr[31];
    cr = ctx->cr;
    xer = ctx->xer;
}

loc_80105144:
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
    ctx->gpr[7] = r7;
    ctx->gpr[28] = r28;
    ctx->gpr[29] = r29;
    ctx->gpr[30] = r30;
    ctx->gpr[31] = r31;
    ctx->cr = cr;
    return;
}

}


PPC_NATIVE_OVERRIDE_VOID(801050E0, NsmbwMapVoice_801050E0, (CpuContext* ctx), (ctx));
