// Native override for 0x801BE010, a one-line leaf that just returns the guest global at
// 0x8042AB4C (kViRetraceCountAddr - r13-0x4E34, matching this project's sda_base) - i.e. it's
// NSMBW's "read the current VI retrace tick" accessor.
//
// Found while chasing func_801AF710's boot stall, right after the disk-ID-check fix
// (nsmbw_disk_id_check_sync.cpp) cleared the previous blocker: func_801AF710 calls this twice and
// spins (`bl 0x801be010; ...; bl 0x801be010; subf r0,r24,r3; cmpwi r0,1; blt back`) until the
// delta between two reads is >=1 - a "wait for at least one VI retrace tick to pass" idiom. Same
// root cause as the SelectThread bug this session already fixed: the retrace count only actually
// advances from inside SelectThread's own idle loop (which polls VI_HLE_PollRetrace), and this is
// a tight spin with no yield point, so it never reaches that idle loop no matter how long it runs.
//
// Fix: pump one VI_HLE_PollRetrace() call every time this specific accessor is read, so time
// visibly advances for whoever's polling it - the general fix for this whole class of "wait for
// the tick to move" loop (not particular to func_801AF710; anything else reading ticks through
// this same accessor benefits too), consistent with the SelectThread fix's own approach of running
// VI's real retrace-advance logic rather than inventing a fake counter increment.
#include "nsmbw_va.h"  // NSMBW_VA / NSMBW_FUNC: guest addresses are PAL rev 1, mapped per version
#include "hle_stubs.h"
#include <aurora/env.hpp>
#include "fiber_manager.h"
#include "ppc_runtime.h"
#include "abi_bridge.h"
#include "memory.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// Keyboard input used to be polled here and injected as "just pressed" edges into
// EGG::CoreController::downTrigger. Since 2026-09-20 real samples go through KPADRead instead
// (nsmbw_kpad_overrides.cpp), which also gives held/release state; this file only pumps VI,
// prints the boot-time fader diagnostics, and drives the opt-in self-test presses.
extern "C" uint32_t g_nsmbwCurrentSceneProfile;
extern "C" uint32_t g_nsmbwSelfTestPressBits;
// Published for aurora-side diagnostics (see aurora-main/lib/internal.hpp).
extern "C" uint32_t g_nsmbwCurrentViTick;
extern "C" int NsmbwP1CharacterGet();         // nsmbw_p1_character.cpp
extern "C" bool NsmbwP1CharacterSet(int ch);  // nsmbw_p1_character.cpp
uint32_t g_nsmbwCurrentViTick = 0;

namespace {
constexpr uint32_t kWpadButtonA = 1u << 11;
// Sideways-remote "screen right" is the remote's DOWN bit (see nsmbw_kpad_overrides.cpp).
constexpr uint32_t kWpadScreenRight = 1u << 2;
constexpr uint32_t kWpadButton2 = 1u << 8;
constexpr uint32_t kWpadMinus = 1u << 12;

// DIAGNOSTIC (temporary): NSMBW_WATCH_WMOBJ. The world map's teardown (func_808DC2D0, after the
// wipe-out into a level) deletes the 56-byte object at *(0x8099FDFC) through its vtable and
// crashes because the vtable word reads 0, although its constructor (0x80103BD0) wrote
// 0x80321BD0 there. This samples that word once per VI tick and reports the tick where it
// changes, plus the scene, to bracket what overwrote it.
void NsmbwWatchWmObject() {
    static const bool enabled = AURORA_ENV("NSMBW_WATCH_WMOBJ") != nullptr;
    if (!enabled) return;
    static uint32_t lastObj = 0, lastVtable = 0xFFFFFFFFu;
    uint32_t obj = 0, vtable = 0xFFFFFFFFu;
    Memory::TryRead32(NSMBW_VA(0x8099FDFCu), obj);
    if (obj != 0) Memory::TryRead32(obj, vtable);
    if (obj != lastObj || vtable != lastVtable) {
        uint32_t tick = 0;
        Memory::TryRead32(NSMBW_VA(0x8042AB4Cu), tick);
        std::fprintf(stderr, "[nsmbw][wmobj] tick=%u scene=%u obj=0x%08X vtable=0x%08X (was obj=0x%08X vtable=0x%08X)\n",
                     tick, g_nsmbwCurrentSceneProfile, obj, vtable, lastObj, lastVtable);
        std::fflush(stderr);
        lastObj = obj; lastVtable = vtable;
    }
}

void NsmbwDiagWatch() {
    NsmbwWatchWmObject();

    // NSMBW_LOG_COIN: dCoin_c::execute (0x8008DED0, called from d_basesNP 0x80830720) steps the
    // shared coin angle every frame; m_frame @ r13-0x5812 = 0x8042A16E, m_shapeAngle.y @
    // r13-0x5820+2 = 0x8042A162. Static coins with a frozen value here = execute not running.
    static const bool logCoin = AURORA_ENV("NSMBW_LOG_COIN") != nullptr;
    static int coinTicks = 0;
    if (logCoin && (++coinTicks % 60) == 0) {
        uint32_t frame = 0, angleY = 0;
        try {
            frame = Memory::Read8(NSMBW_VA(0x8042A16Eu));
            angleY = Memory::Read16(NSMBW_VA(0x8042A162u));
        } catch (...) {}
        CpuContext* liveCtx = TryGetCpuContext();
        std::fprintf(stderr, "[nsmbw][coin] thread=%08X gqr3=%08X scene=%u m_frame=%u m_shapeAngle.y=0x%04X\n",
                     Fiber::GuestFiberManager::GetCurrentGuestThread(), liveCtx ? liveCtx->gqr[3] : 0xDEADu, g_nsmbwCurrentSceneProfile, frame, angleY);
    }

    // NSMBW_DUMP_PROFILES: once the profile table exists, print fProfile entries 596-598
    // (AC_BG_WATER / AC_BG_LAVA / AC_BG_POISON, index = position in PROFILE_NAME_e with BOOT = 0)
    // as {mpClassInit, mExecuteOrder, mDrawOrder}. fProfListMg_c::m_data_p @ 0x8042A698.
    static const bool dumpProfiles = AURORA_ENV("NSMBW_DUMP_PROFILES") != nullptr;
    static bool profilesDumped = false;
    if (dumpProfiles && !profilesDumped) {
        uint32_t list = 0;
        Memory::TryRead32(NSMBW_VA(0x8042A698u), list);
        if (list != 0) {
            profilesDumped = true;
            for (uint32_t id = 594; id <= 600; ++id) {
                uint32_t prof = 0, init = 0, orders = 0;
                Memory::TryRead32(list + id * 4u, prof);
                if (prof != 0) {
                    Memory::TryRead32(prof, init);
                    Memory::TryRead32(prof + 4u, orders);
                }
                if (id == 600) {
                    // AC_BG_WATER's two m3d::proc_c vtables (stored by its ctor, 0x807B40A0).
                    for (uint32_t vt : {NSMBW_VA(0x80950C28u), NSMBW_VA(0x80950C48u)}) {
                        uint32_t w[8] = {};
                        for (int i = 0; i < 8; ++i) Memory::TryRead32(vt + 4u * i, w[i]);
                        std::fprintf(stderr, "[nsmbw][profile] vtable 0x%08X: %08X %08X %08X %08X %08X %08X %08X %08X%c", vt,
                                     w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], 10);
                    }
                }
                std::fprintf(stderr, "[nsmbw][profile] id=%u profile=0x%08X classInit=0x%08X exec=%u draw=%u\n", id, prof,
                             init, orders >> 16, orders & 0xFFFFu);
            }
        }
    }

