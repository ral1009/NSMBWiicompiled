// Minimal NSMBW product entry point.
//
// Deliberately NOT runtime/src/main.cpp: that file is MKW-specific end to end (it hardcodes
// kDefaultEntryAddress to MKW's own dol entry, and does ~1400 lines of MKW asset/window/aurora
// bring-up before ever touching guest code - see docs/MASTER_PLAN.md Phase 5/6). This is the
// Phase 5 milestone instead: initialize the embedded data sections, seed a CpuContext the way
// main.cpp's SeedCpuContext() does, and invoke NSMBW's real dol entry point (0x80004050, read
// directly from wiimj2d.dol's own header - see the chat history for how that was confirmed).
// No window, no aurora, no input: whatever the guest code needs from those will fail loudly
// through RuntimeCrash::FatalMissingGuestTarget (unimplemented HLE calls) rather than silently -
// that failure, once we see it, is Phase 6's actual starting point.
#include "nsmbw_va.h"  // NSMBW_VA / NSMBW_FUNC: guest addresses are PAL rev 1, mapped per version
#include "aurora_events.h"
#include "abi_bridge.h"
#include <aurora/env.hpp>
#include "runtime_config.h"
#include "hle/storage/riivolution.h"  // ApplyMemoryPatches
#include "settings_overlay.h"
#include "nsmbw_button_glyphs.h"
#include "nsmbw_controls.h"
#include "nsmbw_crash_summary.h"
#include "nsmbw_layout_patch.h"
#include "nsmbw_options_menu.h"
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <ctime>
#include <iterator>
#include <vector>
#include <fstream>
#include "fiber_manager.h"
#include "memory.h"
#include "runtime_product.h"
#include "system_bridge.h"
#include "timebase_contract.h"
#include "guest_flat_memory.h"
#include "posix_memory_fault.h"

#include <aurora/aurora.h>
#include <aurora/gfx.h>
#include <SDL3/SDL_hints.h>
#include <dolphin/vi.h>
#include <dolphin/gx/GXAurora.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#ifdef _WIN32
#include <io.h> // _dup2, _fileno: one log handle for stdout and stderr in release builds
#else
#include <unistd.h> // dup2
#endif
#include <cerrno>
#include <exception>
#include <filesystem>
#include <iomanip>
#include <ios>
#include <optional>
#include <sstream>
#include <thread>

#if defined(_WIN32)
#include <windows.h>
#include <tlhelp32.h>
#include <timeapi.h>
#include <unordered_map>
#include <string>
// Linker-defined base address of the module this file is linked into. Since the game became a DLL
// (2026-11-14), GetModuleHandleW(nullptr) is the launcher exe, so offsets from it are meaningless.
extern "C" IMAGE_DOS_HEADER __ImageBase;
#endif

// Read by StartProfileSampler.
extern std::atomic<uint64_t> g_viPresentedXfbFrames; // runtime/src/hle/vi.cpp
extern std::atomic<uint64_t> g_viRetracesPerFrame[4]; // runtime/src/hle/vi.cpp
extern std::atomic<uint64_t> g_viFrameTiming[2][5];   // runtime/src/hle/vi.cpp
// View width relative to 16:9 (1.3125 at 21:9; 1 otherwise). Read by nsmbw_wm_camera_limits.cpp.
extern "C" float g_nsmbwAspectWidthFactor = 1.0f;
extern "C" uint32_t g_nsmbwCurrentSceneProfile;


extern "C" void InitializeDataSections();
extern "C" uint32_t g_dvdFstReservedBase;
extern "C" uint32_t g_dvdFstReservedSize;
extern "C" void DVDInit_8015EA1C();
// See GXManage.cpp for the full explanation: NSMBW's own guest GXInit call is never routed
// through the native GXInit() override (no NSMBW-address binding for it exists), so the shadow
// GX register-ID bytes GXInit() normally seeds internally never get set, which was silently
// misrouting GXSetColorUpdate/GXSetBlendMode/etc. writes to the wrong BP register. Seeded here,
// once, before any guest code can issue a GX call, independent of that binding gap.
extern "C" void GXInitShadowRegisterIds();