    // DEBUG (NSMBW_DUMP_LIGHTTEX=<dir>): 300 ticks into the world map, save the first four light
    // textures (32x32 RGBA8 EFB copies at 0x80F67700 + n*0x13E0 on the World 2 map) as raw GX-tiled
    // bytes. Needs NSMBW_DEBUG_READBACK_SMALL_COPIES so the GPU copies land in RAM.
    {
        static const char* dumpDir = AURORA_ENV("NSMBW_DUMP_LIGHTTEX");
        static int mapTicks = 0;
        static bool dumped = false;
        mapTicks = g_nsmbwCurrentSceneProfile == 3u ? mapTicks + 1 : 0;
        if (dumpDir && !dumped && mapTicks == 300) {
            dumped = true;
            for (uint32_t i = 0; i < 4; ++i) {
                const uint32_t addr = NSMBW_VA(0x80F67700u) + i * 0x13E0u;
                char path[512];
                std::snprintf(path, sizeof(path), "%s/lighttex_%u_%08X.bin", dumpDir, i, addr);
                if (FILE* f = std::fopen(path, "wb")) {
                    for (uint32_t o = 0; o < 4096; ++o) std::fputc(Memory::Read8(addr + o), f);
                    std::fclose(f);
                }
            }
            std::fprintf(stderr, "[nsmbw][lighttex] dumped 4 light textures to %s\n", dumpDir);
        }
    }

    // Every-30-ticks dump of fader / scene globals from the black-screen investigation (settled).
    // Off unless NSMBW_LOG_HEARTBEAT is set: three unbuffered writes per heartbeat were measurable
    // frame time (NSMBW_PROFILE_SAMPLER, 2026-09-23).
    static const bool heartbeatEnabled = AURORA_ENV("NSMBW_LOG_HEARTBEAT") != nullptr;
    static int heartbeatCount = 0;
    if (heartbeatEnabled && (++heartbeatCount % 30) == 0) {

        // dScCrsin_c::m_isDispOff (0x8042A490) - DISPROVEN as the black-screen cause:
        // exhaustively scanned main.dol + all 4 RELs (fully relocated) for every
        // r13-relative load AND every lis+{addi,ori} absolute-address construction of
        // this exact address - zero reads found anywhere, only the 3 known writers
        // (dScRestartCrsin_c::startTitle x1, reStartPeachCastle x1, and a third
        // dInfo_c::startGame-calling helper at 0x800BB8D0). It's write-only in this
        // build regardless of what its doc comment says. Kept here only as a settled
        // negative result, not a live lead.
        std::printf("[nsmbw][diag] dScCrsin_c::m_isDispOff=%u (write-only, not the cause)\n",
            Memory::Read8(NSMBW_VA(0x8042A490u)));

        // Real lead: dFader_c::calc() (0x800B0B00, disassembled offline) reads its
        // static current-fader pointer from r13-0x5260 = 0x8042A720, then dispatches
        // to that object's vtable slot 7 (offset 0x1C). mFaderBase_c::getStatus()
        // (0x8016DE50: `lwz r3,4(r3); blr`) confirms mStatus lives at object+4.
        // EStatus: OPAQUE=0 (screen fully blacked out), HIDDEN=1, FADE_IN=2, FADE_OUT=3
        // (NSMBW-Decomp include/game/mLib/m_fader_base.hpp). startTitle calls
        // dFader_c::setFader(FADER_FADE) right before the m_isDispOff writes above -
        // if the fader is stuck at OPAQUE, that alone produces a pure black screen
        // regardless of what's actually being rendered underneath.
        uint32_t faderPtr = 0;
        Memory::TryRead32(NSMBW_VA(0x8042A720u), faderPtr);
        uint32_t faderStatus = 0xFFFFFFFFu;
        if (faderPtr != 0) {
            Memory::TryRead32(faderPtr + 4u, faderStatus);
        }
        std::printf("[nsmbw][diag] dFader_c::mFader=0x%08X mStatus=%u (0=OPAQUE 1=HIDDEN 2=FADE_IN 3=FADE_OUT)\n",
            faderPtr, faderStatus);

        // dScene_c::preExecute() (0x800E1CD0, disassembled offline, matches
        // NSMBW-Decomp source/dol/bases/d_scene.cpp line-for-line) reads m_isAutoFadeIn
        // via `lbz r0, -0x6F34(r13)` = address 0x80428A4C. This is the ONE global that
        // decides whether the "fader OPAQUE" auto-fade-in branch can even be taken -
        // if it's false, dScCrsin_c must be manually calling startFadeIn itself
        // (matching the doc'd "unless m_isAutoFadeIn is false, in which case the fade-in
        // must be started manually" design) and something in that manual path is what's
        // actually stuck. If it's true, preExecute's auto-fade-in check should already
        // be firing every frame while OPAQUE - meaning the REAL block is upstream of it,
        // in the `isProcControlFlag(ROOT_DISABLE_EXECUTE)` early-return this same
        // function has (skips the fade-in check entirely while the scene's child
        // actors/archives haven't finished being created) - a full pipeline hang, not a
        // fader-specific one.
        std::printf("[nsmbw][diag] dScene_c::m_isAutoFadeIn=%u\n", Memory::Read8(NSMBW_VA(0x80428A4Cu)));
    }