namespace {

// Wii OS low-memory conventions (0x8000_0000-0x8000_3200ish) that SDK helpers (OSGetArenaLo/Hi,
// OSGetPhysicalMemSize, __OSBusClock, etc.) read directly instead of computing. Split deliberately
// into what's actually console-wide hardware fact versus what's specific to this one disc, unlike
// system_bridge.cpp's SeedLowMemDefaults() (MKW-only, never called from here) which mixes both:
//   - Bus/CPU clock, MEM1/MEM2 physical sizes, Hollywood revision, IPC/IOS-reserved region sizes:
//     fixed properties of the Wii console itself, identical for every title including this one.
//   - Disc game code, maker code, disc/version bytes: read directly from this project's own
//     retail disc image header (New Super Mario Bros. Wii (Europe) (Rev 1).rvz, offset 0x58 in
//     the RVZ container - "SMNP" + "01" + disc 0 + version 1), not guessed or copied from MKW.
//   - MEM1 arena lo: derived from wiimj2d.dol's own BSS end (its header's bss_addr+bss_size =
//     0x80351980+0xDE59C = 0x8042FF1C, 0x20-aligned up), since the arena conventionally starts
//     right after a game's static data - this is a reasoned derivation from NSMBW's own data, not
//     verified against real hardware, so treat it as a good-faith estimate, not a fact.
//   - Deliberately NOT seeded: IOS version/date stamps (MKW hardcodes IOS36; nothing in this
//     project confirms what IOS NSMBW actually boots under) and a precisely-tuned MEM1 arena hi
//     (reuses the same 0x817F0000 ceiling used for the stack pointer elsewhere in this file,
//     which is conservative but not derived from NSMBW's own arena-init code).
// The aspect-ratio setting (RuntimeConfigFile::RunningAspect: [video] aspect_ratio, or the old
// `widescreen` flag). For any ratio other than 16:9 and 4:3 it rewrites the game's 16:9 canvas
// width. EGG::Screen::sTVModeInfo (0x80350820, 12 bytes per mode: u16 width, u16 height, two
// floats; mode 1 = 16:9 = 832x456 in the PAL DOL) is what the game reads for its 3D projection
// width and, in d_2d/m_2d, for scaling its HUD layouts. Same idea as MKW's dynamic_aspect.cpp
// (it rewrites that game's EGG::Screen records). Written once after the DOL's data is loaded and
// before the game's m3d::create reads it (SetTVMode, 0x802D1D90); the present aspect lock
// (InitializeAuroraWindow) is set to the same ratio. 4:3 is the game's own mode and needs no
// rewrite. Seen working at 21:9 on the title, the world map and the start of 1-1 (2026-11-07);
// edge pop-in, fades and menus are untested (docs/futureplans.md 1b).
void ApplyAspectSetting() {
    const auto& aspect = RuntimeConfigFile::RunningAspect();
    if (aspect.fourThree || aspect.num * 9 == aspect.den * 16) {
        std::printf("[nsmbw] Aspect ratio %s (game's own %s mode)\n", aspect.text.c_str(),
                    aspect.fourThree ? "4:3" : "16:9");
        return;
    }
    constexpr uint32_t kTvModeInfo169Width = NSMBW_VA(0x80350820u) + 12u;  // mode 1 (16:9), u16 width
    const double width = 832.0 * (static_cast<double>(aspect.num) / aspect.den) / (16.0 / 9.0);
    Memory::Write16(kTvModeInfo169Width, static_cast<uint16_t>(std::lround(width)));
    // The level's view size in world units. mVideo::create (0x800E8BC0) copies two small-data
    // constants, 0x8042D058 (width 408.70 = 224 x 832/456) and 0x8042D05C (height 224), into
    // globals (r13-21940 / r13-21936) that dBg_c (0x80077B00) divides by the zoom to get the
    // visible rectangle (dBgParameter_c size); that rectangle drives the camera projection and the
    // game's culling. Widening the constant before the game boots widens both.
    // 2D layouts. The game draws every layout in its 608-wide 4:3 space (d2d::Multi_c::draw and
    // m2d::Simple_c::draw cancel the canvas width out, so the 2D projection is 608 wide whatever
    // the table says) and the presenter stretches it to the screen, so pane POSITIONS spread to the
    // screen edges by themselves. Panes flagged "location adjust" (the HUD pieces) are then shrunk
    // sideways by DrawInfo's location-adjust scale so they keep their shape: 19/26 = 608/832 for
    // 16:9. That constant has one copy per layout class, read only by its constructor:
    // 0x8042B364 (d2d::Multi_c, 0x80006CD0) and 0x8042DF28 (m2d::Simple_c, 0x80163A20). At a wider
    // ratio it must be 608 / canvas width, or the HUD comes out stretched (seen at 21:9,
    // 2026-11-07, before this).
    for (const uint32_t adjustConst : {NSMBW_VA(0x8042B364u), NSMBW_VA(0x8042DF28u)}) {
        const float current = Memory::ReadFloat32(adjustConst);
        if (current > 0.7305f && current < 0.7310f) {
            Memory::WriteFloat32(adjustConst, 608.0 / width);
        } else {
            std::printf("[nsmbw] Aspect ratio %s: layout adjust constant at %08X not found (read %.4f)\n",
                        aspect.text.c_str(), adjustConst, current);
        }
    }
    // Full-screen fades and wipes size themselves for 16:9 with their own constants: mColorFader::draw
    // (0x8016AE70) reads 416 (half of 832) at 0x8042DFD0, mWipeFader's constructor (0x80170D90)
    // reads 1.36842095 (832/608) at 0x8042E040; each is read only by that function. Left alone,
    // the Bowser-face wipe stopped about 32 px short of each side at 21:9 (2026-11-07).
    struct FaderConst {
        uint32_t addr;
        float expected;
        double value;
    };
    for (const FaderConst& c : {FaderConst{NSMBW_VA(0x8042DFD0u), 416.0f, width / 2.0}, FaderConst{NSMBW_VA(0x8042E040u), 1.36842095f, width / 608.0}}) {
        const float current = Memory::ReadFloat32(c.addr);
        if (current > c.expected - 0.001f && current < c.expected + 0.001f) {
            Memory::WriteFloat32(c.addr, c.value);
        } else {
            std::printf("[nsmbw] Aspect ratio %s: fader constant at %08X not found (read %.4f)\n", aspect.text.c_str(),
                        c.addr, current);
        }
    }
    // The BG tile drawer (0x80082740, next to dBgParameter_c's code; it loads the 1024x1024 tile
    // texture through 0x8010AAC0) draws ceil(28 / zoom + 0.999) + 2 columns of 16-unit tiles from
    // the view's left edge. 28.0 at 0x8042C1A4 (read only by that function) covers 448 units, just
    // over the 408.7-unit 16:9 base view; at 21:9 the view is 1.31x wider, so the right-hand columns
    // were never drawn and ground popped in as it scrolled (developer report, 2026-11-07). Scale the
    // count with the view, plus one column of slack for the rounding.
    constexpr uint32_t kTileColumnsConst = NSMBW_VA(0x8042C1A4u);
    if (Memory::ReadFloat32(kTileColumnsConst) == 28.0f) {
        Memory::WriteFloat32(kTileColumnsConst, std::ceil(28.0 * width / 832.0) + 1.0);
    } else {
        std::printf("[nsmbw] Aspect ratio %s: tile column count not found (read %.3f)\n", aspect.text.c_str(),
                    Memory::ReadFloat32(kTileColumnsConst));
    }
    constexpr uint32_t kViewWidthConst = NSMBW_VA(0x8042D058u);
    const float baseWidth = Memory::ReadFloat32(kViewWidthConst);
    if (baseWidth > 408.5f && baseWidth < 408.9f) {
        const double viewWidth = baseWidth * (static_cast<double>(aspect.num) / aspect.den) / (16.0 / 9.0);
        Memory::WriteFloat32(kViewWidthConst, viewWidth);
        std::printf("[nsmbw] Aspect ratio %s: level view width %.2f -> %.2f\n", aspect.text.c_str(), baseWidth, viewWidth);
    } else {
        std::printf("[nsmbw] Aspect ratio %s: level view width constant not found (read %.3f)\n", aspect.text.c_str(),
                    baseWidth);
    }
    std::printf("[nsmbw] Aspect ratio %s: 16:9 canvas width 832 -> %ld\n", aspect.text.c_str(), std::lround(width));
}

void SeedLowMemDefaults() {
    struct SeedEntry { uint32_t address; uint32_t value; const char* label; };
    const uint32_t mem1Size = static_cast<uint32_t>(Memory::kMem1Size);
    const uint32_t mem2Size = static_cast<uint32_t>(Memory::kMem2Size);
    const uint32_t mem1End = Memory::kMem1CachedBase + mem1Size;
    // _stack_addr, read from __init_registers (0x80004234-0x80004238: lis r1,-0x7fbd;
    // ori r1,r1,0xff20), the same instruction pair that sets r13 = 0x8042F980. The stack
    // sits above .bss (which ends at 0x8042FF1C) and grows down from here, so the arena
    // cannot start until its top. Previously this was the BSS end, which put the whole
    // stack inside the arena; OSInit's DCZeroRange(arenaLo, arenaHi - arenaLo) then wiped
    // the live stack it was running on.
    const uint32_t mem1ArenaLo = NSMBW_VA(0x8043FF20u);
    const uint32_t mem1ArenaHi = 0x817F0000u; // ARENA_HI, NSMBW-Decomp system_constants.h; nsmbw-va: not an address
    const uint32_t physicalMem2End = Memory::kMem2CachedBase + mem2Size;
    constexpr uint32_t kIosReservedSize = 0x20000u;
    constexpr uint32_t kIPCArenaSize = 0x20000u;
    const uint32_t iosReservedLo = physicalMem2End - kIosReservedSize;
    const uint32_t ipcBufHi = iosReservedLo;
    const uint32_t ipcBufLo = ipcBufHi - kIPCArenaSize;
    // Same reservation SystemBridge::Initialize() makes for MKW. NSMBW does not call that
    // function, so without this g_dvdFstReservedBase stays 0 and BuildAndPublishRuntimeFst()
    // has nowhere to put the FST. Arena hi is lowered to match so guest allocations cannot
    // reach it.
    constexpr uint32_t kDvdFstReserveSize = 0x200000u;
    g_dvdFstReservedSize = kDvdFstReserveSize;
    g_dvdFstReservedBase = ipcBufLo - kDvdFstReserveSize;
    // "SMNP" (PAL) / "SMNE" (USA), from each disc header. The runtime derives the NAND title from
    // this word (RuntimeHle::CurrentGameCode, esp.cpp), so it also picks the save folder.
    constexpr uint32_t kGameCode = NSMBW_BY_W(NSMBW_BY_K(NSMBW_BY_J1(NSMBW_BY_J2(NSMBW_BY_VERSION(0x534D4E50u, 0x534D4E45u), 0x534D4E4Au), 0x534D4E4Au), 0x534D4E4Bu), 0x534D4E57u);
    constexpr uint32_t kMakerDiscVersion = NSMBW_BY_W(NSMBW_BY_K(NSMBW_BY_P2(NSMBW_BY_J2(NSMBW_BY_REVISION(0x30310001u, 0x30310001u, 0x30310002u), 0x30310002u), 0x30310002u), 0x30310000u), 0x30310000u); // maker, disc and revision
    // Same retail-vs-NDEV test as OS__GetConsoleType_8019f33c (os_init.cpp) - kept in sync so a
    // guest read of this field and a guest call to OSGetConsoleType() never disagree.
    constexpr uint32_t kRetailMem2Size = 64u * 1024u * 1024u;
    const uint32_t consoleType = mem2Size == kRetailMem2Size ? 0x00000012u : 0x10000012u;

    const SeedEntry entries[] = {
        {NSMBW_VA(0x80000000u), kGameCode, "Disc game code"},
        {NSMBW_VA(0x80000004u), kMakerDiscVersion, "Disc maker/disc/version"},
        {NSMBW_VA(0x8000002Cu), consoleType, "OSBootInfo consoleType"},
        // func_801AA940 (a one-time CPU/BAT bring-up routine, confirmed by reading its body)
        // unconditionally writes 0x80000000 here the first time it runs, caching a pointer to
        // OSBootInfo for func_801AA020's SI/DVD status decode. On real hardware that init runs
        // before any game code (as part of __start/OSInit, which this runtime skips in favor of
        // jumping straight to the DOL entry point). NSMBW's own boot order calls something that
        // reads this cache (via func_801AA020, from the sound-archive load path) before
        // func_801AA940 itself gets a chance to run, so without this the cache is seen as NULL and
        // that read permanently fails - the actual root cause of the OSSleepThread hang traced this
        // session. This isn't a guess: it's the exact value func_801AA940 would itself store here.
        // 0x8042F980 = SDA1_BASE (r13), from generated_nsmbw/generated/RuntimeConfig.h -
        // NSMBWCompiled's own target doesn't have that header on its include path (only
        // nsmbw_runtime_common does), so this is the literal value, not a re-derivation.
        {NSMBW_VA(0x8042F980u) - 20528u, NSMBW_VA(0x80000000u), "cached OSBootInfo* (func_801AA940 pre-seed)"},
        {NSMBW_VA(0x80003180u), kGameCode, "OS app game code"},
        {NSMBW_VA(0x80003194u), kGameCode, "OS app gamename"},
        {NSMBW_VA(0x800000F8u), static_cast<uint32_t>(TimeBaseContract::kBusClockHz), "__OSBusClock"},
        {NSMBW_VA(0x800000FCu), static_cast<uint32_t>(TimeBaseContract::kBusClockHz * 3), "__OSClock"},
        {NSMBW_VA(0x80000028u), mem1Size, "Legacy MEM1 size"},
        {NSMBW_VA(0x80000030u), mem1ArenaLo, "Legacy MEM1 arena lo"},
        {NSMBW_VA(0x80000034u), mem1ArenaHi, "Legacy MEM1 arena hi"},
        {NSMBW_VA(0x800000F0u), mem1Size, "Legacy simulated MEM1 size"},
        {NSMBW_VA(0x80003100u), mem1Size, "Physical MEM1 size"},
        {NSMBW_VA(0x80003104u), mem1Size, "Simulated MEM1 size"},
        {NSMBW_VA(0x80003108u), mem1End, "MEM1 end"},
        {NSMBW_VA(0x8000310Cu), mem1ArenaLo, "MEM1 arena lo"},
        {NSMBW_VA(0x80003110u), mem1ArenaHi, "MEM1 arena hi"},
        {NSMBW_VA(0x80003118u), mem2Size, "Physical MEM2 size"},
        {NSMBW_VA(0x8000311Cu), mem2Size, "Simulated MEM2 size"},
        {NSMBW_VA(0x80003120u), iosReservedLo, "MEM2 end"},
        {NSMBW_VA(0x80003124u), Memory::kMem2CachedBase, "MEM2 arena lo"},
        {NSMBW_VA(0x80003128u), g_dvdFstReservedBase, "MEM2 arena hi"},
        {NSMBW_VA(0x80003130u), ipcBufLo, "IPC Buffer lo"},
        {NSMBW_VA(0x80003134u), ipcBufHi, "IPC Buffer hi"},
        {NSMBW_VA(0x80003138u), 0x00000002u, "Hollywood revision"},
        {NSMBW_VA(0x80003148u), iosReservedLo, "IOS reserved lo"},
        {NSMBW_VA(0x8000314Cu), physicalMem2End, "IOS reserved hi"},
    };
    int seeded = 0;
    for (const auto& entry : entries) {
        if (!Memory::Contains(entry.address, sizeof(uint32_t))) continue;
        if (Memory::Read32(entry.address) != 0) continue; // don't clobber real embedded data
        Memory::Write32(entry.address, entry.value);
        seeded++;
    }
    std::printf("[nsmbw] Seeded %d low-memory OS default(s).\n", seeded);
    ApplyAspectSetting();
}

constexpr uint32_t kNsmbwEntryAddress = NSMBW_VA(0x80004050u);

// Mirrors main.cpp's SeedCpuContext(): r1 is the initial stack pointer. NSMBW's manifest
// (projects/nsmbw/nsmbw.yml) declares memory.base=0x80000000, memory.size=0x01800000, so guest
// RAM runs up to 0x81800000; 0x817F0000 leaves headroom below that top for whatever the game's
// own boot code further reserves, the same way MKW's own 0x81700000 sits below its RAM ceiling.
void SeedCpuContext(CpuContext& cpu) {
    cpu.gpr[1] = NSMBW_VA(0x817F0000u);
}

// One real Wii address that must run before any other guest code touches its module: main.dol's
// own .ctors table (confirmed against the runtime's own load log: "_ctors (736 bytes) @
// 0x802EDCE0", immediately followed by "_dtors ... @ 0x802EDFC0"), and each REL's own load
// address, which is not just a translation seed - it's the exact address of that REL's real,
// decompiled _prolog() function (source/runtime/rel_init.cpp: `void _prolog() {
// ModuleConstructorsX(_ctors); finalizeProlog(); }`). On a real Wii, main.dol's ctors run before
// main() and OSLink() calls _prolog() for each module right after relocating it; we don't
// implement real OSLink (every REL's relocated image is embedded statically instead), so this is
// what stands in for both steps.
constexpr uint32_t kDolCtorStart = NSMBW_VA(0x802EDCE0u);
constexpr uint32_t kDolCtorEnd = NSMBW_VA(0x802EDFC0u);
// d_en_bossNP was excluded for two stacked reasons this session, both now fixed:
//   1. RelFile.cs's ApplyRelocations mis-resolved cross-module relocations (reusing the
//      currently-relocating module's own baseAddress/Sections instead of the target module's),
//      leaving 13 of d_en_bossNP's 27 .ctors entries holding bogus values like 0x00040104. Fixed
//      via RelModuleInfo/moduleRegistry in RelFile.cs.
//   2. RelFile.cs computed each REL's resident image size from the raw on-disc .rel file length,
//      which also includes the relocation/import tables that only exist to drive linking. NSMBW-
//      Decomp's real loader (DynamicModuleControl::do_link, source/dol/cLib/c_dylink.cpp) reads
//      the whole file, links it, then shrinks the heap block to fixSize+bssSize - discarding that
//      tail. Using the full file length as "resident size" inflated every REL's footprint enough
//      that d_en_bossNP's range [0x80B1CA10, 0x80BB502C) landed entirely inside d_enemiesNP's
//      [0x809A2D90, 0x80BB7FF0). Fixed in RelFile.cs (ComputeMaxSectionExtent): BSS - and so the
//      total resident size - is now placed right after the last real section, matching
//      do_link()'s actual behavior. With that fix, all four RELs' real footprints are
//      non-overlapping and pack contiguously (small gaps of a few hundred bytes between them,
//      consistent with real heap allocator overhead) - confirmed by recomputing directly against
//      the retail .rel files before touching the code, not just by rebuilding and hoping.
// NSMBW-Decomp's docs/INTRODUCTION.md and source/dol/bases/d_s_boot.cpp confirm all four RELs are
// genuinely, permanently resident together for the whole session (loaded once at the health-and-
// safety boot screen, never unlinked) - this isn't a stage-conditional alternation, so keeping all
// four here is the architecturally correct model, not a simplification.
// Each REL's _prolog(), which is loadAddress + sectionTable[prologSection].offset +
// prologOffset - NOT the load address itself, which is the start of the REL header. Read out of
// the retail .rel headers: prologSection is 1 and prologOffset is 0 for all four, and section 1
// starts at file offset 0xF0 (0xE0 for d_profileNP), just past each header and section table.
// Cross-checked against the translated bodies: func_80768680 is d_profileNP's real _prolog (it
// loads its own _ctors at 0x8076A678 and returns to 0x80768698); func_807685A0 is header bytes,
// which the translator still decoded into a function, so the old addresses called something that
// looked callable and no REL constructor ever ran.
constexpr uint32_t kRelPrologAddresses[] = {
    NSMBW_VA(0x8076D770u), // d_basesNP    _prolog (file base 0x8076D680 + section 1 at 0xF0, prolog offset 0)
    NSMBW_VA(0x80B1CA10u), // d_en_bossNP  _prolog (file base 0x80B1C920 + section 1 at 0xF0, prolog offset 0)
    NSMBW_VA(0x809A2D90u), // d_enemiesNP  _prolog (file base 0x809A2CA0 + section 1 at 0xF0, prolog offset 0)
    NSMBW_VA(0x807685A0u), // d_profileNP  _prolog (file base 0x807684C0 + section 1 at 0xE0, prolog offset 0)
};

// A bad guest constructor must not take down the whole boot sequence - matches
// system_bridge.cpp's own SystemBridge::Initialize(), which runs main.dol's and StaticR.rel's
// ctors the same guarded way for the same reason (also not using real OSLink).
void InvokeGuestCallGuarded(uint32_t address, CpuContext& cpu, const char* label) {
    MkwJmpBuf jumpBuf;
    g_sehJumpTarget = &jumpBuf;
    if (MKW_SETJMP(jumpBuf) == 0) {
        cpu.gpr[1] = NSMBW_VA(0x817F0000u);
        InvokeIndirectCpu(address, &cpu);
    } else {
        std::fprintf(stderr,
            "[nsmbw] SEH exception invoking %s 0x%08X code=0x%X at=0x%zX - skipping.\n",
            label, address, g_sehLastExceptionCode,
            static_cast<size_t>(g_sehLastExceptionAddress));
    }
    g_sehJumpTarget = nullptr;
}

void RunGuestConstructors(CpuContext& cpu) {
    g_suppressSehReporting = true;

    std::printf("[nsmbw] Running main.dol static constructors...\n");
    int dolCount = 0;
    for (uint32_t addr = kDolCtorStart; addr < kDolCtorEnd; addr += 4) {
        uint32_t funcAddr = 0;
        try {
            funcAddr = Memory::Read32(addr);
        } catch (...) {
            continue;
        }
        if (funcAddr == 0 || funcAddr == 0xFFFFFFFFu) continue;
        if (!TranslatedFunctionRegistry::FindByAddressPtr(funcAddr)) continue;
        InvokeGuestCallGuarded(funcAddr, cpu, "main.dol ctor");
        dolCount++;
    }
    std::printf("[nsmbw] Executed %d main.dol static constructor(s).\n", dolCount);

    std::printf("[nsmbw] Running REL _prolog (static constructors) for each of the 4 RELs...\n");
    for (uint32_t prolog : kRelPrologAddresses) {
        InvokeGuestCallGuarded(prolog, cpu, "REL _prolog");
    }

    g_suppressSehReporting = false;
}

} // namespace