    // SELF-TEST ONLY, opt-in via NSMBW_AUTO_PRESS_SELFTEST: hand KPADRead one frame of "A held"
    // once a second for the first NSMBW_AUTO_PRESS_TICKS (default 4000) ticks, so an unattended
    // run gets past every button-gated wait (strap / controller-info skip, the save-data-created
    // dialog, the title) without a physical key. It goes through the same KPAD sample path as a
    // real key, so it does not test a separate code path. NSMBW_AUTO_PRESS_STOP_SCENE=<profile>
    // stops the presses once that scene is active so a run can park on it.
    if (AURORA_ENV("NSMBW_AUTO_PRESS_SELFTEST") != nullptr) {
        static const long stopScene = [] {
            const char* v = AURORA_ENV("NSMBW_AUTO_PRESS_STOP_SCENE");
            return v ? static_cast<long>(std::strtoul(v, nullptr, 10)) : -1L;
        }();
        static const int pressWindowTicks = [] {
            const char* v = AURORA_ENV("NSMBW_AUTO_PRESS_TICKS");
            // 4000, not 1200: with the strap skip (nsmbw_skip_boot_screens.cpp) a 1200-tick window
            // ran out at file select on 2026-09-27 (both input paths); 4000 reached 1-1 in ~30 s.
            return v ? static_cast<int>(std::strtol(v, nullptr, 10)) : 4000;
        }();
        static int diagAutoPressTick = 0;
        ++diagAutoPressTick;
        const bool parked = stopScene >= 0 && g_nsmbwCurrentSceneProfile == static_cast<uint32_t>(stopScene);
        // On the world map a resumed save starts Mario on the start node, one step left of 1-1,
        // so tap screen-right early in each map visit and hold the periodic A presses off for the
        // first NSMBW_AUTO_PRESS_MAP_RIGHT_TICKS (default 90) ticks; A alone never leaves the node.
        static const int mapRightTicks = [] {
            const char* v = AURORA_ENV("NSMBW_AUTO_PRESS_MAP_RIGHT_TICKS");
            return v ? static_cast<int>(std::strtol(v, nullptr, 10)) : 90;
        }();
        static int mapTicks = 0;
        const bool onMap = g_nsmbwCurrentSceneProfile == 3u;
        mapTicks = onMap ? mapTicks + 1 : 0;
        // A short tap (ticks 30..33 of the map visit): holding the direction for longer put the
        // map into its free-look mode ("Back to Mario" overlay, lvl8_t150.png) instead of moving.
        // Repeated every 120 ticks: a single early tap was sometimes swallowed (the map was not
        // accepting input yet) and the run parked on the start node pressing 2 forever. On a file
        // with only 1-1 open the path to the right ends at 1-1, so extra taps cannot overshoot.
        // NSMBW_AUTO_PRESS_NO_MAP_TAPS=1 leaves them out: the taps go on while parked on the map
        // (NSMBW_AUTO_PRESS_STOP_SCENE=3 only stops the 2 / A presses) and walked the Items menu's
        // cursor to the right in the menu-mouse tests (2026-12-12; they bypass the action bindings,
        // so NSMBW_LOG_CONTROLS doesn't show them).
        static const bool noMapTaps = AURORA_ENV("NSMBW_AUTO_PRESS_NO_MAP_TAPS") != nullptr;
        const bool tapRight = !noMapTaps && onMap && mapTicks >= 30 && ((mapTicks - 30) % 120) < 4;
        const bool walkingRight = onMap && (mapTicks <= mapRightTicks || ((mapTicks - 30) % 120) < 40);
        // In a level entered from the map, hold right + 2 (a running jump over the first Goomba)
        // for ticks 120..600 of the visit (2 pulsed), so the first coins of 1-1 come on screen.
        static bool visitedMap = false;
        static int levelTicks = 0;
        visitedMap = visitedMap || onMap;
        const bool inLevel = visitedMap && g_nsmbwCurrentSceneProfile == 5u;
        levelTicks = inLevel ? levelTicks + 1 : 0;
        // NSMBW_AUTO_PRESS_STOP_IN_LEVEL: no presses at all once in a level entered from the map, so
        // a script can pause and use the menu without the walk or periodic A/2 interfering (the
        // walk killed Mario in 1-1 and returned to the map before the pause, 2026-09-28).
        static const bool stopInLevel = AURORA_ENV("NSMBW_AUTO_PRESS_STOP_IN_LEVEL") != nullptr;
        if (stopInLevel && inLevel) {
            g_nsmbwSelfTestPressBits = 0;
            return;
        }
        // NSMBW_AUTO_PRESS_MAP_MINUS_TICK=<n>: hold - for ticks n..n+5 of the first map visit (opens
        // Select World), for scripted runs of that menu; a keyboard press from a script needs the
        // window in the foreground, which Windows does not reliably grant (2026-10-21).
        static const int mapMinusTick = [] {
            const char* v = AURORA_ENV("NSMBW_AUTO_PRESS_MAP_MINUS_TICK");
            return v ? static_cast<int>(std::strtol(v, nullptr, 10)) : -1;
        }();
        static bool mapMinusDone = false;
        if (mapMinusTick >= 0 && onMap && !mapMinusDone && mapTicks >= mapMinusTick) {
            if (mapTicks < mapMinusTick + 6) {
                g_nsmbwSelfTestPressBits |= kWpadMinus;
            } else {
                g_nsmbwSelfTestPressBits &= ~kWpadMinus;
                mapMinusDone = true;
                std::fprintf(stderr, "[nsmbw][diag] self-test: pressed - on the world map (tick %d)\n", mapTicks);
            }
        }
        const bool walkInLevel = inLevel && levelTicks >= 120 && levelTicks < 600;
        const bool jumpHeld = walkInLevel && ((levelTicks / 30) % 2) == 0; // re-press 2 every second
        if (tapRight || walkInLevel) {
            g_nsmbwSelfTestPressBits |= kWpadScreenRight | (jumpHeld ? kWpadButton2 : 0u);
        } else {
            g_nsmbwSelfTestPressBits &= ~(kWpadScreenRight | (inLevel ? kWpadButton2 : 0u));
        }
        // On the map A opens free-look ("Back to Mario" overlay); 2 is what enters a level.
        const uint32_t pressBit = onMap ? kWpadButton2 : kWpadButtonA;
        if (parked || walkingRight) {
            g_nsmbwSelfTestPressBits &= ~(kWpadButtonA | kWpadButton2);
        } else if (diagAutoPressTick <= pressWindowTicks && (diagAutoPressTick % 60) == 0) {
            // Outside the map, alternate A and 2: the file-select screen sometimes ignored A alone
            // and the run parked there (developer had to step in, 2026-09-26).
            const bool useTwo = onMap || ((diagAutoPressTick / 60) % 2) == 1;
            g_nsmbwSelfTestPressBits |= useTwo ? kWpadButton2 : kWpadButtonA;
            std::fprintf(stderr, "[nsmbw][diag] self-test: synthesized %s press (tick=%d)\n", useTwo ? "2" : "A", diagAutoPressTick);
            std::fflush(stderr);
        }
    }
}
// NSMBW_WATCH_WRITE=<hex guest address>: poll one guest word every VI tick and log each change
// with the tick, scene and the most recent guest calls (DiagRecentCalls ring). Translated code
// writes guest memory through host pointers, so a store cannot be trapped directly; this finds
// the frame a word is clobbered in. Added for d_profileNP's dYesNoWindow MainMsgIDs table, whose
// entries 12..15 (0x8076A628..0x8076A637) read back garbage although the REL file is intact.
void NsmbwWatchWrite() {
    static const uint32_t addr = [] {
        const char* v = AURORA_ENV("NSMBW_WATCH_WRITE");
        return v ? static_cast<uint32_t>(std::strtoul(v, nullptr, 16)) : 0u;
    }();
    if (addr == 0) return;
    static bool have = false;
    static uint32_t last = 0;
    uint32_t cur = 0;
    if (!Memory::TryRead32(addr, cur)) return;
    if (have && cur == last) return;
    uint32_t w1 = 0, w2 = 0, w3 = 0;
    Memory::TryRead32(addr + 4u, w1);
    Memory::TryRead32(addr + 8u, w2);
    Memory::TryRead32(addr + 12u, w3);
    std::fprintf(stderr,
                 "[nsmbw][watch] 0x%08X: 0x%08X -> 0x%08X (next words 0x%08X 0x%08X 0x%08X) at tick %u scene %u; "
                 "recent guest calls (newest last):\n",
                 addr, last, cur, w1, w2, w3, g_nsmbwCurrentViTick, g_nsmbwCurrentSceneProfile);
    const uint32_t next = DiagRecentCalls::g_next.load(std::memory_order_relaxed);
    for (uint32_t i = 24; i > 0; --i) {
        const uint32_t slot = (next - i) % static_cast<uint32_t>(DiagRecentCalls::kCapacity);
        std::fprintf(stderr, "[nsmbw][watch]   0x%08X from lr 0x%08X\n", DiagRecentCalls::g_addrs[slot],
                     DiagRecentCalls::g_lrs[slot]);
    }
    have = true;
    last = cur;
}

// NSMBW_LOG_BGPARAM=1 (or =<n> for every n ticks): once a second, the level's visible rectangle in world units
// (dBgParameter_c::ms_Instance_p at 0x8042A0E0; mPos at +0x38, mSize at +0x40, per the decomp's
// d_bg_parameter.hpp). For the ultrawide work: this is what the game's actor spawning uses as
// "the screen".
void NsmbwLogBgParam() {
    static const bool enabled = AURORA_ENV("NSMBW_LOG_BGPARAM") != nullptr;
    static const uint32_t every = [] { const char* v = AURORA_ENV("NSMBW_LOG_BGPARAM"); return v && std::atoi(v) > 1 ? uint32_t(std::atoi(v)) : 60u; }();
    if (!enabled || g_nsmbwCurrentViTick % every != 0u) return;
    uint32_t p = 0;
    if (!Memory::TryRead32(NSMBW_VA(0x8042A0E0u), p) || p == 0 || !Memory::Contains(p, 0x80)) return;
    std::fprintf(stderr, "[nsmbw][bgparam] tick %u scene %u inst=%08X pos=(%.3f,%.3f) size=(%.3f,%.3f) m48=%.3f\n",
                 g_nsmbwCurrentViTick, g_nsmbwCurrentSceneProfile, p, Memory::ReadFloat32(p + 0x38),
                 Memory::ReadFloat32(p + 0x3C), Memory::ReadFloat32(p + 0x40), Memory::ReadFloat32(p + 0x44),
                 Memory::ReadFloat32(p + 0x48));
}

// NSMBW_DUMP_WMCAM=1 (diagnostic, 2026-11-20): on the world map, once a second, every float field of
// dWCamera_c (m_instance 0x8042A564; class not decompiled, 0x4f8+ bytes) that changed since the last
// dump - to find the camera position and its limits for the 21:9 clamp.
void NsmbwDumpWmCam() {
    static const bool on = AURORA_ENV("NSMBW_DUMP_WMCAM") != nullptr;
    // Free-look limits: when free-look starts (0x8092D620) the camera stores its allowed offset range
    // at +0x658 (min x) / +0x664 (max x), relative to the focus x (+0x4BC) minus the current offset
    // (+0x6A4). Logged once per change as absolute camera x limits, with the world (dScWMap_c::m_WorldNo)
    // and sub-map (m_SceneNo) - the table for the 21:9 map clamp.
    if (on && g_nsmbwCurrentSceneProfile == 3u) {
        uint32_t cam = 0, wm = 0;
        if (Memory::TryRead32(NSMBW_VA(0x8042A564u), cam) && cam != 0) {
            const float mn = Memory::ReadFloat32(cam + 1624), mx = Memory::ReadFloat32(cam + 1636);
            static float lastMn = 0, lastMx = 0;
            if ((mn != lastMn || mx != lastMx) && (mn != 0.0f || mx != 0.0f)) {
                lastMn = mn; lastMx = mx;
                const float base = Memory::ReadFloat32(cam + 1212) - Memory::ReadFloat32(cam + 1700);
                Memory::TryRead32(NSMBW_VA(0x8042A52Cu), wm);
                const float baseZ = Memory::ReadFloat32(cam + 1220) - Memory::ReadFloat32(cam + 1708);
                const float mnz = Memory::ReadFloat32(cam + 1632), mxz = Memory::ReadFloat32(cam + 1644);
                std::fprintf(stderr, "[nsmbw][wmlimits] world %u scene %u: camera x %.1f .. %.1f z %.1f .. %.1f (focus %.1f, box %.1f %.1f)%c",
                             (wm >> 16) & 0xFFu, (wm >> 8) & 0xFFu, base + mn, base + mx, baseZ + std::fmin(mnz, mxz),
                             baseZ + std::fmax(mnz, mxz), base, mn, mx, 10);
            }
        }
    }
    if (!on || g_nsmbwCurrentSceneProfile != 3u || (g_nsmbwCurrentViTick % 60u) != 0) return;
    uint32_t cam = 0;
    if (!Memory::TryRead32(NSMBW_VA(0x8042A564u), cam) || cam == 0) return;
    static uint32_t last[0x140] = {};
    std::string line;
    char buf[64];
    for (uint32_t i = 0; i < 0x140; ++i) {
        uint32_t w = 0;
        Memory::TryRead32(cam + 4 * i, w);
        if (w != last[i]) {
            last[i] = w;
            float f;
            std::memcpy(&f, &w, 4);
            if (std::isfinite(f) && std::fabs(f) < 1e7f && std::fabs(f) > 1e-4f) {
                std::snprintf(buf, sizeof(buf), " +%03X=%.2f", 4 * i, f);
                line += buf;
            }
        }
    }
    uint32_t mode = 0, actor = 0;
    Memory::TryRead32(cam + 1540, mode);
    Memory::TryRead32(cam + 1520, actor);
    float bb[12];
    for (int k = 0; k < 12; ++k) { uint32_t w = 0; Memory::TryRead32(cam + 1624 + 4 * k, w); std::memcpy(&bb[k], &w, 4); }
    std::fprintf(stderr, "[nsmbw][wmcam] cam=%08X tick %u mode %u box +658: %.1f %.1f %.1f %.1f %.1f %.1f | %.1f %.1f %.1f %.1f %.1f %.1f:%s%c", cam,
                 g_nsmbwCurrentViTick, mode, bb[0], bb[1], bb[2], bb[3], bb[4], bb[5], bb[6], bb[7], bb[8], bb[9], bb[10], bb[11], line.c_str(), 10);
}