// Runs main.dol's .ctors and every REL's _prolog exactly once, from guest context. Called by the
// 0x80004040 override (projects/nsmbw/native/nsmbw_guest_ctor_hook.cpp) so that it happens after
// __start's BSS clear rather than before it.
extern "C" void Nsmbw_RunGuestConstructorsOnce(CpuContext* cpu)
{
    static bool alreadyRan = false;
    if (alreadyRan || cpu == nullptr) {
        return;
    }
    alreadyRan = true;

    const uint32_t savedStack = cpu->gpr[1];
    RunGuestConstructors(*cpu);
    cpu->gpr[1] = savedStack; // constructors repoint r1 per-call; __start still needs its own
}

namespace {

// Minimal window bring-up (Phase 6 step 1: "confirm a window opens"). Deliberately not
// main.cpp's aurora_initialize() call: that one reads Config.toml (RuntimeConfigFile::*),
// applies MKW's widescreen/dynamic-aspect logic (ConfigureMkwDynamicAspect,
// VISetFrameBufferScale), and wires up texture-replacement/joystick settings NSMBW has no
// equivalent for yet. This is deliberately just enough to open a plain 640x480 window and clear
// it a few times so it's visible on screen before guest code runs (and likely crashes) - no GX
// pipeline, no guest-driven rendering, no input. Real GX draw calls reaching aurora is the next
// increment after this one, not this one.
void RunAuroraLogCallback(AuroraLogLevel level, const char* module, const char* message, unsigned int len) {
    const std::string_view moduleView = module ? std::string_view(module) : std::string_view{};
    const std::string_view messageView = message ? std::string_view(message, len) : std::string_view{};
    std::fprintf(stderr, "[aurora] [%d] [%.*s] %.*s\n", static_cast<int>(level),
                 static_cast<int>(moduleView.size()), moduleView.data(),
                 static_cast<int>(messageView.size()), messageView.data());
}

// The game's NAND save folder: its title ID's low word as hex text (the game code, "SMNP" / "SMNE").
constexpr const char* kSaveTitleDir = NSMBW_BY_W(NSMBW_BY_K(NSMBW_BY_J1(NSMBW_BY_J2(NSMBW_BY_VERSION("534d4e50", "534d4e45"), "534d4e4a"), "534d4e4a"), "534d4e4b"), "534d4e57");

std::filesystem::path NsmbwDataDir() {
#if !defined(_WIN32)
    // AppImages mount read-only; writable data belongs outside the executable directory.
    return RuntimeConfigFile::ApplicationDataDirectory() / "nsmbw_data";
#else
    if (const auto exeDir = RuntimeConfigFile::ExecutableDirectory()) return *exeDir / "nsmbw_data";
    return std::filesystem::current_path() / "nsmbw_data";
#endif
}

// True when the Windows exe is running under Wine/Proton: Wine's ntdll exports wine_get_version,
// which real Windows' ntdll does not.
bool RunningUnderWine() {
#if defined(_WIN32)
    const HMODULE ntdll = ::GetModuleHandleW(L"ntdll.dll");
    return ntdll != nullptr && ::GetProcAddress(ntdll, "wine_get_version") != nullptr;
#else
    return false;
#endif
}

// Graphics backend for the window. Before 2026-11-07 this was hard-coded to BACKEND_AUTO, so the
// Config.toml `graphics_api` setting was ignored for NSMBW and, under Proton, `auto` picked
// Direct3D 12 (through vkd3d), which a Linux user reported draws nothing on screen (Reddit
// report, unverified here: the developer has not run on Linux yet). Now the setting is honoured,
// and `auto` means Vulkan under Wine/Proton and aurora's usual order on real Windows. An
// unavailable backend still falls back to aurora's automatic search (aurora.cpp), and the
// choice is logged below.
AuroraBackend ChooseGraphicsBackend() {
    const std::string api = RuntimeConfigFile::GraphicsApi("auto");
    if (api == "vulkan") return BACKEND_VULKAN;
    if (api == "d3d12") return BACKEND_D3D12;
    return RunningUnderWine() ? BACKEND_VULKAN : BACKEND_AUTO;
}

bool InitializeAuroraWindow(AuroraInfo& outInfo) {
    std::error_code ec;
    const auto dataDir = NsmbwDataDir();
    const auto cacheDir = dataDir / "Cache";
    std::filesystem::create_directories(cacheDir, ec);
    static const std::string userPath = dataDir.string();
    static const std::string cachePath = cacheDir.string();

    AuroraConfig config{};
    config.appName = RuntimeProduct::Active().displayName.data();
    config.userPath = userPath.c_str();
    config.cachePath = cachePath.c_str();
    config.logCallback = &RunAuroraLogCallback;
    config.logLevel = LOG_INFO;
    config.windowWidth = 640;
    config.windowHeight = 480;
    config.desiredBackend = ChooseGraphicsBackend();
    std::printf("[nsmbw] graphics backend requested: %d (0 = auto, under Wine: %d)\n",
                static_cast<int>(config.desiredBackend), RunningUnderWine() ? 1 : 0);
    config.allowJoystickBackgroundEvents = true;
    // Mirror main.cpp's MKW init: skip the display copy's vertical deflicker filter (default on,
    // as in Dolphin). Left zero-initialised, the filter ran on every frame while the F10 checkbox
    // (which reads Config.toml) showed it disabled; at 4x its taps are 4 rows apart, smearing every
    // horizontal edge over ~8 px.
    config.disableCopyFilter = RuntimeConfigFile::DisableCopyFilter(true);
    // Dolphin-style custom textures: aurora indexes nsmbw_data/texture_replacements/ once at init,
    // so Dolphin packs (Load/Textures/SMN/...) can be dropped in unchanged. The index is always
    // built (a few hundred file names) so the F10 menu can switch the pack on and off live;
    // Config.toml's texture_replacements only picks the starting state. Without the index the
    // pack could not be turned on until a restart.
    config.allowTextureReplacements = true;
    aurora_set_texture_replacements_enabled(RuntimeConfigFile::TextureReplacements(false));
    config.allowTextureDumps = RuntimeConfigFile::TextureReplacements(false) && RuntimeConfigFile::TextureDumps(false);
    // We already own guest memory via Memory::Init() above; don't have aurora allocate its own.
    config.mem1Size = 0;
    config.mem2Size = 0;
    // Right-size Aurora's per-frame GPU + triple-buffered staging ring buffers for NSMBW instead
    // of MKWii's 37 MiB/slot defaults (148 MiB -> 50 MiB total, saving 98 MiB of pinned RAM+VRAM).
    // Set AURORA_RING_BUFFER_FULL=1 to restore the full 148 MiB defaults if a heavy mod needs it.
    config.uniformBufferSize = 8u * 1024u * 1024u;
    config.vertexBufferSize = 1536u * 1024u;
    config.indexBufferSize = 1024u * 1024u;
    config.storageBufferSize = 2u * 1024u * 1024u;

    // NSMBW_HIDAPI_WII=1: let SDL open a Bluetooth-paired Wii Remote itself (its HIDAPI Wii driver,
    // off by default in SDL because it fails with a DolphinBar), so a real remote's buttons and
    // accelerometer reach the controls code like any gamepad's. Must be set before SDL's joystick
    // init, which aurora_initialize does. Test-only until it is tried with real remotes.
    if (const char* wii = std::getenv("NSMBW_HIDAPI_WII"); wii != nullptr && wii[0] == '1') {
        SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_WII, "1");
    }
    outInfo = aurora_initialize(0, nullptr, &config);
    // Apply the render scale saved by the F10 menu (Config.toml video.resolution_multiplier; 0 =
    // match window size). Unlike MKW's main.cpp path, this init never called VISetFrameBufferScale,
    // so the saved value only took effect after re-selecting it in the menu. NSMBW_RES_SCALE=<n>
    // overrides it for reproducible test runs.
    if (outInfo.window != nullptr) {
        float scale = RuntimeConfigFile::ResolutionMultiplier(1.0f);
        if (const char* s = AURORA_ENV("NSMBW_RES_SCALE"); s != nullptr) {
            scale = static_cast<float>(std::atof(s));
        }
        VISetFrameBufferScale(scale);
    }
    // With widescreen on, SCGetAspectRatio (nsmbw_sc_aspect_ratio.cpp) tells the game 16:9 and it
    // renders an anamorphic frame into the same 640-wide XFB. Without a present-aspect lock the
    // presenter fits that XFB as 4:3, horizontally squeezing the scene inside pillarboxes.
    if (outInfo.window != nullptr) {
        // Present at the chosen ratio (4:3 included, so a 4:3 frame is not fitted as 16:9). The
        // black bars seen in the game's 4:3 mode are its own letterbox, not this lock.
        const auto& aspect = RuntimeConfigFile::RunningAspect();
        VILockAspectRatio(aspect.num, aspect.den);
        // Wider than 16:9: the widened canvas makes the game ask for a 3D viewport past its 640-unit
        // frame (840 at 21:9). Squeeze it back to 640 so the game's own widened projection (level
        // view width, ApplyAspectSetting) fills the frame instead of being cropped and stretched.
        if (!aspect.fourThree && aspect.num * 9 > aspect.den * 16) {
            AuroraSetWideViewportLimit(640.0f);
            // The world map's perspective camera keeps a 16:9 aspect (832/456, measured at 21:9),
            // so widen perspective projections by the same ratio (aurora command_processor.cpp).
            AuroraSetPerspectiveXScale(static_cast<float>((16.0 / 9.0) / (static_cast<double>(aspect.num) / aspect.den)));
            // Menu 3D models (character select, items, Select World) use a 16:9 orthographic camera;
            // narrow each model around its own origin by the same ratio (command_processor.cpp).
            AuroraSetModelOrthoXScale(static_cast<float>((16.0 / 9.0) / (static_cast<double>(aspect.num) / aspect.den)));
            g_nsmbwAspectWidthFactor = static_cast<float>((static_cast<double>(aspect.num) / aspect.den) / (16.0 / 9.0));
        }
    }
    return outInfo.window != nullptr;
}