// NSMBW_DEBUG_MAP_WORLD=<1..9> (test only, 2026-11-21): 200 frames into the first world map, reload
// the map in that world the way the Add/Drop reload does (dInfo_c +0x3C world / +0x40 sub-map, then
// the game-over "back to map" state 0x809218B0), since Select World presses skip worlds in scripts.
void NsmbwDebugMapWorld() {
    static int world = 0, sub = 0; // "<world>[.<sub-map>]", sub-map 0-based (dScWMap_c::m_SceneNo)
    static const bool parsed = [] { const char* v = AURORA_ENV("NSMBW_DEBUG_MAP_WORLD"); if (v) std::sscanf(v, "%d.%d", &world, &sub); return true; }();
    (void)parsed;
    static bool done = false;
    static int frames = 0;
    if (done || world < 1 || world > 9 || g_nsmbwCurrentSceneProfile != 3u || ++frames < 200) return;
    done = true;
    uint32_t info = 0;
    if (!Memory::TryRead32(NSMBW_VA(0x8042A25Cu), info) || info == 0) return;
    Memory::Write32(info + 0x3C, static_cast<uint32_t>(world - 1));
    Memory::Write32(info + 0x40, static_cast<uint32_t>(sub));
    CpuContext* ctx = CurrentCpuContext();
    const CpuContext saved = *ctx;
    InvokeDirectCpu<NSMBW_VA(0x809218B0u)>(ctx);
    *ctx = saved;
    std::fprintf(stderr, "[nsmbw][diag] map world -> %d.%d%c", world, sub, 10);
}

// NSMBW_DEBUG_WARP=<world>-<level>[:<area>[:<entrance>]] (1-based world/level/area as the game
// shows them, entrance as in the course file): test only. While a course intro (CRSIN, scene 7)
// runs, overwrite dInfo_c::m_startGameInfo (0x80315E90: +5 entrance, +6 area, +12/+14 world, +13/+15 level,
// d_info.hpp) so the course that loads is that one - e.g. "3-2:2:1" for World 3-2's underground
// area. Added 2026-11-19 to check the zone-edge tiles where the developer saw the cut.
void NsmbwDebugWarp() {
    static int world = -1, level = 0, area = 1, entrance = 0;
    static bool parsed = false;
    if (!parsed) {
        parsed = true;
        if (const char* v = AURORA_ENV("NSMBW_DEBUG_WARP")) {
            if (std::sscanf(v, "%d-%d:%d:%d", &world, &level, &area, &entrance) < 2) world = -1;
        }
    }
    if (world < 1) return;
    // During the course intro, or as soon as one is requested (dScene_c::m_nextScene, the high half of
    // the word at 0x80428A40, = 7): the hook does not always run while the intro loads.
    uint32_t next = 0;
    Memory::TryRead32(NSMBW_VA(0x80428A40u), next);
    if (g_nsmbwCurrentSceneProfile != 7u && (next >> 16) != 7u) return;
    for (const uint32_t info : {NSMBW_VA(0x80315E90u), NSMBW_VA(0x80374060u)}) { // dInfo_c / dScRestartCrsin_c::m_startGameInfo
        Memory::Write8(info + 5, static_cast<uint8_t>(entrance));
        Memory::Write8(info + 6, static_cast<uint8_t>(area - 1));
        Memory::Write8(info + 12, static_cast<uint8_t>(world - 1));
        Memory::Write8(info + 13, static_cast<uint8_t>(level - 1));
        Memory::Write8(info + 14, static_cast<uint8_t>(world - 1)); // mWorld2 / mLevel2
        Memory::Write8(info + 15, static_cast<uint8_t>(level - 1));
    }
    static bool logged = false;
    if (!logged) {
        logged = true;
        std::fprintf(stderr, "[nsmbw][diag] warp: course %d-%d area %d entrance %d%c", world, level, area, entrance, 10);
    }
}

// NSMBW_DEBUG_GOTO=<area>:<entrance>@<frames> (area 1-based, entrance id as in the course file): test
// only. That many frames into the first course after a world map, change scene the way a pipe does,
// through dNext_c::simpleChangeScene(file, nextGoto, fader) (0x800D0120; dNext_c::m_instance at
// 0x8042A2A0, from the call at 0x807D1AC4), so a scripted run reaches a sub-area. With
// NSMBW_DEBUG_WARP this reaches e.g. World 3-3's pipe room (area 3, entrance 4). Added 2026-11-19.
void NsmbwDebugGoto() {
    static int area = -1, entrance = 0, frames = 300;
    static bool parsed = false, done = false, sawMap = false;
    static int levelFrames = 0;
    if (!parsed) {
        parsed = true;
        if (const char* v = AURORA_ENV("NSMBW_DEBUG_GOTO")) {
            if (std::sscanf(v, "%d:%d@%d", &area, &entrance, &frames) < 2) area = -1;
        }
    }
    if (area < 1 || done) return;
    if (g_nsmbwCurrentSceneProfile == 3u) { sawMap = true; levelFrames = 0; return; }
    if (!sawMap || g_nsmbwCurrentSceneProfile != 5u) return;
    if (++levelFrames < frames) return;
    done = true;
    CpuContext* ctx = CurrentCpuContext();
    const CpuContext saved = *ctx;
    ctx->gpr[3] = MemoryInline::FlatRead32(NSMBW_VA(0x8042A2A0u));
    ctx->gpr[4] = static_cast<uint32_t>(area - 1);
    ctx->gpr[5] = static_cast<uint32_t>(entrance);
    ctx->gpr[6] = 0;
    InvokeDirectCpu<NSMBW_VA(0x800D0120u)>(ctx);
    *ctx = saved;
    std::fprintf(stderr, "[nsmbw][diag] goto: area %d entrance %d at level frame %d%c", area, entrance, frames, 10);
}

// NSMBW_DEBUG_P1_LIVES=<n>: test only. 60 frames into the first course after a world map, set Mario's
// lives (daPyMng_c::mRest[PLAYER_TYPE_MARIO], 0x80355190 in NSMBW-Decomp syms.txt) to n, so a run with
// n = 1 and no input reaches the game-over screen. Added 2026-11-25 to check gameOver.arc per language.
void NsmbwDebugP1Lives() {
    static const long lives = [] {
        const char* v = AURORA_ENV("NSMBW_DEBUG_P1_LIVES");
        return v ? std::strtol(v, nullptr, 10) : -1L;
    }();
    static bool done = false, sawMap = false;
    static int levelFrames = 0;
    if (lives < 0 || done) return;
    if (g_nsmbwCurrentSceneProfile == 3u) { sawMap = true; levelFrames = 0; return; }
    if (!sawMap || g_nsmbwCurrentSceneProfile != 5u || ++levelFrames < 60) return; // nsmbw-va: not an address
    done = true;
    Memory::Write32(NSMBW_VA(0x80355190u), static_cast<uint32_t>(lives));
    std::fprintf(stderr, "[nsmbw][diag] p1 lives -> %ld%c", lives, 10);
}


// NSMBW_DEBUG_P1_CHARACTER=<0..3> (0 Mario, 1 Luigi, 2 Blue Toad, 3 Yellow Toad): sets player 1's
// character 300 frames (5 s) into the first world map, through the same setter as the F10 option
// (nsmbw_p1_character.cpp: swaps with the slot that had it), so a scripted run tests the real path
// without keyboard focus - including the map reload, which only happens when the map player was
// already built (on the map's first frame it isn't yet). Only once, so a later change is not undone.
void NsmbwDebugP1Character() {
    static const long want = [] {
        const char* v = AURORA_ENV("NSMBW_DEBUG_P1_CHARACTER");
        return v ? std::strtol(v, nullptr, 10) : -1L;
    }();
    // Optional "@<frames>": map frames to wait (default 300), counted over all map visits, so a script
    // can change world first (Add/Drop reload test, 2026-11-19).
    static const int waitFrames = [] {
        const char* v = AURORA_ENV("NSMBW_DEBUG_P1_CHARACTER");
        const char* at = v ? std::strchr(v, '@') : nullptr;
        return at ? static_cast<int>(std::strtol(at + 1, nullptr, 10)) : 300; // nsmbw-va: not an address
    }();
    static bool done = false;
    static int mapFrames = 0;
    if (done || want < 0 || want > 3 || g_nsmbwCurrentSceneProfile != 3u) return;
    if (++mapFrames < waitFrames) return;
    done = true;
    const int before = NsmbwP1CharacterGet();
    const bool ok = NsmbwP1CharacterSet(static_cast<int>(want));
    std::fprintf(stderr, "[nsmbw][diag] P1 character %d -> %ld on the world map: %s\n", before, want, ok ? "set" : "refused");
}
// NSMBW_DEBUG_P1_POWERUP=<power-up>@<ticks>: <ticks> VI ticks into the first level after a world
// map, give player 1 a pending power change, as a power-up pickup does (writes
// dAcPy_c::mPowerupCopy2, +5344; executeChangeInit compares it with mPowerup, +4240, next frame).
// <power-up> is PLAYER_POWERUP_e: 0 small, 1 mushroom, 2 fire, 3 mini, 4 propeller, 5 penguin, 6 ice.
// For 90 ticks after that it logs dActor_c::mExecStopReq (r13 - 22952) and the word around it: with
// the game's freeze the request has 0x0F set during the change, with F10 "Power-up freeze" off it
// should stay clear (nsmbw_power_up_freeze.cpp). Test-only; does nothing when unset.
void NsmbwDebugP1Powerup() {
    static long powerup = -1;
    static long atTicks = 0;
    static bool parsed = false;
    if (!parsed) {
        parsed = true;
        if (const char* v = AURORA_ENV("NSMBW_DEBUG_P1_POWERUP")) {
            char* end = nullptr;
            powerup = std::strtol(v, &end, 10);
            atTicks = (end && *end == '@') ? std::strtol(end + 1, nullptr, 10) : 120;
            if (powerup < 0 || powerup > 6) powerup = -1;
        }
    }
    if (powerup < 0) return;
    static bool seenMap = false;
    static bool done = false;
    static long levelTicks = 0;
    static long logTicks = -1;
    static uint32_t player = 0;
    if (g_nsmbwCurrentSceneProfile == 3u) seenMap = true;
    if (!seenMap || g_nsmbwCurrentSceneProfile != 5u) return;
    ++levelTicks;
    constexpr uint32_t kExecStopReq = NSMBW_VA(0x80429FD8u); // dActor_c::mExecStopReq (u8)
    if (logTicks >= 0 && logTicks < 90) {
        uint32_t word = 0;
        Memory::TryRead32(kExecStopReq & ~3u, word);
        const uint32_t req = (word >> (8u * (3u - (kExecStopReq & 3u)))) & 0xFFu; // big-endian byte
        uint32_t powerNow = 0;
        Memory::TryRead32(player + 4240, powerNow); // daPlBase_c::mPowerup
        std::fprintf(stderr, "[nsmbw][diag] power change +%ld: mExecStopReq=0x%02X (word 0x%08X) mPowerup=%u\n", logTicks, req, word, powerNow);
        ++logTicks;
    }
    if (done || levelTicks < atTicks) return;
    done = true;
    CpuContext* ctx = CurrentCpuContext();
    const CpuContext saved = *ctx;
    ctx->gpr[3] = 0;
    InvokeDirectCpu<NSMBW_VA(0x8005F900u)>(ctx); // daPyMng_c::getPlayer(0)
    player = ctx->gpr[3];
    *ctx = saved;
    uint32_t now = 0;
    if (player == 0 || !Memory::TryRead32(player + 4240, now)) {
        std::fprintf(stderr, "[nsmbw][diag] P1 power-up: no player 1 at tick %u\n", g_nsmbwCurrentViTick);
        return;
    }
    Memory::Write32(player + 5344, static_cast<uint32_t>(powerup));
    logTicks = 0;
    std::fprintf(stderr, "[nsmbw][diag] P1 power-up %u -> %ld at tick %u (player 0x%08X)\n", now, powerup,
                 g_nsmbwCurrentViTick, player);
}