// TEMPORARY diagnostic for the post-EXI/HW boot hang investigation (see abi_bridge.h's
// DiagRecentCalls comment for why RecompMod::CurrentTranslatedExecutionAddress() alone can't find
// it). Dumps the ring buffer of recently-dispatched guest addresses, newest first, resolved
// against the project's function-map symbol table (same table + floor-search system_bridge.cpp's
// crash reporter uses) so the actual nested call site is visible instead of just the outermost
// entry point. Remove once the hang's cause is confirmed.
extern "C" {
extern const uint32_t kGuestMapSymbolCount;
extern const uint32_t kGuestMapSymbolAddresses[];
extern const char* const kGuestMapSymbolNames[];
}

const char* DiagResolveSymbol(uint32_t address, uint32_t* symbolStart) {
    if (kGuestMapSymbolCount == 0) return nullptr;
    uint32_t lo = 0, hi = kGuestMapSymbolCount;
    while (lo < hi) {
        const uint32_t mid = lo + (hi - lo) / 2;
        if (kGuestMapSymbolAddresses[mid] <= address) lo = mid + 1; else hi = mid;
    }
    if (lo == 0) return nullptr;
    const uint32_t index = lo - 1;
    if (address - kGuestMapSymbolAddresses[index] >= 0x10000u) return nullptr;
    if (symbolStart) *symbolStart = kGuestMapSymbolAddresses[index];
    return kGuestMapSymbolNames[index];
}

// Formats "0xADDR" or "0xADDR<symbol[+0xOFFSET]>" into a fixed buffer - shared by both the callee
// and the caller (LR) columns in DiagDumpRecentCalls below.
void DiagFormatAddress(uint32_t addr, char* out, size_t outSize) {
    uint32_t symStart = 0;
    const char* sym = DiagResolveSymbol(addr, &symStart);
    if (sym && symStart == addr) {
        std::snprintf(out, outSize, "0x%08X<%s>", addr, sym);
    } else if (sym) {
        std::snprintf(out, outSize, "0x%08X<%s+0x%X>", addr, sym, addr - symStart);
    } else {
        std::snprintf(out, outSize, "0x%08X", addr);
    }
}

void DiagDumpRecentCalls(int afterSeconds) {
    if (afterSeconds < 0) {
        std::fprintf(stderr,
                     "[nsmbw] diag: crashed - last dispatched guest calls (newest first, called-from "
                     "is ctx->lr at dispatch time):\n");
    } else {
        std::fprintf(stderr,
                     "[nsmbw] diag: still running after %ds, last dispatched guest calls (newest first, "
                     "called-from is ctx->lr at dispatch time):\n",
                     afterSeconds);
    }
    const uint32_t next = DiagRecentCalls::g_next.load(std::memory_order_relaxed);
    const uint32_t count = std::min<uint32_t>(next, static_cast<uint32_t>(DiagRecentCalls::kCapacity));
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t slot = (next - 1 - i) % static_cast<uint32_t>(DiagRecentCalls::kCapacity);
        char calleeStr[96];
        char callerStr[96];
        DiagFormatAddress(DiagRecentCalls::g_addrs[slot], calleeStr, sizeof(calleeStr));
        DiagFormatAddress(DiagRecentCalls::g_lrs[slot], callerStr, sizeof(callerStr));
        std::fprintf(stderr, "  [%u] %s called-from %s\n", i, calleeStr, callerStr);
    }
    std::fflush(stderr);
}

#if defined(_WIN32)
// TEMPORARY diagnostic (same technique used to find func_801B4FE0/__OSReschedule earlier this
// session): suspend the main thread just long enough to read its native RIP/RSP, then resume it.
// DiagRecentCalls only sees InvokeIndirectCpu/registry dispatch - a hang built out of
// MKW_STATIC_TRANSLATED_CALL (a plain Entry(ctx) call, no bookkeeping) is invisible to it.
void DiagSampleMainThreadNativePc(HANDLE mainThread, int afterSeconds) {
    CONTEXT ctx{};
    ctx.ContextFlags = CONTEXT_CONTROL;
    if (::SuspendThread(mainThread) == static_cast<DWORD>(-1)) {
        std::fprintf(stderr, "[nsmbw] diag: still running after %ds - SuspendThread failed (%lu)\n",
                     afterSeconds, ::GetLastError());
        return;
    }
    const BOOL gotContext = ::GetThreadContext(mainThread, &ctx);
    ::ResumeThread(mainThread);
    if (!gotContext) {
        std::fprintf(stderr, "[nsmbw] diag: still running after %ds - GetThreadContext failed (%lu)\n",
                     afterSeconds, ::GetLastError());
        return;
    }
#if defined(_M_X64) || defined(__x86_64__)
    const uint64_t moduleBase = reinterpret_cast<uint64_t>(&__ImageBase);
    std::fprintf(stderr,
                 "[nsmbw] diag: still running after %ds - native RIP=0x%016llX RSP=0x%016llX "
                 "moduleBase=0x%016llX rvaFromBase=0x%llX\n",
                 afterSeconds, static_cast<unsigned long long>(ctx.Rip),
                 static_cast<unsigned long long>(ctx.Rsp), static_cast<unsigned long long>(moduleBase),
                 static_cast<unsigned long long>(ctx.Rip - moduleBase));
#endif
    std::fflush(stderr);
}
#endif