// NSMBW_LOG_CAMERA_Y=1: in a course, one line each time the camera's top edge changes, with exact
// floats: dBgParameter_c mPos.y (+0x3C) and mSize.y (+0x44) - what the actor spawner truncates to
// tiles - and dBg_c's own camera y (+0x8FE8C) and offset (+0x9001C) used by 0x8007E0E0. Test-only.
void NsmbwLogCameraY() {
    static const bool on = AURORA_ENV("NSMBW_LOG_CAMERA_Y") != nullptr;
    if (!on || g_nsmbwCurrentSceneProfile != 5u) return;
    const uint32_t bgp = MemoryInline::FlatRead32(NSMBW_VA(0x8042A0E0u)); // dBgParameter_c::ms_Instance_p
    const uint32_t bg = MemoryInline::FlatRead32(NSMBW_VA(0x8042A0B0u));  // dBg_c::m_bg_p
    if (bgp == 0 || bg == 0) return;
    const float y = MemoryInline::FlatReadFloat32(bgp + 0x3Cu), h = MemoryInline::FlatReadFloat32(bgp + 0x44u);
    static float lastY = 0, lastH = 0;
    static int lines = 0;
    if ((y == lastY && h == lastH) || lines >= 400) return;
    lastY = y;
    lastH = h;
    ++lines;
    // Zone entry (0x801567EC..0x80156840) sets pos.y = bgp[+92] (or a constant) + bgp[+124].
    std::fprintf(stderr, "[nsmbw][camy] tick %u: pos.y %.6f size.y %.6f; dBg y %.6f off %.6f; bgp +88 %.6f +92 %.6f +120 %.6f +124 %.6f\n",
                 g_nsmbwCurrentViTick, y, h, MemoryInline::FlatReadFloat32(bg + 0x8FE8Cu),
                 MemoryInline::FlatReadFloat32(bg + 0x9001Cu), MemoryInline::FlatReadFloat32(bgp + 88u),
                 MemoryInline::FlatReadFloat32(bgp + 92u), MemoryInline::FlatReadFloat32(bgp + 120u),
                 MemoryInline::FlatReadFloat32(bgp + 124u));
    // The camera's y limit is its height + dBg +0x9003C; zone entry (0x801565B0) sets that to
    // +0x9004C + t * (+0x9005C - +0x9004C).
    // The camera's height there is 224 * (1 / +0x9000C) (+0x9000C = 1/zoom); it keeps width and height at
    // +0x8FE70 / +0x8FE74 (0x8007A7A8).
    const float inv = MemoryInline::FlatReadFloat32(bg + 0x9000Cu), camH = MemoryInline::FlatReadFloat32(bg + 0x8FE74u);
    uint32_t invBits, hBits;
    std::memcpy(&invBits, &inv, 4);
    std::memcpy(&hBits, &camH, 4);
    std::fprintf(stderr, "[nsmbw][camy]   dBg +0x90038 %.6f +0x9003C %.6f +0x9004C %.6f +0x9005C %.6f; +0x9000C %.9g (%08X) cam w %.6f h %.6f (%08X)\n",
                 MemoryInline::FlatReadFloat32(bg + 0x90038u), MemoryInline::FlatReadFloat32(bg + 0x9003Cu),
                 MemoryInline::FlatReadFloat32(bg + 0x9004Cu), MemoryInline::FlatReadFloat32(bg + 0x9005Cu), inv, invBits,
                 MemoryInline::FlatReadFloat32(bg + 0x8FE70u), camH, hBits);
}

// NSMBW_DEBUG_P1_POS=<x>,<y>@<ticks>: <ticks> VI ticks into the first level after a world map (the
// same count as NSMBW_DEBUG_P1_POWERUP, so a NSMBW_DEBUG_GOTO before it is included), move player 1
// to (x, y) in course-file units (Reggie's: y grows downwards; the game's y is its negative), then
// log player 1's position every 10 ticks for 360 ticks. dBaseActor_c::mPos is at +0xAC (x, y, z
// floats). Test-only, to reach a spot a script can't platform to (World 2-2's sky zone, issue 13);
// does nothing when unset.
void NsmbwDebugP1Pos() {
    static double x = 0, y = 0;
    static long atTicks = -1;
    static bool parsed = false;
    if (!parsed) {
        parsed = true;
        if (const char* v = AURORA_ENV("NSMBW_DEBUG_P1_POS")) {
            long t = 120;
            if (std::sscanf(v, "%lf,%lf@%ld", &x, &y, &t) >= 2) atTicks = t;
        }
    }
    if (atTicks < 0) return;
    static bool seenMap = false, done = false;
    static long levelTicks = 0, logTicks = -1;
    if (g_nsmbwCurrentSceneProfile == 3u) seenMap = true;
    if (!seenMap || g_nsmbwCurrentSceneProfile != 5u) return;
    ++levelTicks;
    const auto playerOne = [] {
        CpuContext* ctx = CurrentCpuContext();
        const CpuContext saved = *ctx;
        ctx->gpr[3] = 0;
        InvokeDirectCpu<NSMBW_VA(0x8005F900u)>(ctx); // daPyMng_c::getPlayer(0)
        const uint32_t p = ctx->gpr[3];
        *ctx = saved;
        return p;
    };
    if (logTicks >= 0 && logTicks < 360) {
        if (logTicks % 10 == 0) {
            const uint32_t p = playerOne();
            uint32_t px = 0, py = 0;
            if (p != 0 && Memory::TryRead32(p + 0xAC, px) && Memory::TryRead32(p + 0xB0, py)) {
                float fx, fy;
                std::memcpy(&fx, &px, 4);
                std::memcpy(&fy, &py, 4);
                // The camera rectangle: dBgParameter_c::ms_Instance_p (0x8042A0E0) mPos +0x38, mSize +0x40
                // (d_bg_parameter.hpp), in file units with y negated.
                const uint32_t bgp = MemoryInline::FlatRead32(NSMBW_VA(0x8042A0E0u));
                float cx = 0, cy = 0, cw = 0, ch = 0;
                if (bgp != 0) {
                    cx = MemoryInline::FlatReadFloat32(bgp + 0x38u);
                    cy = MemoryInline::FlatReadFloat32(bgp + 0x3Cu);
                    cw = MemoryInline::FlatReadFloat32(bgp + 0x40u);
                    ch = MemoryInline::FlatReadFloat32(bgp + 0x44u);
                }
                std::fprintf(stderr, "[nsmbw][diag] P1 pos +%ld: x=%.1f y=%.1f (file y %.1f); camera file x %.1f..%.1f y %.1f..%.1f (pos.y %.6f size.y %.6f)\n",
                             logTicks, fx, fy, -fy, cx, cx + cw, -cy, -cy + ch, cy, ch);
            }
        }
        ++logTicks;
    }
    if (done || levelTicks < atTicks) return;
    const uint32_t p = playerOne();
    if (p == 0) {
        done = true;
        std::fprintf(stderr, "[nsmbw][diag] P1 pos: no player 1 at tick %u\n", g_nsmbwCurrentViTick);
        return;
    }
    // The game clamps the player to the camera's edges every frame (daPlBase_c::calcSideLimitMultL/R),
    // so a jump past the screen only reaches its edge. Hold the target each tick (the camera follows
    // the clamped player) for 300 ticks (the tick pump can run twice per game frame, so a read-back
    // can see this hook's own write before the game clamps it).
    static long holdTicks = 0;
    uint32_t rx = 0;
    float cur = 0;
    if (Memory::TryRead32(p + 0xAC, rx)) std::memcpy(&cur, &rx, 4);
    const float fx = static_cast<float>(x), fy = static_cast<float>(-y);
    if (holdTicks >= 300) {
        done = true;
        logTicks = 0;
        std::fprintf(stderr, "[nsmbw][diag] P1 moved to file (%.0f, %.0f) after %ld ticks at tick %u (x now %.1f)\n",
                     x, y, holdTicks, g_nsmbwCurrentViTick, cur);
        return;
    }
    ++holdTicks;
    uint32_t wx, wy, zero = 0;
    std::memcpy(&wx, &fx, 4);
    std::memcpy(&wy, &fy, 4);
    Memory::Write32(p + 0xAC, wx);
    Memory::Write32(p + 0xB0, wy);
    Memory::Write32(p + 0xEC, zero); // dActor_c mSpeed.y (+0xEC): no fall while held
}
} // namespace

extern "C" void NsmbwDumpScnObjs();
extern "C" void NsmbwP1CharacterTick();      // nsmbw_p1_character.cpp
extern "C" void NsmbwPracticeTick();         // nsmbw_practice.cpp
extern "C" void NsmbwZonePillarboxTick();    // nsmbw_zone_pillarbox.cpp
extern "C" void NsmbwWmShrinkFreeLook();     // nsmbw_wm_camera_limits.cpp
extern "C" void NsmbwWmZoomTick(bool onMap);  // nsmbw_wm_camera_limits.cpp

extern "C" void nsmbw_tick_read_pump_801be010(CpuContext* ctx)
{
    VI_HLE_PollRetrace(ctx);
    NsmbwDiagWatch();
    NsmbwDebugP1Character();
    NsmbwDebugWarp();
    NsmbwDebugGoto();
    NsmbwDebugP1Pos();
    NsmbwLogCameraY();
    NsmbwDebugP1Lives();
    NsmbwDebugMapWorld();
    NsmbwZonePillarboxTick();
    NsmbwDumpWmCam();
    if (g_nsmbwCurrentSceneProfile == 3u) NsmbwWmShrinkFreeLook();
    NsmbwWmZoomTick(g_nsmbwCurrentSceneProfile == 3u);
    NsmbwDebugP1Powerup();
    NsmbwP1CharacterTick();
    NsmbwPracticeTick();
    NsmbwWatchWrite();
    NsmbwLogBgParam();
    NsmbwDumpScnObjs();
    ctx->gpr[3] = ::Memory::Read32(NSMBW_VA(0x8042AB4Cu));
    g_nsmbwCurrentViTick = ctx->gpr[3];
}

PPC_NATIVE_OVERRIDE_VOID(801BE010, nsmbw_tick_read_pump_801be010, (CpuContext* ctx), (ctx));

// dFader_c::mFader (0x8042A720, r13-0x5260) is confirmed live-stuck at mStatus=0
// (OPAQUE - "the screen is completely blacked out", NSMBW-Decomp
// include/game/mLib/m_fader_base.hpp) for the entire run following the WPAD-input fix.
// dFader_c::startFadeIn (0x800B0A20) is the real function that should transition it out
// of OPAQUE - disassembled offline, its full logic is:
//   bit 5 (MSB=0 numbering, value 0x04000000) of the word at r13-0x5720 (0x8042A260)
//   selects a forced 1-frame duration vs the caller's requested duration, then
//   unconditionally calls setFrame(fader, duration) [0x8016DE20] followed by the
//   fader's own vtable slot 5 (offset 0x14) = mFaderBase_c::fadeIn().
// It has 10 real call sites across the translated code (confirmed via grep), so it is
// NOT dead code overall - the question is whether any of those sites actually execute
// for THIS specific stuck fader. Reimplementing exactly (not guessing) so this can be
// observed live without altering behavior for any caller.
extern "C" uint32_t StartFadeIn_800B0A20_Diag(uint32_t duration)
{
    std::fprintf(stderr, "[nsmbw][diag] dFader_c::startFadeIn(duration=%u) called\n", duration);
    std::fflush(stderr);

    uint32_t skipFlagWord = 0;
    Memory::TryRead32(NSMBW_VA(0x8042A260u), skipFlagWord);
    const bool forceInstant = (skipFlagWord & 0x04000000u) != 0;

    uint32_t faderPtr = 0;
    Memory::TryRead32(NSMBW_VA(0x8042A720u), faderPtr);
    if (faderPtr == 0) {
        std::fprintf(stderr, "[nsmbw][diag] dFader_c::startFadeIn: mFader is null, nothing to do\n");
        std::fflush(stderr);
        return 0;
    }

    auto& cpu = GetPersistentCpuContext();
    cpu.gpr[3] = faderPtr;
    cpu.gpr[4] = forceInstant ? 1u : duration;
    InvokeIndirectCpu(NSMBW_VA(0x8016DE20u), &cpu); // mFaderBase_c::setFrame(duration)

    uint32_t vtable = 0;
    Memory::TryRead32(faderPtr, vtable);
    uint32_t fadeInTarget = 0;
    if (vtable != 0) {
        Memory::TryRead32(vtable + 0x14u, fadeInTarget);
    }
    uint32_t result = 0;
    if (fadeInTarget != 0) {
        cpu.gpr[3] = faderPtr;
        InvokeIndirectCpu(fadeInTarget, &cpu);
        result = cpu.gpr[3];
    }
    std::fprintf(stderr, "[nsmbw][diag] dFader_c::startFadeIn: fader=0x%08X forceInstant=%d fadeIn()->%u\n",
        faderPtr, forceInstant ? 1 : 0, result);
    std::fflush(stderr);
    return result;
}

PPC_NATIVE_OVERRIDE(800B0A20, StartFadeIn_800B0A20_Diag, uint32_t, (uint32_t duration), (duration));

// startFadeIn succeeded twice (fadeIn()->1) but mStatus stayed OPAQUE(0) afterward per
// the periodic dump above - contradiction. fadeIn() may only arm a pending transition
// that dFader_c::calc() (0x800B0B00, disassembled: `lwz r3,mFader; vtable[7](fader)`)
// is responsible for actually progressing every frame (typical for animated faders:
// fadeIn() flips an internal target, calc() advances mCurrFrame/mStatus toward it).
// If calc() is never being called at all, that would explain the stall regardless of
// fadeIn() reporting success. Reimplementing this trivial tail-call exactly so it can
// be observed without changing behavior for any caller.
extern "C" void Calc_800B0B00_Diag()
{
    static uint64_t callCount = 0;
    ++callCount;

    uint32_t faderPtr = 0;
    Memory::TryRead32(NSMBW_VA(0x8042A720u), faderPtr);
    uint32_t statusBefore = 0xFFFFFFFFu;
    if (faderPtr != 0) {
        Memory::TryRead32(faderPtr + 4u, statusBefore);
    }

    if (faderPtr != 0) {
        uint32_t vtable = 0;
        Memory::TryRead32(faderPtr, vtable);
        uint32_t calcTarget = 0;
        if (vtable != 0) {
            Memory::TryRead32(vtable + 0x1Cu, calcTarget);
        }
        if (calcTarget != 0) {
            auto& cpu = GetPersistentCpuContext();
            cpu.gpr[3] = faderPtr;
            InvokeIndirectCpu(calcTarget, &cpu);
        }
    }

    if (callCount <= 20 || (callCount % 300) == 0) {
        uint32_t statusAfter = 0xFFFFFFFFu;
        if (faderPtr != 0) {
            Memory::TryRead32(faderPtr + 4u, statusAfter);
        }
        std::fprintf(stderr, "[nsmbw][diag] dFader_c::calc: call #%llu fader=0x%08X status %u -> %u\n",
            static_cast<unsigned long long>(callCount), faderPtr, statusBefore, statusAfter);
        std::fflush(stderr);
    }
}

PPC_NATIVE_OVERRIDE_VOID(800B0B00, Calc_800B0B00_Diag, (), ());