#if defined(_WIN32)
// Sampling profiler (NSMBW_PROFILE_SAMPLER=1, optional NSMBW_PROFILE_SAMPLER_OUT=<path>, default
// nsmbw_profile.txt in the working directory). A host thread suspends every other thread in the
// process about 1000 times a second, reads its RIP and resumes it, then buckets the sample by
// (thread, module, RVA). Every 10 s the window's histogram is appended to the file, newest window
// last, so a run that is killed from outside still leaves data, and a window can be picked that
// lies entirely inside a level. Translated guest functions are exported as func_<guest addr>, so
// `llvm-nm --defined-only NSMBWCompiled.exe` resolves an RVA (link VA - 0x140000000) to the guest
// function it came from without debug info. Samples inside ntdll/kernelbase wait calls are that
// thread's idle time. Costs nothing when the variable is unset.
void StartProfileSampler() {
    static const char* enabled = AURORA_ENV("NSMBW_PROFILE_SAMPLER");
    if (enabled == nullptr || *enabled == '\0' || *enabled == '0') return;
    const char* outEnv = AURORA_ENV("NSMBW_PROFILE_SAMPLER_OUT");
    const std::string outPath = (outEnv && *outEnv) ? outEnv : "nsmbw_profile.txt";
    std::thread([outPath] {
        ::SetThreadDescription(::GetCurrentThread(), L"nsmbw profile sampler");
        // Taken here, on the sampler thread: suspending oneself never returns.
        const DWORD selfTid = ::GetCurrentThreadId();
        std::fprintf(stderr, "[nsmbw] profile sampler: 1 kHz thread sampling, appending 10 s windows to %s\n", outPath.c_str());
        std::fflush(stderr);
        struct Sampled { DWORD tid; HANDLE handle; };
        std::vector<Sampled> threads;
        // One sample = a thread plus its call stack, leaf first (absolute addresses; converted to
        // module+RVA only when a window is written).
        constexpr int kMaxFrames = 16;
        struct Key {
            DWORD tid; uint8_t depth; uint64_t frames[kMaxFrames];
            bool operator==(const Key& o) const {
                return tid == o.tid && depth == o.depth && std::memcmp(frames, o.frames, depth * sizeof(uint64_t)) == 0;
            }
        };
        struct KeyHash {
            size_t operator()(const Key& k) const {
                uint64_t h = k.tid * 0x9E3779B97F4A7C15ull;
                for (int i = 0; i < k.depth; ++i) h = (h ^ k.frames[i]) * 0x100000001B3ull;
                return static_cast<size_t>(h);
            }
        };
        std::unordered_map<Key, uint32_t, KeyHash> counts;
        std::unordered_map<uint64_t, std::string> moduleNames;
        std::unordered_map<DWORD, std::string> threadNames;
        auto nameModule = [&](uint64_t base) -> const std::string& {
            auto it = moduleNames.find(base);
            if (it != moduleNames.end()) return it->second;
            char buf[MAX_PATH] = {};
            if (base != 0) ::GetModuleFileNameA(reinterpret_cast<HMODULE>(base), buf, sizeof(buf));
            const char* slash = std::strrchr(buf, '\\');
            return moduleNames.emplace(base, std::string(slash ? slash + 1 : (buf[0] ? buf : "?"))).first->second;
        };
        auto enumerateThreads = [&] {
            for (auto& t : threads) ::CloseHandle(t.handle);
            threads.clear();
            const DWORD pid = ::GetCurrentProcessId();
            HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
            if (snap == INVALID_HANDLE_VALUE) return;
            THREADENTRY32 te{}; te.dwSize = sizeof(te);
            for (BOOL ok = ::Thread32First(snap, &te); ok; ok = ::Thread32Next(snap, &te)) {
                if (te.th32OwnerProcessID != pid || te.th32ThreadID == selfTid) continue;
                HANDLE h = ::OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
                if (!h) continue;
                threads.push_back({te.th32ThreadID, h});
                if (!threadNames.count(te.th32ThreadID)) {
                    PWSTR desc = nullptr; std::string name;
                    if (SUCCEEDED(::GetThreadDescription(h, &desc)) && desc) {
                        for (PWSTR c = desc; *c; ++c) name.push_back(*c < 128 ? static_cast<char>(*c) : '?');
                        ::LocalFree(desc);
                    }
                    threadNames.emplace(te.th32ThreadID, name);
                }
            }
            ::CloseHandle(snap);
        };
        ::timeBeginPeriod(1);
        auto windowStart = std::chrono::steady_clock::now();
        auto lastEnumerate = windowStart - std::chrono::seconds(10);
        uint64_t windowSamples = 0; int windowIndex = 0;
        uint64_t windowStartFrames = g_viPresentedXfbFrames.load(std::memory_order_relaxed);
        for (;;) {
            const auto now = std::chrono::steady_clock::now();
            if (now - lastEnumerate >= std::chrono::seconds(2)) { enumerateThreads(); lastEnumerate = now; }
            for (auto& t : threads) {
                CONTEXT ctx{}; ctx.ContextFlags = CONTEXT_FULL;
                if (::SuspendThread(t.handle) == static_cast<DWORD>(-1)) continue;
                Key key{}; key.tid = t.tid;
                if (::GetThreadContext(t.handle, &ctx)) {
                    // Walk the stack with the x64 unwind tables (.pdata) - the same data exception
                    // dispatch uses - while the thread is still suspended. Nothing here allocates:
                    // the suspended thread may be holding the heap lock.
                    key.frames[key.depth++] = ctx.Rip;
                    while (key.depth < kMaxFrames) {
                        DWORD64 imageBase = 0;
                        PRUNTIME_FUNCTION fn = ::RtlLookupFunctionEntry(ctx.Rip, &imageBase, nullptr);
                        if (fn == nullptr) {
                            // Leaf function without unwind info: the return address is at [rsp].
                            if (ctx.Rsp == 0 || (ctx.Rsp & 7) != 0) break;
                            ctx.Rip = *reinterpret_cast<const DWORD64*>(ctx.Rsp);
                            ctx.Rsp += 8;
                        } else {
                            PVOID handlerData = nullptr; DWORD64 establisher = 0;
                            ::RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, ctx.Rip, fn, &ctx, &handlerData, &establisher, nullptr);
                        }
                        if (ctx.Rip == 0) break;
                        key.frames[key.depth++] = ctx.Rip;
                    }
                }
                ::ResumeThread(t.handle);
                if (key.depth != 0) ++counts[key];
            }
            ++windowSamples;
            if (now - windowStart >= std::chrono::seconds(10)) {
                std::vector<std::pair<Key, uint32_t>> rows(counts.begin(), counts.end());
                std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
                std::unordered_map<DWORD, uint32_t> perThread;
                for (const auto& r : rows) perThread[r.first.tid] += r.second;
                auto moduleOf = [](uint64_t addr) {
                    HMODULE hm = nullptr;
                    ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                         reinterpret_cast<LPCWSTR>(addr), &hm);
                    return reinterpret_cast<uint64_t>(hm);
                };
                if (FILE* f = std::fopen(outPath.c_str(), "a")) {
                    const double seconds = std::chrono::duration<double>(now - windowStart).count();
                    const uint64_t frames = g_viPresentedXfbFrames.load(std::memory_order_relaxed) - windowStartFrames;
                    std::fprintf(f, "== window %d: %llu sampling passes over %.1f s, %.1f presented frames/s, scene profile %u\n",
                                 windowIndex, static_cast<unsigned long long>(windowSamples), seconds,
                                 static_cast<double>(frames) / seconds, g_nsmbwCurrentSceneProfile);
                    for (const auto& [tid, n] : perThread)
                        std::fprintf(f, "thread %lu \"%s\" samples=%u\n", static_cast<unsigned long>(tid), threadNames[tid].c_str(), n);
                    size_t emitted = 0;
                    // "<count> tid=<tid> mod+0xrva<mod+0xrva<..." leaf first.
                    for (const auto& r : rows) {
                        if (emitted++ >= 20000) break;
                        std::fprintf(f, "%u tid=%lu ", r.second, static_cast<unsigned long>(r.first.tid));
                        for (int i = 0; i < r.first.depth; ++i) {
                            const uint64_t addr = r.first.frames[i];
                            const uint64_t base = moduleOf(addr);
                            std::fprintf(f, "%s%s+0x%llx", i ? "<" : "", nameModule(base).c_str(),
                                         static_cast<unsigned long long>(base ? addr - base : addr));
                        }
                        std::fputc('\n', f);
                    }
                    std::fclose(f);
                } else {
                    std::fprintf(stderr, "[nsmbw] profile sampler: cannot open %s (errno %d)\n", outPath.c_str(), errno);
                }
                std::fprintf(stderr, "[nsmbw] profile sampler: window %d written (%llu passes)\n", windowIndex, static_cast<unsigned long long>(windowSamples));
                std::fflush(stderr);
                counts.clear(); windowSamples = 0; ++windowIndex; windowStart = now;
                windowStartFrames = g_viPresentedXfbFrames.load(std::memory_order_relaxed);
            }
            ::Sleep(1);
        }
    }).detach();
}
#endif

void StartDiagWatchdog(std::atomic<bool>& finished) {
#if defined(_WIN32)
    HANDLE mainThreadHandle = nullptr;
    ::DuplicateHandle(::GetCurrentProcess(), ::GetCurrentThread(), ::GetCurrentProcess(),
                       &mainThreadHandle, 0, FALSE, DUPLICATE_SAME_ACCESS);
#endif
    std::thread([&finished
#if defined(_WIN32)
                 , mainThreadHandle
#endif
    ] {
        const auto start = std::chrono::steady_clock::now();
        for (int deadlineSeconds : {6, 15, 30}) {
            const auto deadline = start + std::chrono::seconds(deadlineSeconds);
            while (std::chrono::steady_clock::now() < deadline) {
                if (finished.load(std::memory_order_relaxed)) return;
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
            }
            if (finished.load(std::memory_order_relaxed)) return;
            DiagDumpRecentCalls(deadlineSeconds);
#if defined(_WIN32)
            if (mainThreadHandle) {
                DiagSampleMainThreadNativePc(mainThreadHandle, deadlineSeconds);
            }
#endif
        }
    }).detach();
}

#if defined(_WIN32)
// TEMPORARY diagnostic for investigating a deterministic native SIGSEGV reached after clearing
// the func_801AF710/func_801AF900 boot blockers - it's not a guest Memory::AccessViolation (those
// are already caught below), so it must be a raw native fault; this reports exactly where before
// the OS terminates the process, instead of a bare "Segmentation fault" with no address. Remove
// once that investigation is resolved.
LONG WINAPI DiagVectoredExceptionHandler(EXCEPTION_POINTERS* info) {
    if (info && info->ExceptionRecord &&
        info->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
        const auto* record = info->ExceptionRecord;
        const uint64_t faultAddr = record->NumberParameters >= 2
                                        ? static_cast<uint64_t>(record->ExceptionInformation[1])
                                        : 0;
        const uint64_t accessType = record->NumberParameters >= 1
                                         ? static_cast<uint64_t>(record->ExceptionInformation[0])
                                         : 0;
        const uint64_t rip = reinterpret_cast<uint64_t>(record->ExceptionAddress);
        const uint64_t moduleBase = reinterpret_cast<uint64_t>(&__ImageBase);
        std::fprintf(stderr,
                     "[nsmbw] diag: NATIVE ACCESS VIOLATION - accessType=%llu(0=read,1=write) "
                     "faultAddr=0x%016llX nativeRIP=0x%016llX rvaFromBase=0x%llX\n",
                     static_cast<unsigned long long>(accessType),
                     static_cast<unsigned long long>(faultAddr),
                     static_cast<unsigned long long>(rip),
                     static_cast<unsigned long long>(rip - moduleBase));
        std::fflush(stderr);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

} // namespace

// nsmbw_data's path for code that can't include runtime_config.h (it needs toml.hpp, which the
// native-override target has no include path for): the selector's Mario portrait, nsmbw_layout_patch.cpp.
std::filesystem::path NsmbwDataDirPath() { return NsmbwDataDir(); }

namespace {

// Fresh-state policy for every NSMBW launch (requested 2026-09-19, after a crashed run left the
// app in a state where it would not start again):
//
//  * The game's NAND save (title 00010004/534d4e50 = SMNP, the PAL disc) is KEPT by default since
//    2026-09-20: with the intro cutscene and the world map working, a persisted save lets a run
//    pick its file and go straight to the map instead of re-watching the cutscene every launch.
//    NSMBW_RESET_SAVE=1 deletes it for a run that needs the "save data created" first-boot path.
//  * Config.toml's video/window keys are put back to windowed 640x480 at 1x. The crashed run had
//    ended maximized/borderless at an 8x render scale, and those values are applied at startup.
//  * The shader/pipeline caches (nsmbw_data/Cache/*.db, SQLite with write-ahead logs) are wiped
//    ONLY if the previous run did not exit cleanly. That cache is what actually broke startup:
//    the abort left its WAL half-written and every later launch aborted inside pipeline prewarm
//    while loading it (Windows event log: 0xC0000409 in ucrtbase, right after "Using framebuffer
//    size"; a fresh Cache/ booted immediately). Wiping it unconditionally would cost a full shader
//    recompile and skipped draws on every launch, so a marker file records whether the last run
//    got through the boot prewarm: it is removed once the pipeline queue first drains (product
//    event hook), on a clean exit and on window close.
//
// This runs before aurora_initialize (which reads Config.toml) and before any guest code (which
// reads the NAND). Set NSMBW_KEEP_STATE=1 to skip all three for a run that should carry state over.
constexpr const char* kCrashMarkerName = ".last_run_unclean";
// Set once the marker is armed; cleared (file removed) by ClearCrashMarker.
std::string g_crashMarkerPath;

void ClearCrashMarker() noexcept {
    if (g_crashMarkerPath.empty()) return;
    std::error_code ec;
    std::filesystem::remove(g_crashMarkerPath, ec);
}

// Keeps the last few copies of the game's save so a crash while the game is writing it (or a
// corrupted file) cannot lose a whole playthrough. Runs once per launch, before anything can
// touch the save: copies wiimj2d.sav into <app data>/SaveBackups/ unless it is byte-identical to
// the newest backup, then deletes all but the newest kMaxSaveBackups. The names sort by time
// (wiimj2d_YYYYMMDD_HHMMSS.sav), so "newest" is just the largest name.
// Skipped for test runs (the self-test, NSMBW_KEEP_STATE): they rewrite the save constantly and
// would push the player's real backups out of the rotation.
void BackUpSaveFile() {
    if (AURORA_ENV("NSMBW_AUTO_PRESS_SELFTEST") != nullptr || AURORA_ENV("NSMBW_KEEP_STATE") != nullptr) {
        return;
    }
    constexpr size_t kMaxSaveBackups = 10;
    std::error_code ec;
    const auto appData = RuntimeConfigFile::ApplicationDataDirectory();
    const auto save = appData / "NAND" / "title" / "00010004" / kSaveTitleDir / "wiimj2d.sav";
    if (!std::filesystem::is_regular_file(save, ec) || std::filesystem::file_size(save, ec) == 0) {
        return;
    }
    const auto backupDir = appData / "SaveBackups";
    std::filesystem::create_directories(backupDir, ec);
    if (ec) {
        std::printf("[nsmbw] Save backup: cannot create %s (%s)\n", backupDir.string().c_str(),
                    ec.message().c_str());
        return;
    }

    std::vector<std::filesystem::path> backups;
    for (const auto& entry : std::filesystem::directory_iterator(backupDir, ec)) {
        const auto name = entry.path().filename().string();
        if (name.rfind("wiimj2d_", 0) == 0 && entry.path().extension() == ".sav") {
            backups.push_back(entry.path());
        }
    }
    std::sort(backups.begin(), backups.end());

    const auto readAll = [](const std::filesystem::path& p) {
        std::ifstream in(p, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    };
    if (!backups.empty() && readAll(backups.back()) == readAll(save)) {
        return;  // unchanged since the last backup
    }

    const std::time_t now = std::time(nullptr);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", &local);
    const auto target = backupDir / (std::string("wiimj2d_") + stamp + ".sav");
    std::filesystem::copy_file(save, target, std::filesystem::copy_options::skip_existing, ec);
    if (ec) {
        std::printf("[nsmbw] Save backup failed: %s\n", ec.message().c_str());
        return;
    }
    backups.push_back(target);
    std::sort(backups.begin(), backups.end());
    while (backups.size() > kMaxSaveBackups) {
        std::filesystem::remove(backups.front(), ec);
        backups.erase(backups.begin());
    }
    std::printf("[nsmbw] Save backup: %s (%zu kept)\n", target.string().c_str(), backups.size());
}

void ResetPersistentStateForCleanRun(const std::filesystem::path& cacheDir) {
    BackUpSaveFile();
    if (AURORA_ENV("NSMBW_KEEP_STATE") != nullptr) {
        std::printf("[nsmbw] NSMBW_KEEP_STATE set: keeping save, config and pipeline cache from the previous run.\n");
        return;
    }
    std::error_code ec;

    const auto saveDir = RuntimeConfigFile::ApplicationDataDirectory() / "NAND" / "title" / "00010004" / kSaveTitleDir;
    if (AURORA_ENV("NSMBW_RESET_SAVE") != nullptr && std::filesystem::exists(saveDir, ec)) {
        const auto removed = std::filesystem::remove_all(saveDir, ec);
        std::printf("[nsmbw] Reset: removed NSMBW NAND save (%llu entries) at %s\n",
                    static_cast<unsigned long long>(removed), saveDir.string().c_str());
    }

    // The render scale the F10 menu saved is kept (it is applied at startup in
    // InitializeAuroraWindow); only scales above 4x are pulled back, since the crash that motivated
    // this reset ended at 8x. Forcing 1x here made every launch render at native 640x456 no matter
    // what the menu said.
    // Only for test runs (the self-test, or NSMBW_RESET_WINDOW=1), which want consistent 640x480
    // windowed captures. A player's window/fullscreen choice is otherwise kept: resetting it on
    // every launch was an open release blocker (issues.md, 2026-09-27).
    // NSMBW_KEEP_WINDOW=1 keeps the configured display mode in a self-test run, for measurements that
    // depend on it (borderless 2560x1417 vs the 640x480 test window, 2026-10-21).
    const bool resetWindow =
        (AURORA_ENV("NSMBW_AUTO_PRESS_SELFTEST") != nullptr || AURORA_ENV("NSMBW_RESET_WINDOW") != nullptr) &&
        AURORA_ENV("NSMBW_KEEP_WINDOW") == nullptr;
    // The 4K preset (2160 / 528 rows = 4.0909, settings_overlay.cpp ScaleForHeight). The cap was 4.0
    // from the old "4x" preset, which rewrote a saved 4K to 4.0 on every launch (2026-11-15); the
    // margin absorbs Config.toml's 6-digit rounding ("4.09091").
    constexpr float kMaxStartupResolutionScale = 2160.0f / 528.0f + 0.01f;
    if (resetWindow) {
        bool wroteVideo = RuntimeConfigFile::SetDisplayMode("windowed") && RuntimeConfigFile::SetWindowSize(640u, 480u);
        if (RuntimeConfigFile::ResolutionMultiplier(1.0f) > kMaxStartupResolutionScale) {
            wroteVideo = RuntimeConfigFile::SetResolutionMultiplier(2160.0f / 528.0f) && wroteVideo;
        }
        std::printf("[nsmbw] Reset: Config.toml video/window keys -> windowed 640x480, render scale kept (%s)\n",
                    wroteVideo ? "ok" : "FAILED");
    } else if (RuntimeConfigFile::ResolutionMultiplier(1.0f) > kMaxStartupResolutionScale) {
        RuntimeConfigFile::SetResolutionMultiplier(2160.0f / 528.0f);
    }

    const auto marker = cacheDir / kCrashMarkerName;
    if (std::filesystem::exists(marker, ec)) {
        std::size_t removed = 0;
        for (const auto& entry : std::filesystem::directory_iterator(cacheDir, ec)) {
            const auto name = entry.path().filename().string();
            if (name.rfind("pipeline_cache.db", 0) == 0 || name.rfind("dawn_cache.db", 0) == 0) {
                if (std::filesystem::remove(entry.path(), ec)) ++removed;
            }
        }
        std::printf("[nsmbw] Reset: previous run did not exit cleanly - wiped %zu pipeline/shader cache file(s)\n", removed);
    }
    // Armed for this run; cleared by the atexit hook below on a clean exit.
    std::ofstream(marker.string()) << "1\n";
}

} // namespace

// NSMBW_LOG_SCHED_DISABLE=1: the scheduler-disable count (SelectThread returns early while it
// is non-zero) at each boot step, to find a stray write (USA bring-up, 2026-11-14).
void ProbeSchedulerDisableCount(const char* step) {
    if (std::getenv("NSMBW_LOG_SCHED_DISABLE") == nullptr) return;
    std::fprintf(stderr, "[nsmbw] scheduler disable count %s: 0x%08X\n", step,
                 Memory::Read32(NSMBW_VA(0x8042A9E0u)));
}

// The game is a DLL (NSMBWCompiled-<version>.dll) that the launcher, NSMBWCompiled.exe
// (nsmbw_launcher.cpp), loads and enters here. Everything below used to be main().
extern "C"
#ifdef _WIN32
__declspec(dllexport)
#else
__attribute__((visibility("default")))
#endif
int NsmbwGameMain() {
#ifdef _WIN32
    // Window/taskbar icon: SDL3 only takes an icon from the exe's resources when these hints name
    // one (they can be given as environment variables; set before aurora initializes SDL). Resource
    // 1 is the icon runtime/cmake/NsmbwProduct.cmake embeds when branding/nsmbw.ico exists; without
    // it SDL falls back to the default icon as before.
    _putenv("SDL_WINDOWS_INTRESOURCE_ICON=1");
    _putenv("SDL_WINDOWS_INTRESOURCE_ICON_SMALL=1");
#endif
    // Unbuffered so log order is trustworthy across an abnormal termination (abort() from an
    // uncaught exception does not flush buffered stdio) - needed to tell whether a crash happens
    // before or after other printf-based milestones instead of guessing from apparent line order.
    // Unbuffered made every fprintf one or more WriteFile calls, ~4 % of the game thread's samples
    // in 1-1 (profile 2026-09-27) and a visible hitch at every scene change that logs. So: 64 KB
    // buffers, flushed every 250 ms by a background thread (test scripts kill the process, which
    // would otherwise lose the tail of the log), on SIGABRT (where uncaught exceptions end) and in
    // the access-violation handler. NSMBW_UNBUFFERED_LOG=1 restores unbuffered output.
#ifdef NSMBW_RELEASE
    // Release builds link as a GUI program (no console window), so stdout/stderr would go nowhere.
    // Send them to nsmbw_data\NSMBWCompiled.log instead; it is what a bug report should attach.
    {
        std::error_code ec;
        std::filesystem::create_directories(NsmbwDataDir(), ec);
        const std::string logPath = (NsmbwDataDir() / "NSMBWCompiled.log").string();
        // One file handle for both streams. Opening the file twice ("w" for stdout, "a" for
        // stderr) gave each its own write position, so a stdout flush overwrote what stderr had
        // appended there: the [riivolution] and [dvd] lines vanished and a line began mid-way
        // (".arc (10816 bytes)", 2026-11-30). A duplicated handle shares the file position, so
        // each flush lands after the last one. freopen on stderr first gives it a valid stream
        // (a GUI program starts without one); _dup2 then points its descriptor at stdout's file.
        std::freopen(logPath.c_str(), "w", stdout);
        std::freopen(logPath.c_str(), "a", stderr);
        std::fflush(stdout);
#ifdef _WIN32
        _dup2(_fileno(stdout), _fileno(stderr));
#else
        dup2(fileno(stdout), fileno(stderr));
#endif
    }
#endif
    // Uncaught exceptions end here (abort); the summary goes after the message abort's caller printed.
    std::signal(SIGABRT, +[](int) {
        nsmbw_crash_summary::Print();
        std::fflush(nullptr);
    });
    if (AURORA_ENV("NSMBW_UNBUFFERED_LOG") != nullptr) {
        std::setvbuf(stdout, nullptr, _IONBF, 0);
        std::setvbuf(stderr, nullptr, _IONBF, 0);
    } else {
        static char outBuffer[1 << 16], errBuffer[1 << 16];
        std::setvbuf(stdout, outBuffer, _IOFBF, sizeof(outBuffer));
        std::setvbuf(stderr, errBuffer, _IOFBF, sizeof(errBuffer));
        std::thread([] {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                std::fflush(stdout);
                std::fflush(stderr);
            }
        }).detach();
    }
    {
        std::error_code ec;
        const auto cacheDir = NsmbwDataDir() / "Cache";
        std::filesystem::create_directories(cacheDir, ec);
        ResetPersistentStateForCleanRun(cacheDir);
        g_crashMarkerPath = (cacheDir / kCrashMarkerName).string();
        std::atexit(+[] { ClearCrashMarker(); });
        // Closing the window exits through ExitProcess, which never runs atexit handlers.
        g_beforeWindowCloseExit = +[] { ClearCrashMarker(); };
    }
#if defined(_WIN32)
    ::AddVectoredExceptionHandler(1, DiagVectoredExceptionHandler);
    // A native fault nobody handled. The vectored handler above also sees faults the guest-memory
    // handler then repairs, so the summary can't be printed there. The previous filter still runs.
    static LPTOP_LEVEL_EXCEPTION_FILTER previousFilter = nullptr;
    previousFilter = ::SetUnhandledExceptionFilter(+[](EXCEPTION_POINTERS* info) -> LONG {
        nsmbw_crash_summary::Print();
        return previousFilter != nullptr ? previousFilter(info) : EXCEPTION_CONTINUE_SEARCH;
    });
#else
    RuntimeSignals::InstallMemoryFaultHandler(&GuestFlat::HandleAccessViolation);
#endif
    // Confirmed the hard way: without this, InitializeDataSections()'s first memcpy into guest
    // memory is a raw access violation, since nothing has mapped that address space yet.
    // SystemBridge::Initialize() (system_bridge.cpp) does the same allocation, but bundled
    // together with a static-constructor loop hardcoded to MKW's own .ctors range - not reused
    // here for that reason (see RunGuestConstructors below for NSMBW's own version instead).
    Memory::Init(Memory::Config::WiiDefaults());

    // Publish the translated-function registry, as MKW's main.cpp does. Until this runs, every
    // indirect call's lookup skips its memo and takes the registry mutex, and the raw-dispatch fast
    // path for indirect branches (FindRawByAddressPtr) is off entirely. All registrations come from
    // static initializers, so everything is registered by now.
    try {
        TranslatedFunctionRegistry::Finalize();
        std::printf("[nsmbw] Translated-function registry finalized.\n");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[nsmbw] registry Finalize failed, continuing with slow lookups: %s\n", e.what());
    }

    std::printf("[nsmbw] Initializing embedded data sections...\n");
    InitializeDataSections();
    ProbeSchedulerDisableCount("after InitializeDataSections");
    SeedLowMemDefaults();
    ProbeSchedulerDisableCount("after SeedLowMemDefaults");
    // The disc (dvd_root) was checked by the launcher's setup screen (nsmbw_launcher_setup.cpp)
    // before this DLL was loaded; its disc ID is what chose this DLL.
    // Must precede the guest entry point. NSMBW's own DVDInit (0x801CAE70) inlines
    // __DVDFSInit, which latches OSBootInfo.FSTLocation once and early-returns when it reads
    // zero - so the FST has to be published before the guest starts, or every disc path lookup
    // fails for the rest of the run. This is MKW's DVDInit HLE, reused for its index build and
    // BuildAndPublishRuntimeFst(); its trailing __DVDFSInit call targets MKW's address and is
    // already guarded by a registry lookup, so it simply no-ops here.
    // The pause menu's Options button is a patched layout served from inside this DVDInit, so its
    // hook has to be registered first (registered after it on 2026-10-28, it never ran).
    nsmbw_layout_patch::Register();
    DVDInit_8015EA1C();
    ProbeSchedulerDisableCount("after DVDInit");
    // Riivolution <memory> patches that write data (2026-11-30): after the DOL's data is in RAM
    // and before the guest runs, as Riivolution does on a Wii. Writes to code are skipped.
    RuntimeRiivolution::ApplyMemoryPatches();
    nsmbw_crash_summary::Prepare();
    if (!nsmbw_crash_summary::ConfirmModsWithSkippedCode()) std::exit(0);

    // NSMBW's own boot sequence draws its Wii Remote strap warning as its first real content -
    // MKW's black "WiiCompiled" title card (meant to cover the brief gap before guest rendering
    // starts) was instead covering that warning screen and then disappearing over it partway
    // through. See settings_overlay::DisableStartupScreen's own comment for why this is an
    // opt-out rather than a change to the card's default behavior.
    settings_overlay::DisableStartupScreen();
    // Per-context action bindings (rebind capture reads events) and controller glyphs for the
    // in-text button icons; both driven by the overlay's per-frame event batch and F10 menu.
    settings_overlay::SetProductEventHook(+[](const AuroraEvent* events) noexcept {
        // The crash marker only guards the boot-time pipeline prewarm (the 2026-09-19 abort was
        // inside it, reading a cache a killed run had left half-written). Once that queue has
        // drained, a later crash or force-kill says nothing about the cache, and wiping it then
        // cost the next launch a full recompile: every run_nsmbw.ps1 test run started cold.
        static bool prewarmMarkerCleared = false;
        static uint32_t hookFrames = 0;
        if (!prewarmMarkerCleared && ++hookFrames > 60 && aurora_get_queued_pipeline_count() == 0) {
            prewarmMarkerCleared = true;
            ClearCrashMarker();
        }
        nsmbw_controls::HandleEvents(events);
        nsmbw_button_glyphs::HandleEvents(events);
        // NSMBW_RES_SCALE_SWITCH=<scale>@<seconds>[,...]: change the render scale live, timed from the
        // first level entered after the world map (profile 3 then 5; the title is also 5). Same call as
        // the options menu, but saves nothing and needs no keyboard focus, for testing a mid-level
        // resolution change. Entries must be in time order.
        static const char* resSwitch = AURORA_ENV("NSMBW_RES_SCALE_SWITCH");
        if (resSwitch != nullptr && *resSwitch != '\0') {
            static bool sawMap = false;
            static std::optional<std::chrono::steady_clock::time_point> levelStart;
            sawMap = sawMap || g_nsmbwCurrentSceneProfile == 3u;
            if (sawMap && !levelStart && g_nsmbwCurrentSceneProfile == 5u) {
                levelStart = std::chrono::steady_clock::now();
            }
            float scale = 0.f;
            float seconds = 0.f;
            if (levelStart && std::sscanf(resSwitch, "%f@%f", &scale, &seconds) == 2 &&
                std::chrono::duration<float>(std::chrono::steady_clock::now() - *levelStart).count() >= seconds) {
                std::fprintf(stderr, "[nsmbw] NSMBW_RES_SCALE_SWITCH: scale %.2f at %.0f s\n", scale, seconds);
                VISetFrameBufferScale(scale);
                const char* comma = std::strchr(resSwitch, ',');
                resSwitch = comma != nullptr ? comma + 1 : nullptr;
            }
        }
        // NSMBW_LOG_INTERP: every 2 s, why presented FPS is below the interpolation target - frames
        // sealed without slots because the game frame ran late (lateSealDrops), too few draws
        // matched (framesLowMatch) or the command stream could not be replayed (framesReplayUnsafe).
        static const bool logInterp = AURORA_ENV("NSMBW_LOG_INTERP") != nullptr;
        if (logInterp) {
            static auto last = std::chrono::steady_clock::now();
            static AuroraFrameInterpolationDiagnostics prev{};
            const auto now = std::chrono::steady_clock::now();
            if (now - last >= std::chrono::seconds(2)) {
                last = now;
                AuroraFrameInterpolationDiagnostics d{};
                aurora_get_frame_interpolation_diagnostics(&d);
                AuroraPresentTiming t{};
                aurora_get_present_timing(&t);
                static uint64_t prevGameFrames = 0;
                static uint64_t prevHist[4]{};
                const uint64_t gameFrames = g_viPresentedXfbFrames.load(std::memory_order_relaxed);
                uint64_t hist[4];
                for (int i = 0; i < 4; ++i) hist[i] = g_viRetracesPerFrame[i].load(std::memory_order_relaxed);
                std::fprintf(stderr, "[nsmbw][interp] game frames/s=%.1f retraces per frame 0:%llu 1:%llu 2:%llu 3+:%llu\n",
                             static_cast<double>(gameFrames - prevGameFrames) / 2.0,
                             static_cast<unsigned long long>(hist[0] - prevHist[0]),
                             static_cast<unsigned long long>(hist[1] - prevHist[1]),
                             static_cast<unsigned long long>(hist[2] - prevHist[2]),
                             static_cast<unsigned long long>(hist[3] - prevHist[3]));
                prevGameFrames = gameFrames;
                for (int i = 0; i < 4; ++i) prevHist[i] = hist[i];
                {
                    extern std::atomic<uint64_t> g_schedulerIdleSleepNanos;
                    extern std::atomic<uint64_t> g_schedulerIdleWakeups;
                    const uint64_t idle = g_schedulerIdleSleepNanos.exchange(0, std::memory_order_relaxed);
                    const uint64_t wakeups = g_schedulerIdleWakeups.exchange(0, std::memory_order_relaxed);
                    std::fprintf(stderr,
                                 "[nsmbw][interp]   game thread idle (spare time): %.0f ms per 2 s (%.0f%%), %.0f idle wakeups/s\n",
                                 idle / 1e6, idle / 2e7, wakeups / 2.0);
                    // New pipelines compiled in this window and how many are still queued: a scene
                    // whose models pop in late while these are non-zero is waiting on shader compiles
                    // (draws whose pipeline isn't ready are skipped, aurora_set_skip_unready_pipelines).
                    extern std::atomic<uint64_t> g_viPacedPresents;
                    extern std::atomic<uint64_t> g_viAnchorBumps;
                    extern std::atomic<uint64_t> g_viAnchorLeadSumNanos;
                    extern std::atomic<uint64_t> g_viAnchorLeadMaxNanos;
                    const uint64_t paced = g_viPacedPresents.exchange(0);
                    const uint64_t bumps = g_viAnchorBumps.exchange(0);
                    const uint64_t leadSum = g_viAnchorLeadSumNanos.exchange(0);
                    const uint64_t leadMax = g_viAnchorLeadMaxNanos.exchange(0);
                    std::fprintf(stderr,
                                 "[nsmbw][interp]   paced presents: %llu per 2 s, anchor bumped %llu, anchor lead avg %.1f ms max %.1f ms\n",
                                 static_cast<unsigned long long>(paced), static_cast<unsigned long long>(bumps),
                                 paced != 0 ? static_cast<double>(leadSum) / static_cast<double>(paced) / 1e6 : 0.0,
                                 static_cast<double>(leadMax) / 1e6);
                    static uint32_t prevCreated = 0;
                    const AuroraStats* stats = aurora_get_stats();
                    const uint32_t created = stats != nullptr ? stats->createdPipelines : 0;
                    std::fprintf(stderr, "[nsmbw][interp]   pipelines: %u compiled, %u queued\n", created - prevCreated,
                                 aurora_get_queued_pipeline_count());
                    prevCreated = created;
                }
                {
                    uint64_t drainTotal = 0, drainMax = 0;
                    aurora_consume_fifo_drain_wait(&drainTotal, &drainMax);
                    std::fprintf(stderr, "[nsmbw][interp]   fifo drain wait for worker: %.1f ms per 2 s, longest %.2f ms\n",
                                 drainTotal / 1e6, drainMax / 1e6);
                }
                for (int k = 0; k < 2; ++k) {
                    uint64_t v[5];
                    for (int i = 0; i < 5; ++i) v[i] = g_viFrameTiming[k][i].exchange(0, std::memory_order_relaxed);
                    if (v[0] == 0) continue;
                    std::fprintf(stderr,
                                 "[nsmbw][interp]   %s frames: %llu, production avg %.2f ms max %.2f ms, end_frame avg %.2f ms max %.2f ms\n",
                                 k == 0 ? "kept-up" : "late", static_cast<unsigned long long>(v[0]),
                                 v[1] / 1000.0 / v[0], v[3] / 1000.0, v[2] / 1000.0 / v[0], v[4] / 1000.0);
                }
                std::fprintf(stderr,
                             "[nsmbw][interp] scene=%u target=%u slots=%u/%u fps=%.1f effective=%.1f p95=%.2fms | "
                             "sealed+%llu late+%llu lowmatch+%llu unsafe+%llu reductions+%llu | last: match %u/%u eligible=%u replaySafe=%u\n",
                             g_nsmbwCurrentSceneProfile, d.targetFps, d.activeSamples, d.targetSamples, t.framesPerSecond,
                             t.effectiveFramesPerSecond, t.p95FrameTimeMs,
                             static_cast<unsigned long long>(d.framesSealed - prev.framesSealed),
                             static_cast<unsigned long long>(d.lateSealDrops - prev.lateSealDrops),
                             static_cast<unsigned long long>(d.framesLowMatch - prev.framesLowMatch),
                             static_cast<unsigned long long>(d.framesReplayUnsafe - prev.framesReplayUnsafe),
                             static_cast<unsigned long long>(d.slotReductions - prev.slotReductions), d.matches,
                             d.candidates, d.eligible, d.replaySafe);
                prev = d;
            }
        }
    });
    settings_overlay::SetProductControllerMenuHook(+[]() noexcept {
        nsmbw_controls::DrawMenu();
        nsmbw_button_glyphs::DrawSettingsMenu();
    });
    // F10: the options menu drawn with the game's own pause-menu art (Shift+F10: the F10 bar).
    nsmbw_options_menu::Register();

    std::printf("[nsmbw] Opening window...\n");
    AuroraInfo auroraInfo{};
    const bool windowOpened = InitializeAuroraWindow(auroraInfo);
    if (windowOpened) {
        // FatalMissingGuestTarget (nsmbw_runtime_shims.cpp) calls std::exit() directly on the
        // crash path this milestone actually hits - atexit() is what makes that path (not just
        // this function's own normal/catch returns below) still shut aurora down cleanly.
        std::atexit(+[] { aurora_shutdown(); });
        std::printf("[nsmbw] Window open (backend=%d, %ux%u). Clearing a few frames...\n",
                    static_cast<int>(auroraInfo.backend), auroraInfo.windowSize.width,
                    auroraInfo.windowSize.height);
        // Just enough frames to be visible on screen for a moment before guest code runs (and,
        // right now, crashes) - no real GX rendering yet, so there's nothing to draw beyond aurora's
        // own clear color.
        for (int frame = 0; frame < 120; ++frame) {
            aurora_update();
            if (aurora_begin_frame()) {
                aurora_end_frame();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
        // Apply the saved F10 settings, as MKW's main.cpp does: frame interpolation target, audio
        // volume/mute, display mode, skip-unready-pipelines. NSMBW never called this, so a saved
        // "180 FPS" stayed off until re-selected in the menu (developer report, 2026-09-27; a
        // NSMBW_LOG_INTERP run logged target=0 with Config.toml saying 180) and the saved volume
        // was ignored. After the frames above, so aurora has discovered the controllers.
        settings_overlay::InitializeRuntimeSettings();
    } else {
        std::fprintf(stderr, "[nsmbw] aurora_initialize did not produce a window; continuing without one.\n");
    }

    // Must precede any guest GX call - see the declaration above and GXManage.cpp for why.
    GXInitShadowRegisterIds();

    // The strap / controller-information skip lives in projects/nsmbw/native/nsmbw_skip_boot_screens.cpp
    // (it replaced the NSMBW_AUTO_SKIP_STRAP flag-only experiment, which still showed both screens).

    InitializePersistentCpuContext();
    CpuContext& cpu = GetPersistentCpuContext();
    SeedCpuContext(cpu);

    // Mirrors main.cpp's own init order (Initialize() right after SeedCpuContext, before
    // CpuContextScope) - confirmed missing here: NSMBW's real main() spawns its game-loop thread
    // via OSCreateThread/OSResumeThread (see the shard-level fix in func_800CA080/func_801B5270),
    // which needs a live GuestFiberManager to create the host fiber that thread actually runs on.
    // Without this, every Fiber::GuestFiberManager::IsInitialized() guard in the OS thread HLE
    // silently no-ops, so the new thread's fiber was never created at all - a separate, compounding
    // gap on top of the OSCreateThread/OSResumeThread guest-address mismatch (this product's shared
    // os_thread.cpp hooks are registered at MKW's link addresses, not NSMBW's).
    Fiber::GuestFiberManager::Initialize();
    ProbeSchedulerDisableCount("after fiber init");

    CpuContextScope cpuScope(&cpu);

    // Deliberately NOT run here any more. main.dol's .ctors and the four REL _prolog()s all
    // write guest BSS, and NSMBW's own __start (0x80004050) calls __init_data (0x80004250) which
    // memsets BSS clean at 0x80004600 - so anything initialized before the entry point was wiped
    // before main ever saw it. Proven with a watchpoint on fProfListMg_c::m_data_p (0x8042A698):
    // d_profileNP's _prolog set it to 0x8076A828, then func_80004600 zeroed it, and fBase_make
    // later virtual-called through the null list. They now run from the 0x80004040 hook in
    // projects/nsmbw/native/nsmbw_guest_ctor_hook.cpp, which sits after __init_data and
    // immediately before __start calls main (0x800CA080).

    std::printf("[nsmbw] Invoking entry point 0x%08X...\n", kNsmbwEntryAddress);
    // FatalMissingGuestTarget (an unimplemented HLE call) already exits cleanly on its own - this
    // catches the other two ways guest execution can end early: an out-of-bounds/MMIO guest
    // memory access, and any other host-side exception, matching main.cpp's own two catch blocks
    // for the same reasons (so a Phase 6 boot crash is diagnosable output, not a raw libc++abi
    // "terminating due to uncaught exception" abort).
    std::atomic<bool> diagFinished{false};
    StartDiagWatchdog(diagFinished);
#if defined(_WIN32)
    StartProfileSampler();
#endif
    try {
        InvokeIndirectCpu(kNsmbwEntryAddress, &cpu);
        diagFinished.store(true, std::memory_order_relaxed);
    } catch (const Memory::AccessViolation& ex) {
        diagFinished.store(true, std::memory_order_relaxed);
        DiagDumpRecentCalls(-1); // TEMPORARY - see DiagRecentCalls's comment in abi_bridge.h. -1
                                 // marks this as a crash-triggered dump, not a watchdog timeout one.
        std::ostringstream details;
        details << "addr=0x" << std::hex << std::uppercase << ex.address()
                << " len=0x" << ex.length() << std::dec << std::nouppercase
                << " reason=" << ex.reason();
        RuntimeCrash::WriteCrashArtifacts("access_violation", details.str(), nullptr);
        ShowRuntimeFatalPopup("a guest memory access was out of bounds", details.str());
        std::fprintf(stderr, "[nsmbw] guest memory access violation: %s\n", details.str().c_str());
        return 1;
    } catch (const std::exception& ex) {
        diagFinished.store(true, std::memory_order_relaxed);
        RuntimeCrash::WriteCrashArtifacts("exception", ex.what(), nullptr);
        ShowRuntimeFatalPopup("a runtime exception occurred", ex.what());
        std::fprintf(stderr, "[nsmbw] runtime exception: %s\n", ex.what());
        return 1;
    }

    std::printf("[nsmbw] Entry point returned; r3=0x%08X\n", cpu.gpr[3]);
    return 0;
}
