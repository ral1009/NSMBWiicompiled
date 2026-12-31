# NSMBW Static Recompilation — Master Plan

Single source of truth for this project. Replaces separate plan/curriculum files — everything lives here.

---

## 1. What this project actually is

**Goal:** produce a native PC executable of New Super Mario Bros. Wii using static recompilation — the same technique WiiCompiled uses for Mario Kart Wii. No emulator, no interpreter, no JIT: the game's PowerPC code gets translated once, ahead of time, into real compilable C++.

**Recomp vs decomp — don't confuse these:**
- **Recompilation is the deliverable.** WiiCompiled's translator pipeline is what produces the actual playable build.
- **Decompilation (NSMBW-Decomp) is reference material, not the goal.** It produces human-verified C/C++ that rebuilds byte-identical to the original *Wii* binary — still meant to run on a Wii/emulator, not natively. We use its symbol maps and verified source as ground truth to make the recompilation easier and more correct. We are not trying to finish or extend the decomp project itself.

**Legal baseline:** requires owning a legally dumped copy of your own PAL NSMBW disc. Nothing here works, or should work, without that. No Nintendo assets/code are ever bundled — translation runs locally against your own disc image.

**License note for later:** WiiCompiled is GPL-3.0 (anything derived from it must be too, if distributed). NSMBW-Decomp's license terms need direct confirmation with that project before any public release incorporating their code.

---

## 2. What's already solved vs. what's new work

### Reused from WiiCompiled
- PowerPC decoder + IR/SSA lifter + C++ emitter (game-agnostic translator core)
- The 4-command pipeline: `translate-recursive` → `generate-data-init` → `emit-build-shards` → CMake/Ninja/Clang build
- The YAML manifest system for pointing the generic translator at a new game
- **aurora** — GX → modern GPU (D3D12/Vulkan/OpenGL via Dawn/WebGPU) translation layer
- Dolphin-derived Wii DSP audio coefficients (console-wide, reusable as-is)
- Runtime scaffolding: settings bar, `Config.toml` persistence, window/resolution handling

### Reused from NSMBW-Decomp / NSMBW-Maps
- Partial (~8%) verified C/C++ reconstruction of real game logic — ground truth reference
- `syms.txt` / address maps — feeds directly into the translator's `function_map` input
- A build system that verifies byte-exact matches — good sanity check tooling

### New work specific to NSMBW (not solved by either repo)
- Manifest authoring (memory base, SDA bases, entry point for `wiimj2d.dol`)
- **Multi-REL handling** — four separately-loaded `.rel` modules vs. MKWii's one; untested whether the translator generalizes here
- Instruction coverage gaps (different compiler output patterns than MKWii may hit unsupported PowerPC instructions)
- Data section initializers across `main.dol` + all four RELs
- **Input runtime** — WPAD (Wii Remote/Nunchuk) emulation, entirely new vs. MKWii's GameCube-passthrough model
- Rendering verification — 2D tilemap/sprite GX usage vs. MKWii's 3D tracks (likely simpler, unproven)
- Audio — NSMBW's specific sound bank format and streaming setup
- OS/misc call stubs (threading, save data) specific to what NSMBW calls
- **Correctness validation harness** — no free oracle like MKWii's ghosts; must be built from scratch (Super Guide sequences help as a narrow smoke test only)
- Compatibility QA across 8 worlds + co-op mode

---

## 3. Phases

### Phase 0 — Environment setup + first milestone (do this first)

**Install:** Git, .NET 8 SDK, CMake ≥3.16, Ninja (`pip install ninja`), Clang/LLVM (LLVM-MinGW), Python 3, CodeWarrior for Embedded PowerPC (+ `wibo`/WINE if not on Windows).

**Clone:**
```bash
git clone https://github.com/patchzyy/Wiicompiled.git
git clone https://github.com/NSMBW-Community/NSMBW-Decomp.git
```

**Game files:** dump your own PAL disc, verify MD5 checksums against NSMBW-Decomp's README before proceeding — wrong revision means nothing downstream lines up.

**Milestone: build NSMBW-Decomp standalone.**
```bash
./configure.py     # generates build.ninja: real C source → compile; undecompiled regions → slice raw bytes from original/
ninja              # compiles decompiled source with the actual original CodeWarrior compiler; slices the rest; links into rebuilt .dol/.rel files
./progress.py --verify-bin   # byte-compares your rebuilt files against original/ — pass or fail, no ambiguity
```

**What you'll see if it works:** a clean verification report, no diff output.
**What you'll see if it fails:** a report naming the specific file/offset that mismatches — check open issues on the repo first, this may not be your fault on a fresh clone.

**Why this phase matters (it's training, not a detour):**
- You watch a real compiler + linker succeed once, so you'll recognize what "working" looks like later.
- You read real, verified-correct C for this exact game before writing or evaluating any yourself — `source/` and `include/` become your first C textbook, `slices/` shows you concretely which systems are still opaque.
- Byte-exact verification gives an unambiguous pass/fail signal — rare to get this early, worth using while available.
- The failure space here is narrow (environment/setup mismatches), a much gentler place to practice debugging with AI's help than anything in later phases.

---

### Phase 1 — Foundational learning (concurrent, ongoing throughout)

Not blocking — keep doing this in parallel with every phase below. Full breakdown in Section 4.

---

### Phase 2 — Get WiiCompiled's translator running (no game data yet)

1. `dotnet build translator/Translator.sln -c Release`
2. `dotnet test translator/Translator.sln -c Release` — confirm default suite passes (no binaries needed)
3. Read `translator/README.md` and `projects/examples/generic-dol.yml` closely
4. Run the pipeline once against the generic example manifest just to see it work end-to-end, zero stakes

---

### Phase 3 — Author the NSMBW manifest

- Determine memory base/size, SDA bases (r13/r2 — found via `lis`/`ori` pairs in `__init_registers`), entry point for `wiimj2d.dol`
- Cross-reference NSMBW-Decomp's `docs/INTRODUCTION.md` and `syms.txt`
- Point `translation.function_map.path` at NSMBW-Decomp's symbol data
- Get **only `main.dol`** translating first — ignore the four RELs until this works in isolation

---

### Phase 4 — Handle the four REL modules

- Investigate whether `translate-recursive` handles multiple independently-loaded RELs cleanly, or needs manifest/translator changes
- Get each REL translating individually before combining
- Iterate on unsupported-instruction failures: fails → identify instruction → extend decoder support (or check if decomp'd source already covers that function) → retry

---

### Phase 5 — Data init and build graph

- `generate-data-init` for `main.dol` and each REL
- `emit-build-shards` to produce the CMake graph
- **Milestone: a compiling executable**, even if it crashes on launch — proves decode → lift → emit → compile → link works end-to-end for this game

---

### Phase 6 — Runtime bring-up

Order matters:
1. Stub Wii OS calls causing immediate crashes (log-and-dummy-return is fine initially)
2. Get aurora initialized against NSMBW's actual GX init calls — confirm a window opens / a frame clears
3. Hardcode/stub input entirely just to get past boot to a title screen or first level frame

---

### Phase 7 — Real input (WPAD emulation)

- Identify what NSMBW reads from WPAD: button state, pointer position, possibly shake detection
- Scope decision: mapping modern gamepad/keyboard to sideways-Wiimote-equivalent input is achievable for v1; full motion/pointer emulation is a stretch goal, not a requirement

---

### Phase 8 — Audio

- Same DSP hardware as MKWii (coefficient handling already in WiiCompiled's runtime)
- NSMBW's sound bank format/streaming setup is new, game-specific work

---

### Phase 9 — Correctness validation harness

- Record fixed input sequences on real hardware/Dolphin, capture per-frame state
- Replay same inputs against the recompiled build, diff frame-by-frame
- Use Super Guide's scripted sequences as an easy first smoke test — narrow coverage, not a substitute for the full harness

---

### Phase 10 — Compatibility pass

- Play through all 8 worlds, single-player and co-op, log and fix crashes as found
- Manual QA — no repo does this for you

---

### Phase 11 — Polish and release scaffolding

- Settings UI (reuse WiiCompiled's pattern) — the F10 overlay already runs in NSMBW; making it NSMBW's own is Phase 12 item 1
- Installer/wrapper if distributing
- Confirm no bundled Nintendo assets/code
- Final license check before any public release

---

### Phase 12 — Enhancements (post-playable; added 2026-09-26)

Each item was checked against the code on 2026-09-26. None of it starts until the open regressions in the latest progress-log entry are fixed. In recommended order:

1. **F10 settings overlay → NSMBW's own.** This is the MKW ImGui bar (`runtime/src/settings_overlay.cpp`). It already runs here, and resolution / remap / interpolation all work, but none of them work well.
   - Settings don't persist: `nsmbw_product.cpp` resets Config.toml every launch unless `NSMBW_KEEP_STATE` is set.
   - The remap page is GC-pad based. It should be laid out as a sideways Wii Remote.
   - MKW-only items should be hidden, and the UI styling cleaned up.
   - 1a — "4x doesn't look like Dolphin": **done 2026-09-26**. Causes were 4:3 mode via an unbound `SCGetAspectRatio`, the render scale being reset, and an active copy filter (see the progress log). The render scale now persists across launches; the rest of the reset still applies.
   - 1b — interpolation never reaches 180 fps: run the profiler with it on to see whether the limit is CPU or GPU, and check whether objects are really interpolated.
2. **Tilt on A/D + right stick.** Read the decomp's tilt consumer to learn which acc axes it reads. Then feed a gravity vector through `KPADStatus.acc` in `nsmbw_kpad_overrides.cpp`, the same pattern as the shake.
3. **Texture dump/replace.** aurora already has Dolphin-style replacement (`aurora-main/lib/gfx/texture_replacement.cpp`); NSMBW's `AuroraConfig` just never enables it. Check that the hashes match Dolphin's so existing HD packs work. HD fonts go through the same path.
4. **Early permanent save.** Find the real Save-vs-Quick-Save predicate in the decomp and override it. The address `0x8077AA7C` from an outside spec is unverified. The NAND HLE already persists saves.
5. **Then:**
   - Inspect nymo's HD HUD Tweaks: file overlays already work; `.LZ` files and `<memory>` patches don't.
   - Controller-specific button glyphs: per-controller texture-replacement roots, switched on `SDL_GetGamepadType`.
   - 16:9 via NSMBW's own `SCGetAspectRatio`: done 2026-09-26. Ultrawide is much harder because of camera-bound culling and 16:9 HUD anchoring.
   - Steam Deck: try the exe under Proton first; a native Linux build is its own project.
6. **Parked:**
   - Newer SMBW. Its Kamek code arrives via `<memory>` patches and a runtime loader. Supporting it would need a separate build that patches the DOL/RELs *before* translation and translates Newer's code as an extra module.
   - Online play. Prerequisites: channels 1-3 and verified co-op, a cross-machine determinism check (hash guest RAM per frame), and for rollback, save/restore of guest RAM, thread contexts and HLE state.
7. **Future ideas (2026-11-07)** now live in `docs/futureplans.md`: aspect ratios (promised for v0.3.0), no-AVX2 build, other game versions, save carry-over, Linux, mods and more.

---

## 4. Learning curriculum, mapped to phases

| Phase | Learn before/during |
|---|---|
| Phase 0 | Git basics, what compiler/linker do, terminal comfort |
| During Phase 0 build | **C fundamentals** — variables, control flow, **pointers** (non-negotiable), structs, arrays, function pointers, manual memory model. Use NSMBW-Decomp's `source/`/`include/` as your textbook while it builds. |
| Before Phase 2 | Computer architecture basics: registers, the stack, **endianness** (PowerPC is big-endian, your PC is little-endian), calling conventions |
| Before Phase 3 | **PowerPC assembly reading** (not writing) — loads/stores, arithmetic, branches, `lis`/`ori` constant-building pattern, condition register basics, Small Data Area concept. DOL/REL file structure (`.text`/`.data`/`.rodata`/`.bss`/`.sdata`) |
| Before Phase 4 | Reverse engineering literacy — disassembler navigation, symbol maps in practice, type-inference reasoning (why "loaded with `lfs`" implies float) |
| Concurrent, deepen before Phase 6 | C++ basics: classes, inheritance, **virtual functions** (source of the "indirect call" problem — vtables), IR/SSA concept, interpretation vs. JIT vs. static recompilation distinction |
| Before Phase 6 | GX conceptual basics (draw calls, vertex formats, texture binding), one modern graphics API's basic vocabulary (Vulkan or D3D12 — command buffers, pipelines, shaders) |
| Before Phase 7 | WPAD specifics — button bitmask, accelerometer, IR pointer data |
| Before Phase 8 | Digital audio basics — sample rate, PCM, streaming vs. one-shot, mixing |
| Before Phase 9 | Testing/validation methodology — deterministic inputs, automated frame-by-frame state diffing vs. eyeballing, why non-determinism (uninitialized reads, timing) can cause phantom mismatches |

**Study approach:** learn each item right before the phase that needs it, not all up front — retention is better when immediately applied, and most of this will click once you've seen the concrete problem it solves. When AI explains or generates something, ask "why" until you could explain it back yourself — that's the actual point, since your judgment on whether AI output is correct is the real bottleneck on this project.

---

## 5. Realistic expectations

- Phases 0–2: days, mostly setup/orientation
- Phases 3–5 (translation working): weeks — symbol maps save real time over blind reverse-engineering
- Phases 6–9: the bulk of the project, months — this is where genuine understanding matters most, since verifying a crash fix or validation mismatch requires actually reasoning about what's happening
- Phase 10+: ongoing, can run in parallel with continued fixes

**Given competing academic workload (EE, IAs, English essays), the realistic target is reaching a documented, explainable milestone — not a finished playable port.** Phase 0 through a compiling build (Phase 5) is an honest, presentable goal on its own: it requires genuinely learning C, PowerPC basics, and a real build toolchain, and produces a concrete artifact (repo + commit history + devlog) regardless of whether the game is playable yet.

---

## To-do (deferred)
Work that has been decided on but parked. Remove an item when it is done and note it in the progress log.

- **Confirm the seed shader list on the Iris Xe laptop** (2026-10-16). Put `initial_pipeline_cache.db` next to the exe, move `nsmbw_data\Cache` aside, then run `run_with_logging.bat`. Expect "Seeded pipeline cache ... 398 rows merged", "Pipeline prewarm finished", and no multi-second freeze on the first world-map visit.
- **Native AX audio routines** (2026-10-16, low priority). 96% of audio time is NSMBW's own AX library running as translated code (guest AI callback: ~31 ms/s, about 93 us per 3 ms block; host join+push ~1 ms/s). Rewriting the hot routines natively saves at most ~3% of a core on a game thread that is 74-86% idle, so it is only worth it if a slow CPU ever becomes the limit. Needs a bit-exact PCM comparison before and after.
- **Grow the seed shader list** (2026-10-16; partly done 2026-11-02 for v0.2.2). The developer's play cache was merged in: 398 -> 1,532 recipes (1,529 GX + 3 clear), from levels in several worlds the developer played without stutter. Levels nobody has played on the dev build are still missing. Not yet measured: how much longer the background prewarm takes on a first launch, especially on the Iris Xe laptop, now that it compiles four times as many recipes.
- **Animations freeze after a resolution change in a level** (developer report, 2026-10-31). Fixed in the source 2026-11-06, see that progress log entry; not in a release yet, so the README still lists it. The first guess here (stale copy targets) was wrong: the copy targets resized correctly, and the tile atlas they paste into did not.
- **Shader cache** (developer, 2026-10-31; for a future release). The scope is not written down yet; related open items are "Grow the seed shader list" above and confirming the seed on the laptop.

## 6. Progress log

Keep entries here as work happens. Since 2026-09-19 these are written by Claude at the end of each working session (see CLAUDE.md's documentation policy); entries before that date were written by the developer. Either way the standard is the same: what was observed, what was ruled out and how, what the cause was, what was verified.

Each individual bug fixed also gets a short Symptom / Root cause / Fix / Scope entry in `docs/issues.md` (started 2026-09-21, backfilled from every session to date). That file is the index; this log is the narrative.

### Template for each entry
```
## [Date] — Phase X
What I did:
What broke / what I didn't expect:
What I learned:
What's next:
```

*(Log entries go below this line as the project progresses.)*

## 2026-08-30 — Phase 0
What I did:
1. Obtained .rvz file of NSMBW, ensuring it was PAL (Europe) V1
2. Used Dolphin to extract main.dol, plus four .LZ files
3. Pasted into original folder
4. Downloaded and extracted compiler (had issue where there was an extra folder just needed to remove that)
5. Updated pip, downloaded ninja, ninja -version doesn't run because it isnt in the environment variables list, decided to just stick with leaving it how it is
6. Ran the test-path, obtained True

What broke / what I didn't expect:

What I learned:
Ok so configure plans what needs to be compiled, ninja compiles the source file and dumps it in bin, then progress.py verifies the files in the bin

What's next:
Test that the translator works

## 2026-08-30 — Phase 2
What I did:
Used a general.dol file to test the translator

What broke / what I didn't expect:
1. README said the SDA_BASE files were only required when using RuntimeConfig.h, but actually was immediately demanded and required for the translator to run.
2. SDA_BASE needs lis/oris to build, so looked through the raw bytes and found the numbers and pasted it into where it was expected.
3. The SDA_BASEs worked, but the translator got lost and computed something that wasn't valid, will be fixed in the future when function map is implemented.

What I learned:

What's next:
start translating NSMBW's main.dol and use NSMBW-decomp's function map and syms.txt

## 2026-08-30 — Phase 3
What I did:
Created manifest file to describe the NSMBW main.dol, converted the syms.text but discovered that its format had a 0x prefix, which had to be removed, and the file order needed to be reordered.

What broke / what I didn't expect:
A function at depth level 3 is computing 0x60 address, which forces that to be translated but it is invalid.

What I learned:

What's next:
This will be addressed in Phase 4. The other 4 REL files are going to be handled next.

## 2026-08-30 — Phase 4
What I did:
Used similar way to translate all four REL files, made manifests, used each prolog address to start the recursion, then tested all 4.

What broke / what I didn't expect:

What I learned:
All four succeeded. 0x60 is not part of main.dol or any REL file - it's outside anything we dumped, likely part of the Wii's own OS/boot code. Not a translator bug. Will be addressed in Phase 6.

What's next:

## 2026-08-30 — Phase 5
What I did:
Added stub for 0x60 issue.

What broke / what I didn't expect:
Investigated building, but MKWii's cmake is built entirely around MKWii's own product (its own dependencies, its own product list) - not a generic harness that accepts any game's generated shards. Will need heavy rebuilding to add NSMBW as its own product.

What I learned:

What's next:
Build our own working version of the CMake product setup for NSMBW before committing anything.

## 2026-09-01 — Phase 6
What I did:
Got the guest's main game thread running under the recompiled runtime (commit `8a13af0`).

What broke / what I didn't expect:
Boot then hung in an infinite loop polling the EXI (external interface) queue — the guest was waiting for hardware that the host never emulates.

What I learned:
"Runs" and "progresses" are different milestones. Every SDK subsystem the guest touches (EXI, WPAD, DVD, VI, GX) needs either a real HLE implementation or a stub that returns what the guest expects, or the guest spins forever waiting.

What's next:
Get past the EXI loop and reach the first frame.

## 2026-09-04 — Phase 6
What I did:
Two fixes, both in commit `0a4d08a`:
1. GX register-ID seeding. `GXInit()`'s native override seeds a table that tells `GX_WRITE_RAS_REG` which BP register each state write targets. NSMBW never called that override (it was bound only at MKW's address), so the table stayed unseeded and writes like `GXSetColorUpdate`/`GXSetBlendMode` landed on BP register 0x00 (genMode) instead of 0x41 (cmode0). Net effect: colour writes masked off and cull mode corrupted by unrelated bits. Now seeded natively at boot regardless of whether the guest calls GXInit.
2. Startup overlay dismissal. The host draws an opaque "WiiCompiled" card until a hook at MKW's `StrapScene::CheckInput` (0x800077C8) dismisses it. NSMBW never reaches that address, so the card stayed up over the (now correctly rendering) output. Added an NSMBW hook at `dScBoot_c::finalizeState_WiiStrapDispEndWait` (0x8015CFB0).

What broke / what I didn't expect:
The black screen had two independent causes stacked on top of each other. Fixing the first (register misrouting) produced no visible change because the second (the overlay) was still covering the output.

What I learned:
First instance of what turned out to be the dominant bug class in this port: an SDK function natively overridden at *Mario Kart Wii's* address in the shared runtime is silently dead for NSMBW. Symptoms look like rendering or logic bugs; the actual cause is that the function ran as translated PowerPC and its host-side side effect never happened. `projects/nsmbw/function_map.txt` has NSMBW's real addresses.

What's next:
Strap screen → title screen transition.

## 2026-09-05 → 2026-09-18 — Phase 6/7 (backfilled from the uncommitted diff on 2026-09-19)
What I did:
This stretch was several sessions that were never committed; summarised here from the working-tree diff rather than from notes taken at the time, so it's less granular than the entries around it.

1. **Input works (Phase 7, minimal).** `nsmbw_wpad_overrides.cpp`: the real un-overridden WPAD entry points (confirmed by disassembling `WPADProbe` at 0x801E1080) read the `_wpdcb[chan]` control-block struct directly rather than going through the HLE callback contract. Because `WPAD::Init` (0x801DFB90) is replaced wholesale by the HLE, the linking loop at 0x801DF930 that points `_wpdcb[i]` at its backing storage (`_wpd[]` @0x8039F660, stride 0x9C0) never ran, and `_wpdcb[0]` read as null. Fix seeds channel 0 at boot as an already-synced Wii Remote (status = WPAD_ERR_NONE, handshakeFinished = true, devType = Core). Every WPAD reader now sees a connected controller without needing the game's Bluetooth pairing state machine (`dConnect_c`).
2. **Scene creation works.** `nsmbw_preseeded_rel_link.cpp`: `dScene_c::createNextScene()` could never build the RESTART_CRSIN scene because `fProfListMg_c::m_data_p->profileList[1..8]` read as zero at runtime. Traced: the translator's embedded data blob for `d_profileNP` is correct, and `RestoreRelImages()` copies it correctly at boot; the corruption happens later when the guest's own `DynamicModuleControlBase::link()` (0x80160080) runs `do_load()`/`do_link()` on the four pre-seeded RELs. Those four exist on disc only as `.LZ` files, which this runtime's DVD layer can't decompress, so the real load path fails and zeroes memory the pre-seed had already set up. Override skips `do_load()`/`do_link()` for exactly those four module names and reports success.
3. **Translator: state-free ABI mismatch handling** (`NsmbwMultiModuleShardEmitter.cs`). When modules are merged and a caller's `_statefree` forward declaration disagrees with whichever module's copy of the target won, the emitter used to drop the whole caller. Now it rewrites only the affected call site(s) to the always-correct `InvokeDirectCpu` fallback and keeps the rest of the caller intact.
4. Host startup card (`settings_overlay.cpp`) made opt-out per product via `DisableStartupScreen()` — NSMBW's strap warning is itself the first thing the guest draws, so the card was covering real content rather than a gap.
5. A run of `TEMPORARY` diagnostics in `os_scheduler.cpp`, `os_thread.cpp`, `vi.cpp`, `nsmbw_wiistrap_dismiss.cpp` and ~15 `*_diag.cpp` override files under `projects/nsmbw/native/`, all from chasing the post-input black screen (does the scheduler go idle and never resume? does `GXCopyDisp` stop being called? does `VISetBlack(TRUE)` ever get its matching `FALSE`?). Each of these ruled something out; none found the cause.

What broke / what I didn't expect:
Roughly two weeks of chasing individual GX state setters (blend modes, TEV colours, alpha, UV data) with no visible progress. Every 2D element that did render (strap screen, save-file dialog with its confirm button, a blue rectangle, a wipe circle) was either partially drawn or drawn in the wrong place, and no 3D draw was ever correct.

What I learned:
Investigating one GX setter at a time was the wrong strategy when there was no known-good draw anywhere in the pipeline to compare against. Without a baseline, every anomaly looked equally plausible as the cause. See the next entry for what worked instead.

What's next:
Bisect the pipeline from the bottom up instead.

## 2026-09-19 — Phase 6 (first 3D frame)
What I did:
Changed approach: instead of asking "why is draw X wrong", asked "what is the lowest layer that can be shown to work, and where is the first layer above it that fails". Then fixed each boundary in turn.

1. **Baseline: one triangle through the real backend.** `NsmbwDrawTestTriangle()` in `runtime/src/hle/gx/gx_copy.cpp`, gated on `NSMBW_TEST_TRIANGLE`. Submits a single solid-colour triangle at known coordinates through the normal GX FIFO → aurora path, just before the display copy. It rendered on the first try. That proved host vertex submission, aurora decode, pipeline compile, draw, and present were all fine — the problem had to be in what the *guest* was feeding in, not in the host.

2. **Texture copies were clobbering the display-copy stride.** With a known-good draw to compare against, the "143-pixel-wide strip" symptom on 2D content resolved quickly. BP register 0x4D is the EFB-copy destination stride and it is shared between display copies and texture copies; BP 0x49/0x4A are the shared copy source rectangle. NSMBW's `GXSetTexCopySrc` (0x801C5AA0), `GXSetTexCopyDst` (0x801C5B10) and `GXCopyTex` (0x801C63D0) were running as translated code and overwriting those registers before the display copy read them. Bound all three to the runtime's existing HLE wrappers in `nsmbw_gx_texcopy_overrides.cpp` → full-frame 2D.

3. **Indexed matrix loads were dead.** `GXLoadPosMtxIndx` (0x801C9AD0) and `GXLoadNrmMtxIndx3x3` (0x801C9B60) — the calls nw4r::g3d uses to load node matrices from a palette by index — were the same dead-override class. Bound in `nsmbw_gx_mtxindx_overrides.cpp`.

4. **3D projection never reached aurora.** NSMBW's `GXSetProjection`/`GXSetCurrentMtx` don't write XF registers immediately; they cache into the `__gx` struct (`*(0x80433360 − 0x4EF8)`) and set a dirty bit at `__gx+0x5FC`, which `__GXSetDirtyState` (0x801C5430) flushes when `GXBegin` or `GXCallDisplayList` runs. The runtime's `GXCallDisplayList` HLE didn't know about the guest's dirty-state cache, so the 3D scene's projection was set but never flushed before its display lists executed. `NsmbwCallDisplayList_801C9720` in `nsmbw_gx_overrides.cpp` now invokes 0x801C5430 when the dirty bit is set, then runs the display list.

5. **Locked-cache DMA was never happening — the actual root cause of "no 3D".** nw4r::g3d computes node world/view matrices in the locked L1 cache (0xE0000000) and DMAs them back to main RAM via `LCLoadBlocks`/`LCStoreBlocks`/`LCStoreData`. Binding those functions to the runtime HLE (`nsmbw_os_lockedcache_overrides.cpp`) was necessary but *not sufficient*: the translator inlines small leaf functions into their callers (`inline leaf 0x<addr>` in the generated shards), so at the inlined call sites the override was bypassed and the guest wrote the DMAU/DMAL special-purpose registers (SPR 922/923) directly. Nothing on the host honoured those writes, so the view-matrix palettes in main RAM stayed zero and every 3D vertex collapsed. Fix in `runtime/src/ppc_helpers.cpp`, `PPC_WriteSpr`: SPR 922 stores the DMAU value; SPR 923 with the trigger bit (0x2) decodes block count/length, maps the physical main-RAM address to virtual, `memmove`s between main RAM and the locked-cache window, and calls `GxNotifyGuestRamDmaWrite` so aurora sees the updated matrices. Result: first ever correct 3D frame — the World 1-1 title backdrop (hills, bushes, flowers, clouds, fog) at `dma_t30.png`.

6. **Crash on restart, and the reset-on-launch feature.** After one clean run the game was killed mid-frame, and every subsequent launch aborted with `0xC0000409` (STATUS_STACK_BUFFER_OVERRUN, from ucrtbase — this is what an `abort()` looks like in the Windows event log) right after "Using framebuffer size 640x528". Ruled out in order: `Config.toml` (reset, no change), the NAND save (moved aside, no change), the diagnostic env vars (unset, no change). Cause: the SQLite pipeline/shader cache (`nsmbw_data/Cache/pipeline_cache.db*`, `dawn_cache.db*`) had a half-written WAL from the abort, and the pipeline prewarm at boot crashed reading it. Moving `Cache/` aside → immediate boot. `ResetPersistentStateForCleanRun()` in `nsmbw_product.cpp` now runs at the top of `main()`: removes the NSMBW NAND save (`NAND/title/00010004/534d4e50`), resets the `[video]` window keys in `Config.toml` to windowed 640×480 @1×, and wipes the pipeline cache **only** if a `.last_run_unclean` marker survives from a previous run (written at start, removed by an `atexit` handler on clean exit). `NSMBW_KEEP_STATE=1` opts out. Verified across two runs: run 1 removed the save and reset the config; run 2 after a forced kill wiped 6 cache files and booted.

What broke / what I didn't expect:
- The first 3D frame appeared and then vanished when a blue rectangle (a 2D layout element) drew over it — the 2D layer's depth/blend state is still wrong, so 2D elements paint over the 3D scene instead of compositing with it.
- On that frame the sky is black, the ground tiles are a flat grey strip, and Mario, the logo and the "press 2" prompt are not visible. Those are now bugs against a *working* 3D scene, which is a different situation from before.
- The pipeline-cache crash was mistaken at first for a regression from the day's changes; it was pure state.

What I learned:
- **Bisect at boundaries with a known-good input.** The test triangle located the first broken stage in one run after two weeks of guessing. Now recorded in CLAUDE.md as the default approach.
- **Inlining defeats address-based overrides.** A native override at a leaf function's address only fires at non-inlined call sites. If a bound function's HLE never logs a call, check the shards for `inline leaf` before assuming the binding is wrong. Handling the effect at the lowest level the translator can't inline away (here, the SPR write itself) is more robust than binding the wrapper functions.
- **Locked cache** (concept, for the curriculum): the Wii CPU can lock part of its L1 data cache and treat it as 16 KB of scratch RAM at 0xE0000000, with a DMA engine that copies blocks between it and main RAM. Games use it for hot math like skinning matrices. A recompiler has to emulate the DMA explicitly, because the "cache" is just another array on the host and nothing moves data out of it otherwise.
- **The guest's own SDK state caches matter.** Even when a GX function is correctly HLE'd, the guest's copy of that SDK may defer the actual register write into a dirty-flag mechanism that fires from a *different* function. Overriding the setter without overriding the flusher leaves the state stranded.
- Windows crash forensics: `Get-WinEvent -LogName Application` gives the faulting module and exception code when the process dies with no console output.

What's next:
- Sky (black), ground tiles (grey strip), Mario, logo and "press 2" prompt on the title screen.
- 2D-over-3D compositing (the blue rectangle overwrite).
- Consider pruning the `*_diag.cpp` files whose area is now stable (each removal needs the shard manifest regenerated).

## 2026-09-19 (late) → 2026-09-20 — Phase 6/7/8 (cutscene, file select, audio path)
What I did:
Started from six reported issues: title-screen elements not rendering, no colours/textures in the cutscene, crash mid-cutscene, blocked after selecting number of players, all UI broken, Wii Strap never appearing. Ordered them by evidence before touching anything, then fixed them in that order. Four commits in `MKWiicompiled/` (`246213a`, `5c4baa9`, `b4f0f8d`, `0db7c99`).

1. **Cutscene crash → display-list recording was a dead override** (`5c4baa9`). The late-09-19 session had added a FIFO-desync ring (`NSMBW_LOG_FIFO_DESYNC`, committed separately as `246213a`) to catch the crash `[aurora] unmapped vtx attr 9` (a draw whose vertex descriptor has no position). The ring showed draws with `LR=0x801C9690`, a return address *inside* NSMBW's `GXEndDisplayList` (0x801C9670, identified by structure: GXFlush → GXGetCPUFifo → GXSetCPUFifo → clear `__gx+0x5F8`; its partner `GXBeginDisplayList` is 0x801C95B0). Neither was bound for NSMBW. The host only redirects gather-pipe writes into the guest's display-list buffer while `g_dlRecordState.active`, which only MKW's bound Begin ever set; so every command NSMBW *recorded* was executed live, and the buffer later replayed by `GXCallDisplayList` was stale memory: garbage CP writes cleared POS from the VCD (the FATAL) and float bytes were dereferenced as pointers (the ~98 `GX guest pointer: memory error` lines per run). Fix: NSMBW overrides for both that mirror the guest bookkeeping (dirty flush via 0x801C5430, `__gx+0x5F9` state save at 0x80390850, `__gx+0x5F8` flag) and start/stop host recording; the record state now carries the guest fifo-object address (NSMBW's 0x803907D0; MKW unchanged) so the wrap/count publish does not land on MKW's addresses, which are live NSMBW `.data`. Result: memory-error lines 98 → 0, desync events 10+ → 0, no FATAL in any later run.
   *Concept:* a display list is a block of GX commands the guest records into RAM once and replays many times. On hardware `GXBeginDisplayList` re-points the CPU FIFO at that buffer; since our host intercepts every gather-pipe store, it has to be told when recording starts or it draws the recording instead of storing it.

2. **Blocked after player-count select → audio never advanced** (`b4f0f8d`). New diagnostic `NSMBW_LOG_STATE_CHANGES` overrides the one non-template `sStateMethod_c::changeStateMethod` (0x8015FD50) and prints every state ID by name (they are strings like `dScGameSetup_c::StateID_VoiceEndWait`). It showed GAME_SETUP's last transition was `LowBatteryCheck → VoiceEndWait`: the scene waits for Mario's voice clip to *finish*, and nothing ever reported a sound ending. Cause: only `AIInit` was bound; `AIRegisterDMACallback` / `AIInitDMA` / `AIStartDMA` / the getters ran translated against flat register storage, so the host's per-block audio pump never had AX's DMA callback, `__AXNextFrame` never ran, nw4r::snd never ticked. Three pieces were needed: (a) bind the AI DMA family (0x8019F1F0/F240/F2C0/F2E0/F2F0/F310, identified from their register accesses); because `AIStartDMA` and the three getters are inlined into their single AX call sites, `dsp.cpp` now serves the AI-DMA registers (0xCC005030–3A) from the AI HLE and starts DMA on the CTRL_LEN bit-15 write. (b) The four AX DSP-task callbacks (0x801A1D90/1DA0/1E00/1E10) are only reachable through a struct of function pointers, so the recursive translator never emitted them (`missing_target 0x801A1DA0` on the first AX frame); added to `function_map.txt` as seeds and the base translation re-run. (c) With audio live, the scheduler's idle loop broke out right after `Audio_HLE_Poll` on every pass (the guest runs slower than real time, so an audio block is always due), starving `VI_HLE_PollRetrace`; the main thread sat WAITING forever in `EGG::AsyncDisplay::beginFrame` (found with `NSMBW_LOG_IDLE_THREADS`, which dumps thread states at idle plus a stack walk of the sleeper from `SelectThread`). Removed the early break. Result: `VoiceEndWait → NextSceneWait → MOVIE`, and the intro cutscene plays for 60+ s, fully textured.

3. **All 2D UI broken / strap invisible / title elements missing → SU texture-size registers** (`0db7c99`). With 3D correct after (1), the file-select screen still drew smeared gradients with a hard band. Bisection: `NSMBW_DUMP_TEXTURES` showed the decoded textures were right (pastel hills, gradient ramps); `NSMBW_LOG_TEXFMT` showed sane formats/filters and correct load→draw order; a new per-draw dump `NSMBW_LOG_DRAW_TEXGEN` showed correct texgen, TEV, blend and projection, but `suScale=1/1` on every 2D draw against 628x96 / 198x164 textures. Aurora samples at `uv × SU_TS scale / texture size`; the SU_TS0/1 registers (BP 0x30/0x31) are written by the guest's `__GXSetSUTexRegs` (0x801C7A10 → `__SetSURegs` 0x801C7980) from the per-texmap image0/mode0 words the SDK's `GXLoadTexObj` caches at `__gx+0x564` / `+0x584`. Our native `GXLoadTexObj` replaced that body without those two stores, so the guest always computed 1x1 and every pane showed a one-texel sliver magnified across it. Fix: the override writes both words. Result: File Selection renders correctly (title text, three cards, Erase/Copy, Free Mode/Coin Battle, hill background), plus the "save data has been created" dialog, the Wii Strap screen, and the title logo/hills/ground through the circle wipe.

What broke / what I didn't expect:
- Binding the AI DMA family first made the game stall *before* the strap: three faults were stacked (missing translated callbacks, then scheduler starvation), each only visible once the previous one was fixed.
- Re-running `translate-recursive` from 0x80004000 instead of the DOL entry 0x80004050 silently dropped the entry point (`missing_target 0x80004050`).
- A "one-draw texture lag" I thought I saw in aurora was an artefact of reading `g_gxState.textures[]` (the previous draw's resolved binding) instead of `loadedTextures[]`.
- The strap "alpha 0 for the whole run" finding from the 09-05→18 stretch was the same SU-scale bug seen through a different lens (the pane sampled a transparent sliver of its texture), not a broken fade animation.

What I learned:
- Third bug class for this port (now in CLAUDE.md): a native override replaces an SDK function *including its guest-side bookkeeping*. Both `GXBeginDisplayList` and `GXLoadTexObj` bit us because other still-translated SDK code (`GXCallDisplayList`, `__GXSetSUTexRegs`) reads `__gx` fields the replaced body would have written. Read the translated body before binding and mirror every store to guest globals.
- Name-based state logging beats guessing: one run of `NSMBW_LOG_STATE_CHANGES` answered "where is GAME_SETUP stuck" exactly, where earlier sessions had built force-advance experiments around the same question.
- Verify with counts, not impressions: memory-error lines per run (98 → 0) and desync events (10+ → 0) made the display-list fix checkable before the cutscene was even reachable.
- *Concept — SU_TS registers:* GX texture coordinates are normalised (0..1) when generated, and the hardware multiplies them by the texture's size (held in the SU_TS registers) before sampling. Aurora reproduces that step, so a stale size register shows up as magnification, not as a missing texture.

What's next:
- Title screen: the sky may still be black behind the logo (only seen through the wipe circle this session; needs a run that idles on the title). Mario and the "press 2" prompt not yet checked post-fix.
- Play forward from the cutscene into the world map and 1-1; log crashes with `NSMBW_LOG_STATE_CHANGES` on.
- Boot never auto-advances the strap without a button press (8400 frames in BOOT in a no-input run); the decomp's 1200-frame `mAutoAdvanceTimer` path should. Low priority, but a real divergence.
- Prune the pre-input `NSMBW_FORCE_GAMESETUP_ADVANCE` / `NSMBW_CHAIN_ADVANCE` experiments and the `*_diag.cpp` files whose areas are now stable (each removal needs the shard manifest regenerated).

## 2026-09-20 (later) — Phase 7 (real input through KPAD) + repo restructure
What I did:
1. **Input now goes through `KPADRead`** (`nsmbw_kpad_overrides.cpp`). The previous scheme polled the keyboard in the VI tick pump and OR'd "just pressed" bits into `EGG::CoreController`'s field at `+0x1C` via a native `downTrigger` override, so only press edges ever existed and nothing could be *held*. Traced the game's real sampling: `func_802BD0D0` (`EGG::CoreController::beginFrame`, virtual, no static callers) calls `KPADReadEx(mNum, this+0x18, 16, &err)`, so `+0x18/+0x1C/+0x20` are `KPADStatus[0].hold/trig/release` — the old hack was poking one field of that struct. Both `KPADRead` (0x801ED4E0, `r6=0; r7=0`) and `KPADReadEx` (0x801ED4F0, `r7=1`) tail into a shared internal at 0x801ED500; that is now overridden to return one real sample per frame for channel 0 (hold/trig/release computed from a per-VI-tick keyboard snapshot so every read in a frame sees the same edge) and "no controller" for channels 1–3. The `downTrigger` override and the PAD code in the tick pump are gone; the self-test press is delivered as one frame of "A held" through the same path.
   Keys (the remote is sideways, so the arrows are rotated to what the game expects): **Z = 2**, **X = 1**, **Enter = A**, Left/Right/Up/Down → WPAD UP/DOWN/RIGHT/LEFT.
   Verified with injected key events and `NSMBW_LOG_INPUT` (`build_nsmbw/nsmbw_keytest.err.log`): scancode 29 → hold 0x0100 (2), 79 → 0x0004 (d-pad DOWN = screen right), 81 → 0x0001, 80 → 0x0008, each with matching trig/release; the self-test presses still carry the game strap → title → File Selection; and the developer confirmed live that keys work.
2. **One repo instead of two.** The outer docs-only wrapper repo was removed and the fork's contents lifted to the top of `Wiicompiled/` (git history and the `ral1009` remote intact). Removed `Launcher/` (MKW installer tooling), `.github/ISSUE_TEMPLATE/` and the `function_map.txt.bak*` files; kept `projects/mkwii/` because translator tests use it. Manifests now read `NSMBW-Decomp/original/` (the clones sit inside the repo directory, gitignored). Verified by a fresh CMake configure + full rebuild + a run to the cutscene.
   The folder was **not** renamed to match the GitHub repo: Claude Code keys its per-project memory and session transcripts to a slug of the absolute path, so a rename would have re-keyed all of it for a cosmetic gain.

What broke / what I didn't expect:
- Four local, untracked artefacts had the old absolute path baked in and each failed in turn after the move: the CMake cache (source dir is `runtime/`, not the repo root), the FetchContent sub-builds under `build_nsmbw/_deps`, the MKW shard manifest under `generated/`, and the NSMBW data initializer (`incbin` paths). Regenerated or reconfigured all of them; nothing tracked changed.
- The first injected-key run showed a "wrong" bit for Z; on the next run with raw scancodes logged every key mapped correctly, so it was most likely a real key pressed at the same time, not a mapping bug.

What I learned:
- Inject input where the guest *samples* it (the SDK read function), not where it *consumes* it (a game class's field): the SDK struct is the contract, and everything the game derives — held state, edges, button repeat, the sideways d-pad rotation — then comes from its own code.
- Absolute paths hide in build caches, not in the repo. After moving a tree, expect the cache, sub-builds and generated initializers to need regeneration even when `git status` is clean.

What's next:
- Bind B (Shift?), + (pause) and − / HOME; decide whether the pointer needs emulating for any menu.
- Idle on the title screen to check the sky / Mario / "PRESS 2"; then play from the cutscene into the world map and 1-1 with real input and `NSMBW_LOG_STATE_CHANGES`.
- Audible audio; strap auto-advance without input; prune stale `*_diag.cpp` overrides.

## 2026-09-20 (evening) — Phase 6/7 (world map, save resume, playable 1-1)
What I did:
1. **Cutscene item-rain crash.** The raw-FIFO staging buffer (`g_hleGxState.fifoBytes`, `runtime/src/hle/gx/gx_internal.h`) was a fixed 4096-byte array; when the intro spawns dozens of Penguin/Propeller suits, single raw draws exceed 4 KB, `pushBytes` in `gx_fifo.cpp` hit the overflow branch and *reset* the buffer, so the parser resumed mid-packet (symptoms: `GX guest pointer memory error 0x58000004`, XF PosMtx sub-copy warnings, then an access violation). It is now a growable `std::vector` (doubles on demand; observed growing to 16384 bytes in the cutscene, guest memory errors 0, cutscene completes).
2. **World-map crashes** (`missing_target 0x80B6E7A0`, `0x80B73330`, then `missing_target 0x0` from 0x808DC34C at the level-entry wipe):
   - Cross-module calls between RELs (d_basesNP ↔ d_en_bossNP ↔ d_enemiesNP) go through relocations the recursive translator doesn't follow, so 77 targets were never translated. Seeded as `cross_module_call_target_<addr>` entries in `function_map.txt` (re-translating a REL needs `--rel-projects` with all four `.yml`s, otherwise "imports from module 2, but no module registry").
   - The null vtable at 0x808DC34C came from `RelFile.BuildImage` (`translator/.../Rel/RelFile.cs`) copying the REL's *file* tail — the relocation tables — over the `.bss` region instead of zeroing it, so `*(0x8099FDFC)` read 0x000254E8 at boot. `OSLink` zeroes `.bss` on real hardware; the loader now stops the copy at `bssOffset`. Translator tests still pass (570).
   - `extract-data-function-pointers` returned zero candidates for RELs because it only scanned main.dol's data; it now also runs `CollectDataSectionFunctionPointerTargets()` over REL data (vtables), which produced the missing 0x800FE020 and 20 more (`rel_vtable_target_func_<addr>` seeds).
   Verified by a 330 s run boot → map → 1-1 → map → 1-1 with 0 crashes and 0 memory errors.
3. **Save resume.** The persisted `wiimj2d.sav` was being re-created at every launch even though it was on disk. `NSMBW_LOG_NAND=1` (new trace of every NAND `IOS_*` call) showed `dScBoot_c::ExistFileCheck` going `→ NandSpaceCheck → CreateFile` right after `IOS_Ioctlv(fd=1, cmd=4 READDIR, path='/title/00010004/534d4e50/wiimj2d.sav') -> -106`. The SDK's `NANDGetType` probes a path with `ISFS_ReadDir` and classifies the result: `OK` = directory, `EINVAL (-101)` = file, `ENOENT (-106)` = nothing. `HandleIsfsReadDir` (`nand_isfs.cpp`) returned `ENOENT` for anything that wasn't a directory. It now returns `EINVAL` for an existing file; the next boot went `ExistFileCheck → Load → ProcEnd` and the file select led straight to the world map with no MOVIE scene. (`ResetPersistentStateForCleanRun` no longer deletes the save; `NSMBW_RESET_SAVE=1` does.) Note NSMBW only marks a slot as started when you first reach the map, so a save wiped mid-intro stays "NEW" — that was the earlier "the save file doesn't exist" observation, not a write failure.
4. **Level graphics — the main result.** In 1-1 the HUD, far hills and clouds drew, but the sky was black and the ground, Mario and enemies were invisible. `NSMBW_LOG_DRAW_TEXGEN` (now with a VI-tick gate, a minimum-viewport filter, a draw budget, fog/cull and the viewport/scissor per draw) captured 351 level draws: every tile/model draw (triangle strips, 256×256 CMPR tileset textures, 3-stage TEV) ran with **`vp=(0,0 0x0)` and `scissor=(-342,-342 1x1)`**. The scissor value is the tell: the BP scissor registers store coordinates +342, so "−342, 1×1" means the raw registers were all zero — and a 0×0 viewport rasterises nothing. Root cause is bug class 3 again: `nsmbw_gx_setters_diag.cpp` binds `GXSetViewport` (0x801C9D50) and `GXSetScissor` (0x801C9DA0) natively but never wrote the `__GXData` fields the SDK bodies store — the six viewport floats at `__gx+0x544` and `suScis0/1` at `__gx+0x148/0x14C` — while translated readers still consume them: `GXGetViewportv` (0x801C9D80), `GXGetScissor` (0x801C9E10, inlined into `d2d::Multi_c::draw`, `LytBase_c::SetScissorMask` and the save/restore helper 0x8008A230) and `__GXSetViewport` (0x801C9C80, run from `__GXSetDirtyState`). The level's render-to-texture passes (the 640×72 strips and 32×32 tile-animation viewports seen at the top of the log) save the viewport/scissor, draw, then restore them — restoring zeros. The two overrides now mirror the SDK stores exactly (float stores + `GX_DIRTY_VIEWPORT`; the +342/`<<12` BP encoding + `bpSentNot`). Developer confirmed live: sky, tiles, Mario, enemies and background all render and 1-1 is playable.
5. **Self-test on the map**: a resumed save starts Mario on the start node, and on the map A opens free-look ("Back to Mario"), not the level. The auto-press now taps screen-right once (ticks 30–33 of the map visit), suppresses presses for 90 ticks, then presses **2** on the map (A elsewhere). Also `g_nsmbwCurrentViTick` is published from the tick pump for the draw-log gate.

What broke / what I didn't expect:
- My first 160-draw capture was entirely render-to-texture work (640×72 strip, 32×32 tile viewports) and a second one, filtered to viewports ≥ 400 px, was entirely HUD — the 3D draws were failing the *viewport* filter because their viewport was the bug. Negative results from a filter are evidence too.
- A 90-tick right *hold* on the map put it into free-look mode instead of moving Mario; and pressing A there does the same. Neither was documented anywhere I looked; the developer knew.
- The shell tool unescapes `\\n` in heredocs, so `printf`-style format strings written through Python heredocs got real newlines twice before I switched to `chr(92)` / a script file.
- I killed the developer's running game once by stopping `NSMBWCompiled` before a rebuild. Don't do that when someone may be playing; let the link fail instead.

What I learned:
- **"Raw register = 0" fingerprints.** Scissor `(-342,-342 1x1)` and viewport `0x0` together mean *someone restored zeroed GX bookkeeping*, which points at an override that skipped its guest-side stores — faster than reasoning about which object is missing. Worth remembering alongside the two earlier class-3 cases.
- The SDK encodes "is this a file?" as an *error code* from `ISFS_ReadDir`. When emulating an API, the distinctions between failure codes are part of the contract, not detail.
- One concept used above: `.bss` is the zero-initialised data section — it occupies no bytes in the file, so a loader must clear that memory itself; copying "the rest of the file" into it is wrong by construction.

Regression found right after (same evening): wrong/black patches on the world map, title and levels. Cause: mirroring `GX_DIRTY_VIEWPORT` along with the viewport floats made the guest's `__GXSetViewport` re-emit the XF viewport on every flush with the SDK's +342 centre offset, while aurora encodes/decodes its own viewport with +340, so `NSMBW_LOG_VIEWPORT` showed `ox=660` and `ox=662` alternating frame to frame (a 2 px shift on and off). The HLE call had already applied the viewport, so the override now stores the floats (for `GXGetViewportv`) without the dirty bit; the alternation is gone and the developer confirmed the scenes look right again. Lesson: mirror the *stores* another guest reader needs, not the side effects the host already performed.

What's next:
- Decide whether aurora's viewport offset should become 342 to match hardware (it is self-consistent at 340 today, so only guest-written XF viewports - display lists, `GXSetViewportJitter` - are 2 px off).
- Play further into 1-1 / other levels and log crashes; check pipes, power-ups, the goal pole and the level-clear save (`NSMBW_LOG_NAND`).
- Clouds looked grey and hills washed out in the broken frame — re-check colours now that the viewport is right; fog is logged per draw if needed.
- Commit hygiene: the NAND trace and the draw-log options stay env-gated; prune `*_diag.cpp` files whose purpose is finished.
- Audio output, B/+/−/HOME bindings, strap auto-advance.

## 2026-09-21 — Phase 7 (save import, second level, texture cache)
What I did:
1. **Imported a real Wii save into file 2.** `data.bin` is the Wii's SD-card save export: AES-128-CBC with the public SD key, a 0xF0C0-byte header under a fixed IV, then a `Bk` block and per-file entries each carrying its own IV. Inside was `wiimj2d.sav` from an NTSC-U console (`SMNE`). The save layout, checked against `dMj2dHeader_c`/`dMj2dGame_c` in the decomp and the translated `getSaveGame` (0x800E0470: `this+0x6C0 + i*0x980`) / `getTempGame` (0x800E04A0: `this+0x2340 + i*0x980`): 0x6A0-byte header, three 0x980-byte save files, then their three quick-save copies, each block ending in a standard CRC32 over its own bytes (the header's skips the 4-byte magic). Region only appears in the header magic, so the completed (`mGameCompletion = 0x7E`) NTSC slot went into slot 1 of the PAL file with its own CRC intact and the header untouched. Scripts stayed in the session scratchpad; a backup sits next to the save.
2. **Second level: wrong tileset.** Playing 1-2 from the imported file: stone tiles drawn as 1-1's grass. The pattern (geometry right, shared Pa0 tiles right, sprites/HUD right, level-specific Pa1 tiles showing the *previous* level's atlas) says "stale host texture for a reused guest buffer", not a decoder or texcoord bug. aurora's static texture cache only re-validates a source after `invalidate_static_texture_cache()` bumps its revision, and the only caller was the private sub-command emitted by the *host* `GXInvalidateTexAll`. NSMBW's `GXInvalidateTexAll` is 0x801C7800 (found by searching the translated functions for `lis 0x6600`; the body is `__GXFlushTextureState`, BP `0x66001000`, BP `0x66001100`, flush again — the SDK source), MKW's binding is at 0x80171110, so NSMBW's ran as guest code and its two BP 0x66 writes fell through `handle_bp` unhandled. Fixed in `aurora-main/lib/gx/command_processor.cpp`: BP 0x66 → `invalidate_static_texture_cache()`, before the value dedup. Developer confirmed 1-2 now shows the correct tileset; the 1-1 self-test run still reaches the level with no memory errors. Later the same day the developer played 1-1, 1-Tower and 1-Castle from the imported file with no visible defects — the first boss fights (Larry, `d_en_bossNP`) and the tower/castle tilesets on this port.

What I learned:
- Bug class 1 again (SDK function bound at MKW's address, dead for NSMBW), but this time the guest-side effect is a *hardware register write*, so it could be caught at the command-processor level instead of adding a per-title binding — the same principle as the locked-cache DMA (`PPC_WriteSpr`) and the AI DMA registers. Prefer that level when the effect has a register.
- A texture cache keyed on address+shape is only correct with an invalidation contract; the SDK's contract is BP 0x66, and any HLE that replaces `GXInvalidateTexAll` has to honour both routes into it.
- Read what is in the screenshot before theorising: "which things are right" (Pa0, sprites, HUD) narrowed this to one texture in one run.

What's next:
- Play on through World 1 (1-3, tower, castle) and log what breaks; the tower/castle boss fights exercise the d_en_bossNP REL.
- The `NSMBW_LOG_TEXFMT` diagnostic and the write-generation hooks would show whether other cache tiers (TLUT, copy textures) have the same gap — check the first time a palette texture looks stale.

## 2026-09-23 — Phase 7/8 (input additions, profiler, performance, tile animations)
What I did:
1. **Input.** `=` -> +, `-` -> -, `C` -> shake (also ZL/ZR on a pad), left stick -> d-pad, B -> WPAD B. Shake is not a button in NSMBW: `dGameKeyCore_c`'s helper 0x800B62A0 sets `mIsShaking` when |acc.y - previous| >= 0.28 (SDA2 float 0x8042C8A4) for 4 frames in a row, then the player adds its own cooldowns. A C press therefore feeds an 8-tick synthetic acc.y burst (1.0, 0.5, 0.0, -0.5, repeating - any two samples up to 3 ticks apart differ by >= 0.5, so it still fires if the game only reads every 2nd or 3rd frame) through `KPADStatus.acc`, and the game's own detector does the rest. The remap menu names the PAD slots after their Wii meaning for NSMBW. Developer reports the Switch Pro Controller works; +/-/C/stick not yet confirmed.
2. **Sampling profiler** (`NSMBW_PROFILE_SAMPLER=1`, `runtime/src/product/nsmbw_product.cpp`): a host thread suspends every thread ~500 times a second, unwinds its stack with the x64 unwind tables (`RtlLookupFunctionEntry`/`RtlVirtualUnwind` - the same data C++ exceptions use) and appends a 10 s histogram of whole call stacks to `build_nsmbw/nsmbw_profile.txt`, with presented frames/s and scene per window. `projects/nsmbw/tools/resolve_profile.py` names frames (llvm-nm for the exe, where translated code is `func_<guest addr>`; export tables for Windows DLLs) and prints per-thread busy/wait, self, inclusive and "who called into this DLL".
3. **What it found on the world map (first benchmark only; every item is scene-independent):** main thread 96 % busy (22910 of 23785 samples); 53.6 % inclusive inside the CRT's `getenv` (per-command diagnostic switches), 23.7 % in `WriteFile` (per-frame log lines). See `docs/issues.md` 2026-09-23 for both fixes. Overlay afterwards: 60.0 fps on the map and in 1-1 at 1x (was 24.7 on the map).
4. **Frozen tile animations (placed coins).** See the issues entry: sub-rectangle EFB copies into the tileset atlas never reached guest RAM. Fixed in aurora's `GXCopyTex` + a strided readback in `efb_ram_copy.cpp`. Developer confirmed coins spin.

What broke / what I didn't expect:
- Twice, text written through the shell's heredoc had `\n` turned into a real newline inside C++ string literals; patch scripts now go through files.
- A GQR theory cost time: my first `YrotM` test returned identity, but it had run on another guest thread's registers. The fiber scheduler swaps each thread's full `CpuContext`; the main thread's GQRs were fine throughout. Measure on the thread that does the work.
- The self-test's single right-tap on the map was sometimes swallowed and the run parked on the start node; it now re-taps every 2 s, and after the map holds right + pulses 2 in the level (Mario still dies to the first Goomba - good enough to reach 1-1, not to reach coins).

What I learned:
- An env-var check is not free: on Windows `getenv` is a locked linear scan. A diagnostic "off" switch on a per-draw path has to be cached.
- `GXSetTexCopyDst`'s width is a row pitch. Copies can write *into* an existing texture; a renderer that keys EFB copies by destination address alone will never see them.
- One concept used above: a *stack unwind* reconstructs the chain of callers from a paused thread's registers and stack, using per-function tables the compiler emits; it is what turns "the CPU is in strchr" into "fifo::process called getenv".

5. **Liquids (water / lava / poison) invisible.** Not the tile-animation path after all: liquids are drawn by raw GX code in main.dol, reached from the liquid actors' `m3d::proc_c` draw slots. Static tracing (actor profile 596 -> class-init 0x807B40A0 -> vtable 0x80950B48 in the relocated `d_basesNP` image -> `draw()` 0x807B52F0 -> 0x800EAC30 -> proc entry -> `proc_c_drawProc` -> 0x8000AFA0) found every link intact, so a runtime capture settled it: `NSMBW_LOG_LIQUID` arms aurora's per-draw log from inside the renderer via a GX debug marker (stream-ordered, because aurora processes the FIFO later than the HLE call). The liquid draws had colour writes off - `GXSetDither` was unbound and re-sent the guest's stale copy of BP 0x41. Bound it; water now draws. See `docs/issues.md`.
   The first liquid capture looked like "renderer never called" because the texture-bind trigger's 60-entry cap was used up by the tile animator (0x8000A3D0, just below the renderer) - the range and cap were wrong, not the game. Per-call-site caps since.

What broke / what I didn't expect (liquids):
- Two wrong leads before the capture: a `m3d::pushBack` override (matches the original instruction for instruction) and a "draw gate" on `dScStage_c` bytes 0x120C-0x120E (compares against 7/23/3 - a one-level special case, read at first as `!= 0`). Reading the compare operands, not just the branch shape, would have saved a round.
- The fix exposed a new difference: the sky over water is darker than hardware. Open item; A/B switch ready.

Confirmed later the same day by the developer: 8-Castle lava draws, the Switch Pro Controller stick and buttons work, keyboard `=`/`-`/`C` work, and the one-time stall entering a water level did not recur (most likely my test instance overlapping the developer's, or first-time pipeline builds). New report: item boxes look wrong since these changes.

What's next:
- Regressions from `2688f2c`: item boxes untextured everywhere (1-1 included) and the World 2 map has no ground (objects over black; screenshot from the developer). First check the strided-copy rule against the W2 map's `NSMBW_TEXCOPY` lines (a padded destination width would be misread as a sub-rectangle copy), then `NSMBW_DITHER_LEGACY=1`.
- A/B the dark sky over water with `NSMBW_DITHER_LEGACY=1` (capture_on_log.ps1 on the title demo), then bind/emulate whichever caller differs.
- Missing "Quit?" question text in the exit-level dialog (Yes/No render).
- Post-fix profiler runs across map / 1-1 / 1-2 / tower / transitions to find the next shared bottleneck; check 2x-4x now that tile copies are no longer 1024x1024 x scale each.

## 2026-09-26 — Phase 7 (World 2 map investigation, test tooling)
What I did:
1. **Isolated test runs.** Runtime portable mode (a `portable.txt` next to the exe moves config + NAND into `UserData\`) lets a copy of the exe run with its own save: `projects/nsmbw/tools/portable_shot.ps1` boots a portable copy with the self-test, waits for a scene and screenshots it. The test save puts the developer's completed file into file 1 with `mCurrentWorld = 1` (World 2) and a recomputed CRC; the real save is never touched. `burst.ps1` now uses `PrintWindow`, so captures work when Windows will not bring the game to the front.
2. **Self-test:** alternates A and 2 outside the map (it stalled on file select with A alone).
3. **EFB copy addressing fix** (issues.md 2026-09-26): copies were keyed by the cached address, textures by the physical one; canonicalised.
4. **World 2 ground - not fixed.** Traced the ground's shading end to end with new capture switches: `NSMBW_ARM_ON_TEX=<w>x<h>:<fmt>` (arms the per-draw log when a texture of that shape is bound; the armed dump now includes position/TEX0/CLR0/NRM formats, colour/normal array heads, dualTex and all three rows of the texture and post matrices), `NSMBW_DEBUG_READBACK_SMALL_COPIES` + `NSMBW_DUMP_LIGHTTEX=<dir>` (land small GPU copies in RAM and dump the map's light textures), `NSMBW_LOG_COPYMATCH`, `NSMBW_DEBUG_NO_FOG`, `NSMBW_DEBUG_NO_LIGHTING`. Every input checked is correct; the open theory is a later full-screen alpha composite (details and next step in issues.md).

What broke / what I didn't expect:
- About an hour on World 2 without a fix. Each hypothesis needed a 2-4 minute boot-to-map run; the self-test's file-select stalls cost several. Cheaper next time: arm on the *output* side first (what covers the pixels) before verifying every input of the draw.

What I learned:
- One concept used above: NSMBW's world-map lighting is "light textures" - EGG renders each light set into small ramp textures every frame and models look them up by surface normal; a black ground can come from any link in that chain, which is why it took so many captures.
- Guest memory views are separate host mappings - any cache keyed by host pointer must canonicalise guest addresses first.

What's next:
- W2 ground: test the full-screen A8 composite theory.
- The developer's PC-port feature list (not started): drop quick saves / allow normal saves before completion; fullscreen without borders and sharper output at 4K; performance for iGPUs and Steam Deck; Newer Super Mario Bros. Wii as a launch option; a custom settings/input menu replacing the MKW-derived overlay; online multiplayer. Each needs a viability assessment before any work.
- Still open: dark sky over water (`NSMBW_DITHER_LEGACY` A/B), missing "Quit?" dialog text.

## 2026-09-26 (later) — Phase 12 item 1a (output matches Dolphin)
What I did:
- Compared the developer's port and Dolphin screenshots of the title screen. The port had bars on all four sides, less of the scene left/right, and softer edges, even at 4x.
- Found three separate causes. Each is in issues.md (2026-09-26, "Output quality vs Dolphin"):
  1. `SCGetAspectRatio` was bound only at MKW's address, so the game ran in 4:3 mode and letterboxed itself. It is now bound at 0x801DD310, and the presenter is locked to 16:9.
  2. The F10 render scale was reset to 1x every launch and never applied at startup.
  3. The display-copy deflicker filter was running because NSMBW's init never set `disableCopyFilter`.
- New switch: `NSMBW_RES_SCALE=<n>` sets the render scale at launch for reproducible runs.

What broke / what I didn't expect:
- My first read ("it's rendering at 1x") was wrong for the developer's run. The render really was 4x (2560x1824 per `NSMBW_LOG_COPYDISP_GEOM`), and the blur came from the copy filter.
- Screenshot tooling: `CopyFromScreen` grabbed whatever window was in front (the game was not). `PrintWindow` captures the game window itself.
- Two of my before/after captures landed on different scenes (title vs attract demo), so they were not comparable. The final confirmation is the developer's own view, not a controlled capture.

What I learned:
- Concepts used above:
  - *Anamorphic* 16:9: the Wii renders widescreen squeezed into the same 640-wide frame, and the TV (here, the presenter) stretches it back out.
  - *Deflicker / copy filter*: a vertical blur applied when the frame is copied out for display, meant for CRT TVs.
- Two of the three bugs are one class: NSMBW's own aurora init (`InitializeAuroraWindow`) skipped settings that MKW's `main.cpp` applies (copy filter, render scale). Worth auditing the rest of `main.cpp`'s aurora config against it.

What's next:
- Audit `main.cpp`'s aurora setup against `InitializeAuroraWindow` for other skipped settings.
- Blocky texels on the blurred title-screen background at 4x (not investigated).

## 2026-09-26 (evening) — Phase 12 item 5 (HD HUD via Dolphin texture packs)
What I did:
- Downloaded nymo's HD HUD Tweaks (GameBanana 480785, with the developer's permission).
- It turned out to be a Dolphin *texture pack* (`Load/Textures/SMN/...`), not a Riivolution mod. So the plan's `.LZ` / `<memory>` concerns don't apply to it.
- NSMBW's aurora init never enabled texture replacement. It now does, from Config.toml's `texture_replacements` (issues.md 2026-09-26).
- The pack's `SMN/` folder works unchanged under `build_nsmbw/nsmbw_data/texture_replacements/`. 11 of its 36 files loaded in a boot-to-level run; the developer confirmed the sharper HUD and fonts.

What broke / what I didn't expect:
- Nothing broke. The MotionHint textures went untested because the game only shows that hint to players who haven't used the spin yet.

What I learned:
- *Texture pack* = Dolphin's mechanism: every texture the game uploads is hashed, and a file named with that hash replaces it. It needs no disc or code changes, only a matching hash algorithm. aurora already implements Dolphin's.
- Third setting skipped by NSMBW's own init (after copy filter and render scale). The audit of `main.cpp` vs `InitializeAuroraWindow` is now clearly worth doing.

- The item-box regression came back once the render scale persisted: ? blocks, bricks and coins broke at 4x only.
  - First suspect was texture replacement; an A/B with it on and off ruled that out.
  - The developer then confirmed 1x fine / 4x broken.
  - `NSMBW_LOG_TILECOPY` showed the tile copy geometry was correct at 4x.
  - Cause: the downscale blit that runs only for scaled copies clamped every sample to row 0 (issues.md). Fixed; 4x capture verified.

What's next:
- Scaled tile cache: animated tiles are written back to RAM at native size, so at 4x they look 1x next to everything else. Dolphin keeps them scaled on the GPU and stitches them into an upscaled tileset; aurora needs the same.
- Controller-specific button glyphs: find which textures carry the Wii Remote button art, then choose a replacement root per controller type.

## 2026-09-27 — Phase 12 item 5 (full HD pack, live toggle, controller button glyphs)
What I did:
- Swapped nymo's HUD pack for the full "NSMBW HD v2.81 (DDS)" Dolphin pack (its `SMN/` folder; the optional `~PSX Buttons` variant was left out). nymo's pack is kept in `build_nsmbw/nsmbw_data/texture_packs_inactive/`, not deleted. A boot-to-file-select run indexed 306 of the 312 files and loaded 69, with no load or format failures. I haven't confirmed why 312 files give 306 keys; my guess is duplicate keys across the pack's folders, since the index keeps only the first.
- **Live toggle**: "HD texture pack" checkbox in the F10 Graphics menu, saved to Config.toml `texture_replacements`. NSMBW now always builds the pack index (`allowTextureReplacements = true`), and the config value only picks the starting state. Turning it on or off bumps a revision counter, and `gx.cpp` then drops every cached static texture (`drop_all_static_textures`). A plain cache-revision bump is not enough: the source cache re-validates entries by their guest bytes, which don't change, so it would keep serving the old texture.
- **Button glyphs that follow the bindings**. The in-text button icons ("Press (2) to Start") are characters of `mj2d00_PictureFont_32_RGBA8.brfnt`. I parsed its TGLP/CMAP blocks and decoded the sheets. The layout is two 256×256 RGB5A3 sheets of 7×7 cells, each 32×32 at a 33-texel pitch; glyph index = char − 0x20; the Wii icons are on sheet 0 at `!"#$%&'(`. Its pack name is `tex1_256x256_7b53229a3b86fede_5`.
  - aurora: `aurora_set_texture_patches(hash, w, h, fmt, rects)`. Each rectangle, in native texels, is cleared and filled with a PNG, scaled to the base texture's size. The base is the pack file when the pack is on, otherwise the decoded original, so glyphs work without any pack. `png_io` gained in-memory decoding.
  - runtime: `runtime/src/product/nsmbw_button_glyphs.cpp`. It tracks the last-used device from SDL events (key press → keyboard, gamepad button/axis → `SDL_GetGamepadType`). For each icon it resolves Wii button ← GC PAD bit (fixed by `TranslatePadToWpad`) ← SDL button (live `PADGetButtonMappings`), then picks `<set>/<control>.png`. It re-patches only when that result changes.
  - Art: white icon sets for Xbox, PlayStation and Switch, cut from sheets the developer supplied by `projects/nsmbw/tools/cut_button_glyphs.py` into `projects/nsmbw/assets/button_glyphs/`, and compiled into the exe with `#embed`. `gen_button_glyphs.py` regenerates the glyph table. Keyboard and GameCube pads keep the Wii icons, since there is no art for them yet.
  - Verified: with `NSMBW_GLYPH_TEST=xbox` the title shows "Press (A) to Start" over the HD pack at 4× (screenshot). The log shows `xbox:dpad:north:-:start:back:west:south (6 cells)`, i.e. Wii 2 → south (A), because the config has `y = "south,east"`. The developer confirmed the PlayStation and Switch sets on screen.

What broke / what I didn't expect:
- The developer tested all three sets and reported two problems:
  - PlayStation Erase/Copy (Wii − / +, bound to back/start) showed bare pills. On that sheet, Share and Options are a pill with a faint grey label, and background removal drops the label. Replaced them with drawn white-disc icons (≡ for Options, arrow-out-of-tray for Share) in `cut_button_glyphs.py`.
  - The (2) on "Hold the Wii Remote sideways" stayed a Wii icon, because it is a separate layout texture, not a font character. The HD pack's `SMN/Buttons` holds exactly two such textures, `tex1_40x40_332ba0ec293b70b9_5` (the "2") and `tex1_48x48_6de12cfa944308b1_5` (a d-pad); its `~PSX Buttons` variant replaces the same two. Both are now patched whole. Other screens may use further icon textures that no pack covers; a texture dump would find them. The fix is built but not yet run: the link failed because the game was open.
- I claimed from reading the code that F10 couldn't work in NSMBW (events pumped, never polled). A before/after screenshot of pressing F10 showed the menu opening. The poller is `UpdateAuroraAndProcessEvents()` in `runtime/include/aurora_events.h`, called from `vi.cpp`; my grep only covered `.cpp` files. No change was made.

What I learned:
- *Texture patching vs. replacement*: replacement swaps a whole texture for a file; patching edits rectangles of whichever texture would otherwise be used, so it composes with any pack.
- `#embed` (a C23 feature clang also accepts in C++): the compiler pastes a file's bytes into an array initializer, so assets ship inside the exe with no generator step.
- SDL3 names gamepad buttons by *position* (south/east/west/north), not label. That's why one binding table works for all three pads: Xbox A, PlayStation ✕ and Switch B are all "south".

What's next:
- Licenses for the Xbox and PlayStation icon sheets must be confirmed before the art is committed. The Switch sheet is Zacksly's, CC-BY.
- Keyboard glyph art (keycaps); a "Glyphs: Auto / Wii / controller" override in the F10 menu.
- The 80×76 "shake" prompt textures and the Remote icons (`,` `-`) are still Wii art. Shake is bound to L/R, which the overlay only offers as analog triggers.
- The live pack toggle's own on/off switching has not been exercised in a recorded run yet.

## 2026-09-27 (later) — Phase 7/12 (boot skip, per-context controls, Kenney glyphs)
Supersedes two points of the entry above: the glyph art now comes from Kenney's CC0 "Input Prompts", replacing the sheets cut from store previews (the Xbox pack forbids redistribution and the PlayStation one is a paid Fab listing). So the license to-do is closed.

What I did:
- **Boot skip** (`projects/nsmbw/native/nsmbw_skip_boot_screens.cpp`). The strap warning and "Hold the Wii Remote sideways" screens no longer show, since this port has no Wii Remote support. The game's own `GAME_FLAG_AUTO_SKIP` (0x8042A260 bit 19) alone was not enough. A run with only the flag still faded the strap in, held it for WiiStrapKeyWait's 60-frame minimum, then showed the controller screen, because the flag only ends the *DispEndWait* states (d_s_boot.cpp:589/683/820). Jumping past the states would skip real work (warning end, HOME-menu enable, the sound-load wait). So every state still runs, and each one is made instant and invisible: flag set, `dScBoot_c::mMinWaitTimer` (+268) = 0, and both layouts' `mVisible` (+521) = false. Offsets were read from the translated func_8015CE80 / func_8015D010 / func_8015D0B0. This is applied after every state change (the existing changeStateMethod override) and once per frame. Result: black → title by 9 s (screenshots at 3/6/9 s), boot scene done at call #143 instead of #1369. `NSMBW_SHOW_BOOT_SCREENS=1` keeps the screens.
- **Per-context action controls** (`runtime/src/product/nsmbw_controls.cpp`). Physical controls are bound to actions separately for course / world map / menus, and each action produces its Wii button. Reason: the game gives one Wii button different meanings (2 = Jump / Confirm / enter course; 1 = Run / Back / Items), so one fixed mapping couldn't separate them. Gamepads (port-0 pad, else all pads) and the keyboard are read straight from SDL; the KPAD override calls `NsmbwControlsReadWpad()` instead of `TranslatePadToWpad` (`NSMBW_LEGACY_PAD_MAPPING=1` restores it).
  - Context comes from the scene profile, `dInfo_c::m_startGameInfo.mGameMode` (0x80315E98; title = 2/3), and the game-stop word at 0x8042A228. That address was derived from `isGameStop` (`[r13-22360]`, SDA base 0x8042F980) and confirmed: a 200 ms Escape hold in 1-1 logged `game-stop word 0x0 -> 0x1`, the context went to menu, and it went back to gameplay when the game resumed.
  - The F10 Controller settings menu now shows "NSMBW controls" (tabs per context, click a slot then press, right-click clears, reset) in place of the GameCube presets and mapping table. Saved to `nsmbw_controls.ini`. Verified by clicking: rebinding Jump's key to K wrote `gameplay.jump.key = k,space`, and "Reset to defaults" restored `z,space`.
- **Glyphs follow the context**. Each icon shows the first control bound to the action that produces its Wii button *in the current context*. Logged: 1 → east in menus, west on the map and in a course; A → east in a course, north on the map. A keyboard set (66 keys) was added. The F10 "Button icons" choice (Auto / Wii / Xbox / PlayStation / Switch / Keyboard) is saved as `[controller] button_icons`; its dropdown was not click-tested.
- **Art**: `import_kenney_glyphs.py` converts Kenney's 128 px icons. Kenney cuts the symbol out as transparency, so enclosed transparent areas are filled black (developer: "make the letters black") so they stay readable on light panels. Kenney's PlayStation Create/Options are bare pills, so those two are drawn as white discs (≡ and share-arrow).

What broke / what I didn't expect:
- Unattended runs stalled at file select on *both* input paths (A/B with the legacy mapping), because the self-test's 1200-tick press window ran out there. The default is now 4000; a default run reached 1-1 in ~30 s.
- The first rebind attempt failed: the per-context table was a third popup level that opened over its parent menu, and the parent kept the mouse where they overlapped. Now tabs in one popup; the formerly dead top row rebinds.
- `SendKeys` taps are shorter than a frame and never reach the game, which samples key *state* once per VI frame. Scripts must hold keys (~200 ms) with `keybd_event`.

What I learned:
- *Small-data area (SDA)*: PowerPC games keep small globals near a base register (r13), so a read like `[r13 - 22360]` names a fixed address once the base is known (0x8042F980 here).
- The game-state flags a port needs (pause, title mode) are often a few bytes the decomp already names; reading them beats inferring state from screens.

What's next:
- The GameCube pad glyph set (Kenney has one; SDL's GameCube positions need checking first).
- Glyphs for the 80×76 "shake" prompt textures, which are still Wii art.
- A file-select FPS dip (one capture showed 15.6 FPS there; not reproduced and not investigated).

## 2026-09-27 (evening) — Phase 8 (performance pass 1)
Developer report: "chugging a bit in some levels". Measured first with the sampling profiler (`NSMBW_PROFILE_SAMPLER=1`) on a self-test run into 1-1 at the developer's settings (4x, 120 FPS interpolation, HD pack on). The game thread was busy 62 % of wall time in 1-1; 1-1 held ~59 FPS but with little headroom, and file select ran at 47.5 FPS. `resolve_profile.py` gained `--children FUNC` (a function's immediate callees) for this.

What I did (each measured, same scene):
- **Tileset atlas re-decoded every frame.** NSMBW's 1024x1024 RGB5A3 tileset atlas receives six animated-tile copies per frame. Their RAM write-back changes the atlas bytes, so gx re-decoded it (`DecodeTiled<RGB5A3>` 10.7 % self), hashed it and uploaded 4 MB every frame, only for the scaled tile cache to swap in its GPU composite. New `scaled_tile_cache::lookup_unchanged`: while the RAM *outside* the tile slots is unchanged (masked hash, once per frame), it returns the composite without decoding. The cache now also runs at 1x (it used to bail at `scale <= 1`), so weak machines get the saving.
- **Texture-pack key hashing.** The pack index is now always built, so every new texture got a full XXH64 before looking up the pack. A (width, height, format) prefilter skips the hash unless the pack or a glyph patch has that shape (dumping disables the filter).
- **Sleep timers.** `ProcessSleepTimers` runs ~1000x a second from the scheduler's idle loop and took the mutex, scanned and heap-allocated each time (9.4 % inclusive). An atomic earliest-deadline now skips all of that when nothing is due.
- **Translated-function registry never published for NSMBW.** Only MKW's `main.cpp` called `TranslatedFunctionRegistry::Finalize()`, so every indirect call's lookup took the registry mutex, and the raw-dispatch fast path was off. Calling it from NSMBW's `main` failed validation: *"Generated indirect dispatch profile 'nsmbw' omits translated winner 0x8012e630"* - `PPCMfhid2_HLE_8012e630`, an MKW-address HLE registered by the shared runtime into every product (the known bug class). Omitted winners now go to the dynamic raw-dispatch list with a one-line warning instead of failing; NSMBW logs "omits 1". MKW's table is complete, so it is unaffected.
- **Unbuffered stdio.** `main` set stdout/stderr unbuffered, so every log line cost several `WriteFile` calls (4.3 % in 1-1, and hitches at scene changes that log). Now 64 KB buffers, flushed every 250 ms by a background thread, on SIGABRT and in the access-violation handler; `NSMBW_UNBUFFERED_LOG=1` restores the old mode.

Results: 1-1 game thread 62 % -> 50 % busy (real work excluding the timer-arm syscall ~58 % -> 44 %); file select 47.5 -> 54.6 FPS; the world map was already at 60. Whole process during play: 0.64 cores on average, 927 MB working set (1.2 GB private). Correctness: the ? blocks, bricks and coins animate at 4x and at 1x (screenshots; `NSMBW_RES_SCALE=1`).

What broke / what I didn't expect:
- I briefly thought the fast path had broken the ? blocks (a 4x capture showed them blank). A per-copy log showed all tile copies arrive at 4x, and more captures showed the "?" at every rotation angle. The blank frame was the spinning "?" edge-on, not a bug.
- Every audio block runs the SDK's AX library as translated code: `Audio_HLE_Tick` is now ~36 % of the game thread's busy samples. The float-heavy part (func_801A39C0 and neighbours, 0x801A0000-0x801A4000) is most likely AXFX reverb/aux processing, which runs on the CPU on real hardware too.

What I learned:
- Profile "busy" includes waiting-shaped work (arming a wait timer, the idle loop's per-millisecond service pass); compare real work, not just busy.
- A data structure that "changes every frame" may only change in known places: hash around those places and the per-frame cost disappears.

What's next:
- Native (SIMD) replacements for the hot AX routines, after identifying them precisely (AXFX reverb is the prime suspect).
- Memory: 927 MB working set, mostly GPU-side textures (4096^2 atlas at 4x, 2048^2 pack textures) and driver mappings - measure and trim.
- GPU side is unmeasured: at 4x with 120 FPS interpolation a weak GPU is the likelier bottleneck in heavy levels; add GPU timing.
- The build targets x86-64-v3 (AVX2), so CPUs without AVX2 cannot run it at all. "Runs on anything" needs a v2 build or runtime dispatch - a decision for the developer.

## 2026-09-27 (night) — Phase 8 (frame interpolation: 120 locked, 180 improved)
Developer report: 180 FPS interpolation only reached ~130 (~100 in menus) on an RTX 4060 with a 180 Hz monitor, and the saved 180 only took effect after re-selecting it in F10.

What I did:
- **Saved F10 settings were never applied at startup.** `settings_overlay::InitializeRuntimeSettings()` (interpolation target, volume/mute, display mode, skip-unready-pipelines) is called by MKW's `main.cpp` only. A `NSMBW_LOG_INTERP` run logged `target=0` with Config.toml at 180. NSMBW now calls it after the window's first frames. This is the fourth "NSMBW init skips what main.cpp does" item.
- **New diagnostics** (all env-gated): `NSMBW_LOG_INTERP=1` prints, every 2 s, presented and real game FPS, retraces per game frame (0/1/2/3+), interpolation counters (late / low-match / replay-unsafe), production vs end_frame time for kept-up and late frames, and the producer's FIFO-drain wait for the render worker. `AURORA_LOG_WORKER_TIMING=1` prints the worker cycle's phases (renderer lock, seal and its parts, prepare, overlapped encode), interpolation matching time, and the presenter's per-present surface lock / acquire / submit / schedule wait / Present.
- **What the measurements showed**, in order:
  - Interpolation made the *game* drop to ~51 real frames/s in 1-1 (60 with it off). Each late frame also loses its interpolated slots.
  - `end_frame` never blocked. The game waited in `fifo::drain` for the worker to prepare the next frame: 500-900 ms per 2 s, up to 75 ms at once.
  - The worker's seal phase spiked to 20-380 ms. Interpolation matching was < 0.7 ms, so matching was not the cause.
  - GPU load was 40-60 % at full clocks, and halving the resolution (2x) still stalled, so not GPU horsepower.
  - The presenter's surface acquire (`GetCurrentTexture`) averaged 6.6-8.6 ms per present, with peaks of 59 ms, against a 5.5 ms budget at 180 Hz. It blocks until a swapchain buffer is free, inside Dawn's device lock, so every Dawn call on the worker waited behind it.
- **Fixes:**
  - The presenter now waits for the previous present's GPU work (`Queue::OnSubmittedWorkDone` + `Instance::WaitAny`, 50 ms cap) *before* acquiring, outside Dawn's lock.
  - Tile copies the scaled tile cache owns no longer read back to RAM (a GPU->CPU sync per copy per frame that nothing read; `note_tile_copy` now reports ownership).
  - The static texture source caches sweep amortized: a fixed 512-entry threshold re-swept the whole map on every insert when nothing was freeable (17.7 % of the game thread on the world map).
- Tested and reverted: 4 staging-buffer slots instead of 3 (no improvement).

Results (self-test run, 4x, HD pack): **120 FPS mode holds 120** in 1-1, the world map and file select (dips only at scene loads). 180 mode: 1-1 135-160 (was 120-147), world map 119-155 (was 81-87), real game rate 47-53 (was 37-39).

What I learned:
- Lock coupling across threads can make an idle CPU and a half-busy GPU look like "too slow". The per-phase timers found it where the sampling profiler could not, because waits look like idle time there.

What's next:
- 180 still misses frames. The remaining worker stalls are EFB-probe downloads (`ensure_native_texture` creating resources per frame) and `gfx::end_frame`, both still contending for Dawn's device lock with the presenter. Fixing that means presenting from a path that does not share the lock, or caching those downscale textures.
- The Vulkan A/B did not take effect (the run logged present mode Immediate), so it is untested.

## 2026-09-27 (night, later) — Phase 7 (World 2 map ground fixed)
What I did:
- Reproduced the black World 2 sand with the portable test copy (W2 save). Checked the output side first, as the 2026-09-26 entry advised: a new switch, `NSMBW_DEBUG_TEXWHITE=<w>x<h>:<fmt>[,...]`, makes aurora sample solid white for textures of those shapes.
  - Light textures white: the ground stayed black, so they were not the cause.
  - The 256x256 CMPR "ground" texture white: only the fortress changed. The previous day's traced draw was the fortress, not the ground.
  - A group of large textures white: the dunes appeared. Bisected to two CI8 (palette) textures.
- `NSMBW_LOG_TLUT` showed `GXLoadTlut` calls but no `GXInitTlutObj`, and `GXInitTlutObj`/`GXLoadTlut` were bound only at MKW's addresses. Bound them at NSMBW's (0x801C7660 / 0x801C7690, identified from the translated bodies), and made the load HLE decode guest-built TLUT objects. Details in issues.md.
- Result: golden sand dunes (screenshot); title, W1 map and 1-1 unchanged.

What broke / what I didn't expect:
- The first decode used a 21-bit address mask and gave grey dunes: these palettes are in MEM2, and the SDK stores 24 bits. Grey = the right geometry sampling the wrong memory.

What I learned:
- Forcing an input to a known value (white) answers "does this input matter?" in one run. It is the output-side test the previous day's advice asked for, and it found in 20 minutes what input-by-input verification missed in an hour.
- *CI / palette texture*: pixels store indices into a separate colour table (TLUT) loaded into texture memory; if the table never arrives, every index maps to nothing.

## 2026-09-27 (night, latest) — Phase 11 (first run on another PC; release package)
What I did:
- A friend ran the build on their own PC: `NSMBWCompiled.exe` plus the 8 DLLs it imports that aren't part of Windows (listed with `llvm-objdump -p`), and their own PAL disc extracted with Dolphin. Getting it to boot took five launches, each stopping on a different problem:
  1. "No DVD root is configured": `dvd_root` was still commented out in Config.toml.
  2. The same error again: the path was written as `"C:\Users\..."`. In TOML's double-quoted strings a backslash starts an escape, so the whole file failed to parse, and the runtime fell back to defaults without surfacing that to the player. Fixed with single quotes.
  3. "Unable to initialize managed NAND": no `wii_bootstrap` folder next to the exe.
  4. "Configured NAND root is not an existing directory: D:\WiiNand": the template's example `nand_root` line had been uncommented along with `dvd_root`.
  5. Crash after `AIInit`: missing `dsp_coef.bin`.
  After that it ran.
- Problems 3 and 5 were real gaps in the build (issues.md, same date). Both files are looked up next to the exe, then in the source tree, and only MKW's CMake setup copied them next to the exe. `NsmbwProduct.cmake` now copies them too.
- Added `projects/nsmbw/tools/package_nsmbw.ps1`. It builds `dist\NSMBWCompiled-<commit>[-dirty].zip` (70 MB, 23 files) from an explicit required-file list and fails loudly if a file is missing. It includes `projects/nsmbw/tools/PLAYING.txt` (requirements, Dolphin extraction, the Config.toml pitfalls above, controls).
- Verified the package from a folder outside the repo: 40 s through boot → title → opening movie, with no crash. Control: the same folder without `dsp_coef.bin` gave the friend's exact exception after 7 s.

What broke / what I didn't expect:
- Every run on the development machine starts inside the checkout, and the runtime's source-tree fallback silently supplied the missing files there. A clean build folder had never been tested, and couldn't be from inside the repo.

What I learned:
- A package has to be tested from outside the source tree. Otherwise the same fallback that makes development convenient hides whatever the package is missing.
- *Import table*: the list of DLLs an exe needs Windows to load before `main` runs. `llvm-objdump -p <exe>` prints it, and any entry Windows doesn't ship has to travel with the exe.

What's next:
- Fix the four setup problems now listed under "Open / unconfirmed items" in issues.md: MKW wording in the DVD error and config template, TOML parse errors shown as "no DVD root", the `nand_root` example trap, and the window/video reset on every launch. They're documented in `PLAYING.txt` for now.
- Before any public release: the license check in Phase 11. The exe contains translated game code, so how a release is distributed is still an open decision.

## 2026-09-28 — Phase 8 (180 FPS interpolation at 4x)
All measurements from portable copies (own UserData; the developer's Config.toml and save are no longer edited for tests) at 4x, 180 FPS target, RTX 4060, 180 Hz monitor.

What I did (each step measured):
1. **Proved the cause.** `AURORA_DEBUG_SKIP_SLOT_PRESENT=1` drops interpolated slots before any presenter Dawn call. With it the game held 60.0-60.5 real frames/s with 0 late frames, worst seal 1.4 ms, worst FIFO-drain wait 2 ms. Without it: 44-46 frames/s, 16-30 late per 2 s. So the presenter's Dawn calls alone caused the stalls. aurora requests Dawn's `ImplicitDeviceSynchronization` (one mutex for every Dawn call), so any presenter call that blocks inside Dawn stalls the worker and then the game.
2. **Found which call.** Timing `GetCurrentTexture` separately showed it at 0.02 ms once preceded by a wait. The yesterday's `Instance::WaitAny` wait itself (4 ms average, 14 ms max) also blocks inside the device lock.
3. **Poll instead of blocking.** The presenter registers `OnSubmittedWorkDone` in `AllowProcessEvents` mode, then polls `ProcessEvents()` (holds the lock for microseconds) and sleeps 200 us between polls. Result: game 60.5 frames/s, 0 late, drain wait under 1.6 ms. Presented only 120-147, because it waited for the previous present's GPU work.
4. **Wait for present N-2, not N-1** (a ring of two completion flags): 127-137. At 2x this already locked 180.0.
5. **Replay slots skip resolve-only passes.** A render-to-texture / EFB-copy source pass whose next pass clears colour and depth is not re-drawn on interpolated slots; its texture came from the native render and its resolve is not re-run. Result: 145-159 at 4x. GPU load 63-68 %, so not GPU-bound.
6. **Mailbox present mode on D3D12.** Three presents in flight made `GetCurrentTexture` block in-lock again (3 ms average), so D3D12's Immediate swapchain has only 2 buffers. `AURORA_PRESENT_MODE=mailbox` (new override) gave 177-180. Mailbox is now the default on D3D12 as on Vulkan: it does not tear, at a cost of up to one refresh of latency.

Results on a copy of the developer's save, 4x / 180, no overrides: 1-1 holds 180.0 in steady play (dips at level start and death); World 1 map mostly 162-180 with 1-7 late frames per 2 s (was 15-30); game 60 real frames/s.

What I learned:
- With a single device-wide lock, "wait for the GPU" must never happen inside the API. Poll with a non-blocking check and sleep outside it.
- A double-buffered swapchain puts a hard floor on presentation latency: each present waits for the one two back. That is invisible at 60 Hz and decisive at 180.

What's next:
- The residual map lates (1-7 per 2 s) come from the game side (EFB-probe downloads in the seal).
- Watch for Mailbox side effects on other setups (window capture, VRR displays); `AURORA_PRESENT_MODE=immediate` restores the old mode.

## 2026-09-28 — Phase 7/12 (Wii Remote tilt; save and character investigations)
What I did:
- **Tilt.** Added "Tilt remote left/right" to the in-course bindings (F10 → Controller settings → NSMBW controls; defaults A / D and right stick left / right, sticks proportional). Tracing how the game reads tilt:
  - The tilt actors call `getAccVerticalAngleX` (0x800B5CA0), which returns an angle the controller update (`func_800B61F0`) writes each frame.
  - With no extension that angle is `0x4000 × KPADStatus.acc_vertical.y`, a field KPAD derives from the accelerometer (0x801EB170).
  - Our KPAD override replaced the whole read and left the field zero, which is bug class 3 again. It now writes `acc_vertical` as a tilted real remote would.
  - Log evidence in 1-1 (portable copy, `NSMBW_LOG_TILT`): D → game angle −0x4000, A → +0x4000, back to 0 on release.
- **Where tilt is used:** mapped the game's sprite table (0x8030A340, 484 × 0x28 bytes) from sprite ID to actor profile and scanned every `Stage/*.arc` for the tilt actors. They appear in 01-05 and 01-20 (World 1), 03-20/21 (boss seesaw), 05-22, 06-03, 06-24, 07-03, 07-22, 07-24, 08-22 and 09-05.
- **Investigation: permanent save before beating the game.** The world-map menu decides in exactly two places, both reading the permanent save slot's `mGameCompletion & FINAL_BOSS_BEATEN` (bit 0x02):
  - 0x8077AA10 picks the button text: message 7 "Quick Save" unless beaten, then 4 "Save".
  - 0x8092FC30 is the menu's item-selected handler. Unbeaten, it enters `dCourseSelectManager_c::StateID_InterruptSave...` (Nintendo's name for quick save: suspend and quit to title); beaten, it enters `StateID_Save...`.
  - Other readers of that bit are the file-select stars (0x80796080 / 0x80796250 / 0x8077D9A0) and the routine that sets it after W8 (0x801028D0). None of them gates saving.
- **Investigation: player 1 character.** Each player's character is `daPyMng_c::mPlayerType[4]` (0x80355160, u32 per player: 0 Mario, 1 Luigi, 2 Yellow Toad, 3 Blue Toad - *corrected 2026-11-15: 2 is Blue Toad and 3 Yellow Toad; NSMBW-Decomp's enum names swap them*); the Add/Drop Players screen is the `dCharacterChangeSelect*` classes in d_basesNP. Experiment: a new env switch `NSMBW_DEBUG_P1_CHARACTER=<0..3>` writes `mPlayerType[0]` while on the world map only. With `=1`, 1-1 loaded with Luigi as player 1: model, HUD head icon and his own life count (screenshot `p1luigi_lvl4_0.png`).

What broke / what I didn't expect:
- I first read `func_800B61F0`'s branch backwards and fed acc.z. That path is the extension (nunchuk) one; the log showed acc.z moving and the angle not.
- Screenshots: `shot.ps1` copies the screen, so a run while another window was in front captured that window. `burst.ps1` (`PrintWindow`) captures the game window itself.
- Scripted key holds only land in a narrow window: the self-test finishes the level about 10 s after it loads, and on the map tilt is 0 by design. Two of four runs pressed at the wrong time.
- (Later the same day.) Tilt direction was reversed on a real platform (developer: A tilted right, D left). The sign had been derived from Wii Remote documentation for the raw Y axis, the one step not taken from this game's code. Flipped in `nsmbw_kpad_overrides.cpp`; the log now shows D -> +0x4000, A -> -0x4000, and the on-screen check is back with the developer. Lesson: a sign derived partly from outside documentation is a guess until tested against the actual thing it moves.

What I learned:
- "The game reads the right field" and "our override fills the right field" are separate checks. The log that prints both input and the game's derived value found the gap in one run.
- *Sprite vs profile*: a level stores sprite numbers; a table in the game turns each into an actor type (profile). Mapping the table lets you search all levels for an actor without playing them.

What's next:
- Confirm tilt direction on screen in a level with a tilt platform (01-05 or 01-20), and that a shake still registers while tilted.
- Character: check the parts that may assume player 1 = Mario: the course-intro card (showed x05 while the level HUD showed Luigi x04; too dark to see whose head), the world map model, cutscenes and the ending, and whether file load or the Add/Drop screen resets `mPlayerType[0]`. Then decide on UI (reuse the Add/Drop screen vs an F10 option).

## 2026-09-28 (later) — Phase 12 (full save from the world map before the game is beaten)
What I did:
- Replaced the two functions that choose Quick Save with native overrides (`projects/nsmbw/native/nsmbw_wm_full_save.cpp`):
  - 0x8077AA10 sets the button text.
  - 0x8092FC30 runs the selected item.
- Each is a structural copy of its translated body (the approach `nsmbw_exi_imm_wait.cpp` already used), with one line changed: the `mGameCompletion & FINAL_BOSS_BEATEN` test reads as "beaten". So the menu takes the branch the game itself takes after the final boss, and every other store the functions make is kept.
- The saved flag is untouched. It still means "final boss beaten" for the file-select stars and anything else that reads it.
- These are the first overrides at REL addresses. Regenerating the shard manifest dropped the unique-function count from 41,043 to 41,041, i.e. the REL translation excluded exactly these two.
- Evidence (portable copy of a World 1 save; `NSMBW_LOG_STATE_CHANGES=all`):

  | | before (`dist\` build from `70304b2`) | after |
  |---|---|---|
  | Button | "Quick Save" | "Save" |
  | States | `InterruptSaveButtonSelect → InterruptNowSave → InterruptSaveEndAnimeWait → TitleSceneChangeWait` (saves, quits to title) | `SaveWindowOpen → SaveButtonSelect → NowSave → SaveEndAnimeWait → KeyWait` (saves, stays on the map) |

  `wiimj2d.sav` was rewritten during the save, and relaunching that copy resumed on the World 1 map.

What broke / what I didn't expect:
- In chat I first described 0x8092FC30's branch the wrong way round ("bit clear -> +608"). Re-reading it: bit clear jumps to +992. Forcing "beaten" instead of picking a state ID by offset made the question irrelevant, and the state log confirmed the result.
- The scripted run: after the save returned to the map, the self-test resumed presses once the scene changed and entered 1-1, and the capture then showed a 2560x1440 level. That was the test harness, not the save. Only the scratchpad copy was running (checked with `Get-Process`).

What I learned:
- To change one decision inside game code, a copy of the translated body with a single marked edit is safer than a hand-written reimplementation: it keeps every store (bug class 3) and is easy to review, because the diff against `build/.../func_<addr>.cpp` is one line.
- *Quick save vs save* in NSMBW: a quick save ("interrupt save") writes the slot and quits to the title; a full save writes it and stays on the map.

What's next:
- Not checked: whether anything else behaves differently on an unbeaten file after a full save (e.g. whether a previous quick save left in the slot interacts with it). 0x8092F940 also enters the quick-save chain from a place not yet identified; it is not overridden.

## 2026-09-28 (night) — Phase 12 (Exit from uncleared courses) and a REL memory overlap
What I did:
- **Exit from any course.** The pause menu's Exit is gated in three places, all by `dGameCom::isNowCourseClear` (0x800B4E30), which has no other caller in the DOL or any REL:
  - `Pausewindow_c::create` greys the button (`P_shadowBlack`).
  - The cursor move (0x800D0CF0) refuses button 1.
  - The confirm (0x800D0DA0) rejects the press.

  The body is a pure query (reads only), so `nsmbw_pause_exit.cpp` overrides it to return true. Enemy courses (mLevel1 32..34) stay locked by their own check. The developer confirmed Exit works from an uncleared 1-1; a portable run showed the Exit button no longer greyed.
- **Blank Exit confirmation, traced.** The developer saw no text in the "return to map?" window. Steps:
  1. `NSMBW_LOG_MSG=1` (new, `nsmbw_msg_lookup_diag.cpp`, a logged copy of `EGG::MsgRes::getMsg`) showed the main message lookup failing: group 0, index `0x46520000`, no entry. The Yes/No button labels resolved fine.
  2. The window's type is correct (`mType` = 12, RETURN_TO_MAP, set by 0x800D1010). But the MainMsgIDs table it indexes (`d_profileNP`, guest 0x8076A5F8) reads `... 61 62 | 0x46520000 0x004FCFA0 0 0 | 67 ...` in memory against `... 61 62 | 63 64 65 66 | 67 ...` in the REL file.
  3. `NSMBW_WATCH_WRITE=8076A628` (new, a per-tick poll in the tick pump) found the change at tick 4 in the boot scene, right after NW4R sound and AX mixer calls. So it isn't caused by the Exit change: the plain Exit from a cleared course reads the same entry.
- New test switch `NSMBW_AUTO_PRESS_STOP_IN_LEVEL=1`: the self-test stops pressing once in a level, so a script can use the pause menu. Its in-level walk had killed Mario and returned to the map before the pause.

What broke / what I didn't expect:
- Two scripted runs didn't test anything: the developer closed one window (the old build, correctly showing Exit locked), and in another the walk killed Mario first. Both are test-harness issues, not game ones.
- I first labelled getMsg's arguments wrong (it is `getMsg(group, index)` in r4/r5, not one packed id in r4).

What I learned:
- A value that is neither a valid index nor in the file is a strong hint of memory corruption rather than a logic error. Comparing the table in memory with the table in the REL file located it in one step.
- *Arena / heap*: the arena is the free RAM the game carves its heaps out of at boot, and every later allocation comes from those heaps. Data placed in the arena without a heap allocation is invisible to the allocator, which will hand the same bytes to someone else.

What's next:
- Fix the REL overlap properly: find which heap block owns 0x8076A628 at tick 4, then either reserve the four REL ranges from the arena or restore the images at the point the game would load them. Until then any REL data may be silently overwritten. Tracked under "Open / unconfirmed items" in issues.md.

## 2026-09-28 (late night) — Phase 6/12 (REL memory overlap fixed)
What I did:
- Measured where the game's dylink heap lives (`NSMBW_LOG_REL_HEAP=1`, new): [0x80767660, 0x80C675D8), with all four pre-placed REL images inside it. The garbage in `d_profileNP` turned out to be an ExpHeap free-block header (`'FR'`, size = the rest of the heap).
- First fix: allocate each REL's block when the game would have loaded it (at `load_async`/`link`). `d_profileNP` landed exactly on its image, but the header still appeared, in the same tick. A dump of the heap's block lists showed the heap itself was consistent: the header was a **leftover** from a temporary ~8 KB allocation that the game made and freed before the link. The other three RELs didn't land on their addresses either.
- Final fix: reserve all four ranges inside `createDylinkHeap` (0x8016EC60), while the heap is empty, using padding blocks to place each one exactly (`nsmbw_dylink_heap_reserve.cpp`). Result: 4 of 4 reserved at their addresses; the table word stays intact; no failed text lookups.

What broke / what I didn't expect:
- Scripted menu navigation kept failing. Fixed-delay presses landed mid-animation, and arrow keys sent with `keybd_event` without the extended-key flag arrive as numpad keys, which nothing is bound to. That also explains the earlier "down, down" presses that never moved a cursor. Even with the extended flag the Down press did not register, so the on-screen check is with the developer.

What I learned:
- Freeing a heap block does not erase its header bytes. A stale header in memory the heap no longer uses is harmless on a console, because the next owner overwrites it. It only did damage here because the REL's contents had been placed there before the heap's transient use, which is the opposite of the console's order.
- A heap dump before and after an allocation separates "the heap's bookkeeping is wrong" from "someone wrote stale bytes"; the two look identical from the corrupted memory alone.

What's next:
- Developer: confirm the Exit confirmation now shows its text.
- First release.

## 2026-10-11 — Release v0.1.0 (no-setup first launch)
What I did:
- Separate release build: `build_release\`, configured with `-DNSMBW_RELEASE=ON`. Only that build compiles the first-launch disc setup (`runtime/src/product/nsmbw_disc_setup.cpp`); `build_nsmbw` is unchanged.
- First launch with no valid `dvd_root`: a dialog asks for the disc image (.rvz/.iso/.wbfs) or an already-extracted folder. An image is extracted by the bundled `DolphinTool.exe` (from the official Dolphin 2609a x64 release, GPLv2+; licenses in `licenses\`) into `disc\` next to the exe. The disc is checked for SMNP01 rev 1, and the path is saved to Config.toml.
- The player-visible "Mario Kart Wii" text (Config template, DVD error) now says NSMBW in this game's builds. `PLAYING.txt` setup is down to "extract, run, pick your disc". The package is `dist\NSMBWCompiled-v0.1.0-<commit>.zip`.

What broke / what I didn't expect:
- Extraction took about 2 s, not minutes: the game's data partition is only 342 MB.
- The release configure failed until it was given ninja's and clang's full paths; neither is on the default PATH.

What I learned:
- A *GPL-compatible* tool (Dolphin is GPLv2-or-later, this repo GPLv3) can be shipped next to our exe as a separate program, so its disc-format and decryption code does not have to be ported. Shipping it only requires including its license.

What's next:
- Developer: click through the real dialogs once. The automated test used the `NSMBW_SETUP_IMAGE` hook, which skips them.


## 2026-10-11 (later): v0.1.0 follow-up (no console, F10 hint)
What I did:
- The developer confirmed the release works end to end, including the real dialogs.
- Release builds now link with `-mwindows`, the *GUI subsystem*: Windows doesn't open a console for the exe. `llvm-objdump -p` reports `Subsystem 2 (Windows GUI)`. stdout/stderr go to `nsmbw_data\NSMBWCompiled.log` instead, rewritten on each launch; `PLAYING.txt` now asks for that file in bug reports.
- The first-launch dialog and a new "disc is set up" box tell the player that F10 opens the settings menu.

Verified: the packaged zip, run outside the repo with `NSMBW_SETUP_IMAGE`, had no conhost child process, its window was titled NSMBWCompiled, and the log (183 KB) shows the scene sequence BOOT -> 6 -> 7 -> 5 -> 10 -> 8.


## 2026-10-12 — v0.1.0 follow-ups (multiplayer input, HD pack setup, glyphs)
What I did:
- **Multiplayer input** (`7dc53c3`): the input HLE only ever presented Wii Remote channel 0, so a second pad moved Mario instead of joining. Player N is now the Nth connected gamepad (keyboard = player 1); `KPADRead` keeps per-channel state and the WPAD control blocks mark channels below the player count connected each frame. Details in `docs/issues.md`.
- **HD pack in first-launch setup** (`07e3863`): after the disc step, the release asks for an optional Dolphin texture pack folder, finds `SMN` in it, copies it to `nsmbw_data\texture_replacements\SMN` and sets `texture_replacements = true`. Test hook `NSMBW_SETUP_TEXTURES=<dir>`.
- **Glyphs** (`812ad7d`): symbol keycaps for Backspace/Enter/Shift/Space/Tab, and smoother glyph downscaling when no pack is installed (bilinear base upscale + n×n averaging; previously one sample per pixel, *point sampling*, which drops thin lines).

What broke / what I didn't expect:
- `mPad`'s 0x8042A758, which the old code set to 1 as if it were a player count, is a polling interval in `beginPad` (0x8016F360).

What I learned:
- Faking per-channel SDK state for channel 0 only is invisible in single player and only shows up when a second device appears.

Verified: single player still boots to a level (`connected remotes: 0 -> 1`); the packaged zip installed a full pack (312/312 files, "Indexed 306 texture replacements"). Not verified: two controllers, glyph appearance on screen.

What's next:
- Test with two controllers; look at the keyboard glyphs without a pack.


## 2026-10-16 — Texture and shader loading: cost measured, cache plan
What I did:
- Read how shaders and textures reach the GPU, then measured them with a cold-vs-warm A/B: two 100 s self-test runs of the same exe and save (portable copy, HD pack on, D3D12 on an RTX 4060, `NSMBW_PROFILE_SAMPLER=1` + `NSMBW_LOG_INTERP=1`). The only difference was whether `nsmbw_data/Cache/` was empty.
- **Shaders already have a full cache in aurora**, in three layers:
  1. in memory, a map from pipeline-config hash to compiled pipeline;
  2. `pipeline_cache.db`, a list of every pipeline config ever used (a *recipe*, not compiled code), which is recompiled on 22 background threads at boot ("prewarm");
  3. `dawn_cache.db`, Dawn's compiled-shader blobs. With this, the prewarm is a lookup rather than a compile.
  When the cache is warm it works: "Pipeline prewarm finished: 233 pipelines in 0.0 s (Dawn blob cache: 923/923 hits)".
- **What a cold shader cache costs.** The cold run compiled the same 233 pipelines on first use. Its worst frames in the first 40 s were 186, 174, 154, 452, 509 and 591 ms, and two 2-second windows fell to 28.5 and 41.5 game FPS. The warm run's worst frame in the whole run was 30 ms, and it never dropped below 57 FPS. Compilation itself runs off the game thread (about 8 compile threads were busy in the cold boot window and none in the warm one). The game thread still stalls, though, presumably where a draw has to wait for its pipeline (the persistent-pass wait in `pipeline_cache.cpp`). That last part is not proven.
- **The cache is thrown away on almost every launch (bug, not fixed yet).** `ResetPersistentStateForCleanRun` (`nsmbw_product.cpp`) wipes both cache DBs whenever `.last_run_unclean` survives, and only an `atexit` hook removes that marker. Closing the window goes through `ExitForAuroraWindowClose` (`runtime/include/aurora_events.h`), which calls `ExitProcess(0)` on purpose and so skips every `atexit` handler. Reproduced: CloseMainWindow → the process exited → the marker was still there (timestamped at that run's start) → the next launch logged "Reset: previous run did not exit cleanly - wiped 6 pipeline/shader cache file(s)". So a player gets the cold-cache hitches on every launch. Test runs do too, because `run_nsmbw.ps1` force-kills the game: all 40 of the most recent `build_nsmbw/*.err.log` start with "Dawn cache schema changed; recreating", which is what a fresh DB logs.
- **Textures already have a thorough in-memory cache** (`gx.cpp`). It has several tiers: per texture object, per source address+shape (validated by guest write generations and an XXH3 digest), palette, and EFB copies. It has no disk tier, but the profile says one wouldn't help:
  - Decoding GX formats (`convert_texture`) is 4-8 samples per 10 s window, about 0.2 % of the game thread.
  - The cost on a miss is GPU resource creation: `new_dynamic_texture_2d` (D3D12 CreateTexture/CreateView) took 61-79 samples (about 140-180 ms of game-thread time per 10 s) in scene-load windows.
  - HD-pack textures are read from disk synchronously on the game thread. `read_binary_file` took 123 samples (about 290 ms) in the cold-OS-file-cache boot window and 37 samples in the warm one. Parsing the DDS is negligible (8 samples).
  - None of these showed up as a hitch above 30 ms in the warm run.

What broke / what I didn't expect:
- `Test-Path` in PowerShell reported the marker missing while `Get-ChildItem -Force` listed it. The relaunch log settled it.
- With async compilation and "skip unready pipelines" on, I expected a cold cache to show up as pop-in, not as 0.5 s stalls. The stalls are there.

What I learned:
- An exit path that skips `atexit` also skips anything else registered there. Here that includes aurora's shutdown, so the pipeline-cache writer's queued rows and the final `serialize_pipeline_caches()` are skipped on window close too.
- *Pipeline* (concept): on a modern GPU API, every combination of shader + blend + depth + vertex-layout state is compiled into one immutable object before it can draw. GX lets the game change any of those per draw, so the port meets new combinations as the game runs and compiles them the first time. That first compile is what a pipeline cache avoids.
- Earlier performance numbers in this log (2026-09-27/28) came from cold-cache runs, so their first ~40 s included compile stalls. The steady-state numbers are unaffected.

What's next (cache plan, in order):
1. **Window close counts as a clean exit.** Before `ExitProcess`, remove the marker (a hook the product registers) and drain aurora's pipeline-cache write queue, plus Dawn's pipeline-cache serialize. Verify: close the window, relaunch, see "Pipeline prewarm finished … hits" and no "wiped".
2. **Narrow the crash marker to what it protects against.** The 2026-09-19 failure was an abort *inside the boot prewarm*. Arm the marker before the cache load and clear it when the prewarm queue drains, so a later kill or crash no longer costs the cache. Verify: kill mid-level, relaunch warm.
3. **Ship an NSMBW seed `initial_pipeline_cache.db`.** It holds recipes only (about 0.9 MB after this run), so it is GPU- and driver-independent, and aurora already merges a bundled seed at boot. A first launch on a new PC then compiles every known pipeline at boot instead of mid-level. Needs: a collection run through all worlds, a regeneration step whenever `GXPipelineConfigVersion` changes, and the boot compile time measured on a cold Dawn cache.
4. **Textures: no disk cache.** Instead: (a) prefetch the HD pack's file bytes on a background thread at boot (as Dolphin's "prefetch custom textures" does; 174 MB for the full pack), with the current synchronous read as the fallback; (b) count `new_dynamic_texture_2d` calls per scene load, and pool GPU textures by (w, h, format, mips) only if the count justifies it.


## 2026-10-16 (later) — Window-close cache fix; texture memory leak found and fixed
What I did:
- **Plan item 1 done**: closing the window no longer throws away the shader cache. Details in `docs/issues.md`. Verified: close → relaunch logged "Pipeline prewarm finished: 226 pipelines in 0.0 s (Dawn blob cache: 886/886 hits)" and no wipe.
- The developer reported an Iris Xe laptop at 1x with interpolation off: about 30 fps, falling toward 3 fps over time. A steady decline points to something that grows, so I sampled memory every 10 s over 6-minute self-test runs (map → level → map, repeated).
  - **Memory grew the whole time**: private 700 → 2,240 MB, GPU dedicated 290 → 838 MB in 52 MB steps. Two runs gave almost the same curve, so it is deterministic.
  - New diagnostic `AURORA_LOG_TEXTURE_STATS=1` (live GPU textures plus the size of every texture cache tier, every 2 s) pointed at one tier: the static source cache, 819,000 entries after 5 minutes. Its insert breakdown showed the same few addresses inserted every frame. Root cause and fix in `docs/issues.md` ("Texture source cache grew without bound"). After the fix, memory stays flat at 560 MB private / 218 MB GPU for the whole 6 minutes.
- Checked audio as the other runaway candidate, with a new diagnostic `NSMBW_LOG_AUDIO_BACKLOG=1`. The AI accumulator (`audio.cpp`) has no ceiling, so a host too slow to mix in real time would build an endless backlog. On this machine the backlog stayed at about 0.002 s and the block loop cost 30-37 ms per second. Limiting the game to 2 logical cores didn't make it fall behind, so whether audio contributes on a weak CPU is untested.

What broke / what I didn't expect:
- The first long run was contaminated: the developer switched that window to 8x/180 FPS mid-run. That run is why the leak looked like it started there; the clean runs show it from the start.
- `burst.ps1` failed with a GDI+ error when saving into the scratchpad path; `portable_shot.ps1` into `build_nsmbw/shots` worked.

What I learned:
- A cache whose key includes a "this may have changed" counter has to retire the old key when the counter moves. Otherwise every bump is a new entry, and the cache becomes a leak that only hurts machines with little memory.
- On an integrated GPU, "GPU memory" is system RAM, so a GPU-side leak competes with everything else and ends in paging. The same leak was invisible on an 8 GB discrete card.

What's next:
- Developer: test the fixed build on the Iris Xe laptop, ideally with `NSMBW_LOG_INTERP=1` and `AURORA_LOG_TEXTURE_STATS=1`. If it still starts at 30 fps, profile there (`NSMBW_PROFILE_SAMPLER=1`); this machine can't reproduce a slow baseline.
- Cache plan items 2-4 from the entry above are unchanged.


## 2026-10-16 (night) — Laptop confirmed; seed pipeline cache; crash marker narrowed
What I did:
- **Laptop result** (developer's Iris Xe / i7-1355U log, build with the texture fix): a steady 59-60 fps at 1x for the whole session, with no decline. Texture counters stayed bounded (live ~400, static source cache ~230). 180 FPS interpolation held 165-180 presented fps, with occasional "Presenter fell behind" drops.
- What was still slow there, read from the log:
  - First launch: 17-26 fps for ~30 s and a 3.1 s freeze ("fifo drain wait ... longest 3108 ms") on the first world-map visit. That is first-use pipeline compiles with an empty cache.
  - About 10 s at 10 fps after the texture area jumped from 60 to 182 Mtexel. That looks like a render-scale change in F10, which was GPU-bound on the Iris Xe; it is not confirmed which setting was used.
- **Seed pipeline cache** (cache plan item 3): `projects/nsmbw/tools/merge_pipeline_cache.py` merged every local `pipeline_cache.db` into `projects/nsmbw/assets/pipeline/initial_pipeline_cache.db` (398 recipes, 1.6 MB). The build copies it next to the exe and the package script ships it.
- **Crash marker narrowed** (cache plan item 2): it is now also cleared once the boot prewarm queue drains, so only a crash during that window wipes the cache.
- Desktop measurements (new switches, both off by default):
  - The game thread's spare time is now printed in `NSMBW_LOG_INTERP` ("game thread idle (spare time)"). It was 74-86% at 1x on this desktop, i.e. about 4 ms of work per 16.7 ms frame.
  - `NSMBW_LOG_AUDIO_BACKLOG` now times every scheduler poll: ~900 polls/s and ~31 ms/s in total, about 3% of a core. The sampling profiler had attributed 5-7x more than that to `Audio_HLE_Poll` and the audio lock, so the sampler's numbers for small, frequently called functions are not reliable.
  - 3D utilisation at 1x on the RTX 4060 was 6-23%.

What broke / what I didn't expect:
- The game thread was never the laptop's bottleneck: the CPU side has 3x headroom even on a slower core. The remaining laptop limits are GPU-side, and only show above 1x.

What I learned:
- A pipeline recipe cache is portable between machines because it stores state, not compiled code. Only the compile has to happen on each machine, and a background prewarm at boot hides it: 398 pipelines took 2.1 s here, against 150-590 ms freezes spread through the first minute without it.
- Measure a function's cost directly (a timer around the call) before optimising what a sampling profiler blames. Here the two disagreed by 5-7x.

What's next:
- Grow the seed: merge caches from play sessions through later worlds (W2-W9, towers, castles, airships).
- GPU cost on integrated GPUs above 1x: per-pass GPU timing (Dawn timestamp queries) to find which pass dominates. Candidates are EFB copies, the scaled tile cache and the presenter.
- Texture plan item 4 (HD-pack prefetch, texture pooling) is low priority now: neither showed up as a hitch on the laptop.


## 2026-10-17 — Optimisation follow-ups (copy-target churn, palette cache, HD prefetch, idle loop, audio)
What I did:
- **EFB copy-target churn fixed** (`docs/issues.md`). In levels, ~6 GPU textures per frame were created and thrown away for the animated-tile copies, because evicting a copy also emptied its reuse pool. Creations fell from ~725 to 1-6 per 2 s, and memory stayed flat.
- **Palette cache**: applied the same retire-old-versions fix as the 2026-10-16 leak, preventively. NSMBW barely uses palette textures.
- **HD-pack prefetch**: a background-priority thread reads every pack file once at boot ("Prefetched 306 texture pack files (171.0 MB) into the OS file cache in 2.3 s"), so on-demand loads hit the Windows file cache instead of the disk. It holds no memory of its own. First run of it: NSMBW sets the pack on before aurora builds the index, so the prefetch never started until it was also triggered after index build. Not measured: the benefit with a cold file cache, which only exists after a reboot. With a warm cache, on-demand pack loads cost 0.4-37 ms per 2 s, only during scene loads (`AURORA_LOG_TEXTURE_STATS` now prints this).
- **Idle-loop power: tried and dropped.** Sleeping until the next timer/alarm/audio deadline instead of polling every 1 ms changed nothing: process CPU on the world map was 34.1% vs 36.4%/34.1% of a core, wakeups ~500/s vs ~520/s. The wakeups are real work (an audio block every 3 ms wakes the sound thread), not idle polling. Only the wakeup counter was kept, in the `NSMBW_LOG_INTERP` spare-time line.
- **Audio: measured, not changed.** The block loop splits into mix-worker join 0.4 ms, SDL push 1.5 ms and the guest callback 62 ms per 2 s. All the cost is the game's AX library running as translated code; parked in the to-do list.

What broke / what I didn't expect:
- My premise for the idle-loop change ("1000 wakeups/s for nothing") was wrong: they were ~500/s and almost all real.
- Enlarging the copy pool did nothing. The `sameKey=0` debug print showed the pool was being emptied, not exhausted.

What I learned:
- Measure the premise before building the fix: the wakeup counter would have saved writing the deadline code.
- "Content is stale" and "storage is reusable" are different invalidations. Tying the second to the first turned every cache flush into a GPU allocation.

What's next:
- The to-do list: confirm the seed on the laptop, GPU per-pass timing, grow the seed list.


## 2026-10-21 — Select World on the laptop, colored locked worlds (not a bug), map FPS at 4x/180
What I did:
- **Select World slow on the Iris Xe** (developer report: models take long to appear, FPS halves; not visible on the desktop). On the desktop, opening the menu compiled no pipelines (its recipes are already in the seed) and created 130 GPU textures in one 2 s window (the world models). Not yet confirmed on the laptop. Two suspects: the texture burst, and the HD pack, where 277 of 312 textures are 256 px or larger with no mipmaps. A *mipmap* is a chain of pre-shrunk copies the GPU samples when a texture is drawn small; without one, small-on-screen models read scattered texels from the full-size image, which is expensive on an integrated GPU.
- **"All worlds colored on a new save" was my test artifact.** Locked worlds get their dark look from fog. Three runs ran back to back in one PowerShell process, and the `NSMBW_DEBUG_NO_FOG=1` from the second run leaked into the "baseline" third run. Bisecting the copy-target fix (7c39bcf) showed dark silhouettes both with and without it. Test scripts now clear the variables they set.
- **World map ~55 fps vs 180 in levels at 4x/180** (developer, desktop). With the game window in front, my runs gave 173-180 on the map and in levels at 640x480, and 180 in a level at the developer's settings (borderless 2560x1417). With the window not in front, the map dropped to 110-140 fps and the game's GPU load rose from ~53-60% to 75-86%. That fits Windows compositing a window that cannot present directly. Not reproduced with the window in front; waiting for the developer's `NSMBW_LOG_INTERP` log.
- New diagnostics (all off by default):
  - `AURORA_GPU_TIMING=1`: GPU time per render pass from timestamp queries, summed every 2 s by pass size, native frame vs interpolated slot, and render-to-texture or not. It does not yet cover resolve/copy passes or the presenter blit.
  - `NSMBW_LOG_INTERP` now also prints pipelines compiled and queued, paced presents, anchor bumps and the presentation anchor's lead.
  - `NSMBW_AUTO_PRESS_MAP_MINUS_TICK=<n>`: the self-test presses - on the map, which opens Select World without keyboard focus.
  - `NSMBW_KEEP_WINDOW=1`: keeps the configured display mode in a self-test run.

What broke / what I didn't expect:
- Several measurements were wrong before they were right: Windows "GPU utilisation" at low load swung 11-46% between identical runs; keyboard input from a script reaches the game only if its window is in front (an Alt tap to force focus opened the map's free-look); and a covered game window cut the map from 180 to 40-140 fps.
- The GPU timer showed the map re-runs about 2.5 full-screen render-to-texture passes per interpolated slot (195 ms/s at 4x/180). Levels do similar work (130-156 ms/s), so it does not explain the map/level difference.

What I learned:
- Whether the game window is in front changes GPU cost and presentation substantially. Check focus before trusting any FPS measurement.
- Environment variables set with `[Environment]::SetEnvironmentVariable(..., 'Process')` persist for the rest of that PowerShell process, so back-to-back test runs inherit each other's switches.

What's next:
- The developer's map log at their settings; laptop Select World with and without the HD pack (a mipmap fix if the pack is the cause).


## 2026-10-25 — Select World at 4x/180: 55 -> 180 fps
What I did:
- The developer's log of "the map at 55 fps" was really the **Select World menu**: they had been pressing - in my test windows. With their settings (borderless, 2560x1440, 4x, 180) I reproduced it: 180 on the map, 53-58 in Select World, GPU ~100%, the game thread waiting ~1,500 ms per 2 s for the render worker.
- The per-pass GPU timer only found ~280 ms/s, so I extended it to the resolve, palette-conversion, presentation-snapshot and ImGui passes and counted the copies it cannot timestamp. That pointed at the **resolve-source snapshot**: 3,950 full-frame copies/s on the map (21 Gtexel/s) and 9,500/s in the menu (52 Gtexel/s), more memory bandwidth than the card has. Cause and fix are in `docs/issues.md`: sampled copies snapshot only their source rectangle plus a 2-texel border instead of the whole 2560x2112 frame. Select World now holds 180 fps; snapshot traffic fell 50x; the screenshot A/B shows no difference.
- Fixed a deadlock I had introduced in the GPU timer (issues.md). It made several test runs freeze, which first looked like the scripted - press failing.

What broke / what I didn't expect:
- Three false leads before the real one: a scheduling theory (the anchors were fine), "window focus" (real, but not the developer's problem), and GPU power states. The developer's correction that they were pressing - is what made the measurements line up.
- PowerShell 5.1's `2>` writes UTF-16, so grep found nothing in the developer's first log until it was converted.

What I learned:
- A *memory-bandwidth* bottleneck looks like "GPU 100% busy" while every timed shader pass is cheap: the work is plain copying. Counting bytes moved is the way to find it.
- Lock-order rule for callbacks: never call into a library while holding a lock that the library's callbacks also take.

What's next:
- Confirm on the Iris Xe laptop that Select World no longer halves the frame rate (its memory bandwidth is far lower, so the old copies would have hit it harder).
- The map still makes ~66 full-frame snapshots per submission for copies that are not shader-sampled (exact copies are already cropped, so these are likely large copies); worth a look if the map ever limits a slower GPU.


## 2026-10-26 — Stability audit: lock order around Dawn callbacks
What I did:
- After the GPU-timer deadlock (2026-10-25) I checked every mutex that a Dawn map callback also takes. Two more modules, EFB RAM readback and depth peek, called Dawn while holding such a mutex. Both now claim a slot under the lock and do the Dawn work outside it (details in `docs/issues.md`). The EFB readback one is on the normal play path, not just a diagnostic.

What broke / what I didn't expect:
- My first A/B loop silently ran the same exe four times: `Copy-Item` failed because the just-killed process still held the file. The rerun retried the copy until it succeeded and printed each exe's hash to prove the swap.
- The same binary measured 130-145 fps in some runs and 180 in others, with GPU time per second doubling for identical work. Single runs on this desktop are not enough to call a few-percent regression either way.

What I learned:
- The lock-order rule from the timer fix generalises into a checklist: for any lock a library callback takes, nothing that calls into the library may run while holding it. Claim under the lock, work outside, publish under the lock.

What's next:
- Remaining audit candidates are listed in chat (WebGPU validation errors are fatal; re-key hashing cost; HD-pack textures without mipmaps on the laptop).


## 2026-10-26 (later) — Audit follow-ups: one kept, one fixed, one rejected, one deferred
What I did:
- **Re-key hashing:** texture re-keys no longer hash the same bytes twice; ~42% less hashing on the map and in Select World (issues.md). A small CPU saving, kept because it was finished and measured.
- **GPU timer:** fixed resolves at offsets that are not multiples of 256 bytes (issues.md).
- **"Keep running after a GPU error" (tried and reverted):** the idea was to log WebGPU errors in release builds instead of exiting. Two findings ended it. (1) Release-mode builds (`NDEBUG`) run Dawn with `skip_validation`, so invalid commands are never reported there anyway; only out-of-memory and internal errors would reach the handler, and neither has appeared in any log. (2) A test that injected errors (`InjectError`) showed what continuing looks like when an error repeats: every frame's encoder was invalid and the screen flashed rapidly between two images, which the developer saw. That is worse than an exit, and a risk for photosensitive players. Errors stay fatal; nothing from this attempt was committed.
- **HD-pack mipmaps (deferred):** 277 of 312 pack textures have no mipmaps (smaller pre-shrunk copies used for distant or scaled-down textures). This was a suspect for the laptop's slowdown, which the texture-leak fix has since solved, so it waits until a laptop run shows a reason.

What broke / what I didn't expect:
- The error-injection test flashed on the developer's screen without warning. Rule from now on: no test that discards or corrupts frames runs in the foreground without asking first.
- A deliberately invalid command (a 3-byte buffer copy) produced no error at all, which is how the `skip_validation` toggle was found (`aurora-main/lib/webgpu/gpu.cpp`).

What I learned:
- `skip_validation` means release-mode builds rely on the driver for anything WebGPU would normally reject; a debug-mode build is the place to look for validation errors.
- After the big fixes, the remaining audit items were worth a percent of a core or less. Measure the payoff before starting the next "oversight".

What's next:
- Nothing pending from the audit. HD-pack mipmaps only if the laptop shows frame drops in levels or shimmering distant textures with the pack on.


## 2026-10-29 — Options menu in the game's own style; Options buttons in the pause and map menus; category volumes
What I did:
- **F10 opens an options menu drawn with the game's own art** (`runtime/src/product/nsmbw_options_menu.cpp`, `nsmbw_menu_draw.cpp`, `nsmbw_menu_art.cpp`). The pause window frame, the button frames, the yellow corner cursor and the fonts are read from the player's extracted disc (`Layout/pauseMenu/pauseMenu.arc`, `Layout/select_cursor`, `EU/<lang>/Font`). The colours, sizes and animation curves come from the same files' `.brlyt` / `.brlan`. A *Hermite key* is a (frame, value, slope) point; the curve between two keys is a cubic that passes through both with those slopes, which is how nw4r layouts animate. So the window scales in and out over 8 frames like the pause window, buttons grow on focus and squash on a press, and the cursor pulses on the game's 65-frame loop. Shift+F10 still opens the old ImGui bar.
  - Tabs: Graphics (display mode, resolution, frame interpolation, HD pack, bloom), Audio (Master, Music, Sound effects, Menu sounds), Controls (per-player controller picker, then rebinding), Advanced (show FPS, skip draws while compiling, copy filter, audio mixing thread).
  - The menu plays the game's own sounds (SE_SYS_CURSOR / DECIDE / BACK / INVALID) by calling `SndAudioMgr::startSystemSe` (0x801954C0) from the input poll on channel 0 (`nsmbw_kpad_overrides.cpp`).
  - Select / Back prompts use the menu bindings' glyphs. The yellow note line only appears when something matters, such as a restart being needed or no controller. The two-line descriptions were removed at the developer's request.
- **A real third button, "Options", in the in-course pause menu and the world-map menu.**
  - Layout side (`runtime/src/product/nsmbw_layout_patch.cpp`): at startup the pause and map archives are read from the disc, the Exit (or Save) button's pane subtree is cloned under new names, a group and renamed animation tracks are added, the window is grown, and the patched archive is written to `<AppData>/generated/`. A new DVD hook (`runtime/include/dvd_generated_files.h`) serves it in place of the disc file.
  - Game side (`projects/nsmbw/native/nsmbw_pause_options.cpp`, `nsmbw_map_options.cpp`): the functions that pick a button's animation or cursor pane by arithmetic on a two- or four-button layout are replaced, so they know the extra button. Most are structural copies with `EDIT` lines. The cursor steps in screen order.
  - Pressing Options plays the button's hit animation, then the menu's out animation (so it can't be seen behind the options menu), then the options menu's in animation. Closing reverses it through the game's own open state.
  - Pause: Continue / Options / Exit; the window grows 70 units and is recentred. Map: Star Coins / Add/Drop / Save / Options / Title Screen; the window sits between the screen top and the game's Back hint.
- **Music / Sound effects / Menu sounds sliders now work** (`projects/nsmbw/native/nsmbw_sound_volumes.cpp`; issues.md). There is no Voices slider: NSMBW plays voices on the effect players, so they can't be separated.
- **First launch opens the options menu before the title screen** (developer request). It opens half a second after the window appears. A marker file, `options_menu_shown`, next to `nsmbw_controls.ini` makes it happen once per install. Verified in three portable runs: the menu opened while the boot scene was still on its first state; the boot states (`dScBoot_c` #1-#11) only ran after the developer closed it with X, and the title followed. The game is held by the menu's normal stop, and nothing extra was needed to hold the scene change. Self-test runs never get it; `NSMBW_FIRST_LAUNCH_OPTIONS=1` forces it.
- **Controller picker per player** (`nsmbw_controls.cpp`): "Auto" or a specific pad, saved as `controller =` / `p2.controller =` in `nsmbw_controls.ini`.
- **Menu keys made consistent:** the menu context's keyboard defaults are now Z / Enter (confirm) and X / Backspace (back), so the first key, the one the prompts show, matches the X / Z the game's own screens show. Saved lists still at the old default order are migrated once.
- **6x / 8x with frame interpolation:** the inherited WiiCompiled rule that blocks them was removed, then restored the same day after the developer measured 8x at 180 fps running badly. It now carries that evidence in a comment.

What broke / what I didn't expect:
- The layout patch never applied on its first run. It was registered after `DVDInit_8015EA1C()`, which publishes the file table, so the hook was called too late.
- A patched archive larger than the disc file kept the disc file's offset, so absolute reads past its old end would land in the next file (issues.md, general).
- The first sound-volume attempt assumed the decomp headers' SoundPlayer size and found nothing. NSMBW's nw4r version uses 0x64-byte players, which a search validated against the brsar's playable-sound counts found it.
- Positioning the taller map window took four rounds of screenshots. Moving the Back hint put it against the screen bottom, scaling the window to 94% was rejected, and moving the window up by the whole extra height touched the top. The final split is the window 22 units below the top and 5 units above the hint.

What I learned:
- A layout file can be extended without touching the game's loader: the loader reads whatever panes, groups and animation tracks are in the archive, so cloning and renaming is enough on the data side. The code side only has to stop assuming the button count.
- When the guest picks an animation by `base + index`, adding a button means registering its animations *after* all the originals and redirecting only the functions that do the arithmetic.

What's next:
- Developer check on screen: the map window's final position, the lighter outlines, the prompts inside the window, and the migrated X / Z keys (all built, not yet seen).
- Iris Xe laptop on `fde1606` (developer report, 2026-10-31), steady frame rates by render scale: 4x 60 fps, 2x 120 fps, 1.5x and 1x 180 fps. The interpolation target used at each scale wasn't stated. For comparison, 2026-10-16: about 30 fps at 1x with interpolation off, falling over time, before the texture-leak fix. The first-launch options menu was not reported on.
- File-select gear button: investigated only. The layout has free space top right, but no gear art exists on the disc, and the file-select input would need its own button or cursor changes.

## 2026-10-31 — Release v0.2.0
- Version 0.2.0 in the exe's version resource (`runtime/cmake/NsmbwProduct.cmake`) and the package name (`package_nsmbw.ps1`). Contents since v0.1.0 include the options menu, the Options buttons, category volumes, the first-launch menu and the performance work from 2026-10-16 to 10-26. `PLAYING.txt` now describes the options menu and the new menu keys.
- Two-controller play has been tested by the developer (reported 2026-10-31), closing the open item from 2026-10-11.

## 2026-10-31 — Release v0.2.1
What I did:
- Fixed the options menu's Select / Back ignoring the menu bindings. Its handlers had a fixed layout while its prompts showed the bindings, so swapping confirm and back made them disagree (issues.md). Bound controls now win, unbound ones keep the fixed layout, and Esc always goes back.
- Version 0.2.1 in the exe's version resource and the package name.

What's next:
- The README rewrite (player-focused, with technical content moved to `docs/BUILDING.md`) is written but uncommitted, waiting for the developer's screenshots in `docs/images/`.
- A controller shortcut for the options menu (Back + Start was proposed) is not started.

## 2026-10-31 (later) — Combination bindings, rebindable options keys, shared keyboard
What I did:
- **Combination bindings** (`runtime/src/product/nsmbw_controls.cpp`). Any binding slot can hold up to three controls joined with `+`, for example `left_shoulder+right_shoulder` or `back+start`, and is down while all of them are. In the options menu's rebind screen you hold the controls together and the binding is stored when they are all released, in one fixed order so `start+back` and `back+start` are the same. Combinations show as their glyphs side by side.
  - A control that is part of any combination waits 3 frames (50 ms) before it counts on its own. Without this, pressing - a frame before + sends - alone to the game, which opens Select World on the map. A *grace period* like this is the usual way games stop a chord's first button from firing by itself.
  - After a combination, its controls stay silent until released, so letting go of one button first doesn't fire the other's own action.
  - Combinations of the options menu's own actions also count, so Back + Start never reaches the game as - and +.
- **Rebindable options keys.** A fourth bindings context, Options, holds "Open / close options" (F10; Back + Start on a gamepad), "Previous tab" (Q; LB) and "Next tab" (E; RB). Plain F10 is no longer handled by `settings_overlay.cpp`; it is only the default of that binding. Shift+F10 still opens the old bar. Page Up / Page Down / Tab remain fixed extras for the tabs.
- **Players 2-4 can use the keyboard.** Every player's rebind screen has keyboard slots. Players 2-4 have no default keys, and player 1 on Automatic keeps the keyboard when another player picks it, so players share it on keys of their own. The copies of player 1's keys that players 2-4 carried (never read before) are cleared on load.

What broke / what I didn't expect:
- Back + Start sometimes opened and closed the menu at once (issues.md): two press events in one batch both saw both buttons held.
- Players 2-4's rebind screen looked empty on the right because it hid the keyboard column; giving them the keyboard removed the reason for hiding it.

What I learned:
- To decide which event completed a chord, track held controls through the events themselves. The live state answers "is it held now", not "was it held before this event".

What's next:
- Developer confirmed: combinations, the options keys, the + / - fix and two players sharing the keyboard.

## 2026-11-02 — Seed shader list grown from a play session (for v0.2.2)
What I did:
- The developer reported no stutter while playing, so their cache (`build_nsmbw/nsmbw_data/Cache/pipeline_cache.db`) had recipes for every scene they visited. It held 1,529 GX recipes against the seed's 395, with the seed a subset of it and every row at the current `GXPipelineConfigVersion` 19. `merge_pipeline_cache.py` merged it into `projects/nsmbw/assets/pipeline/initial_pipeline_cache.db`: 398 -> 1,532 rows, 1.6 MB -> 6.3 MB. A *recipe* is the GX state a shader is built from, not compiled GPU code, so it works on any GPU; the compiled shaders (`dawn_cache.db`) are per-machine and can't be shipped.

What's next:
- Measure the first-launch prewarm time with the bigger seed (a portable copy with an empty `nsmbw_data/Cache`), on this PC and ideally the laptop, before releasing v0.2.2. The version number itself is not bumped yet.

## 2026-11-05 — 8-1 smoke visible: translated code older than the GXSetDither binding
What I did:
- Identified the smoke by parsing `Stage/08-01.arc`'s sprite list and mapping sprite IDs through the table at 0x8030A340: one `EN_CLOUD` (sprite 234) at x=336, settings `0x52`. Its constructor registers an `m3d::proc_c` (a draw callback object) whose draw slots call raw GX in `func_80008C50`.
- Logged its draws with `NSMBW_ARM_ON_TEX=64x64:3`. The quads were in the right place but had `blend type=0 colorUpdate=0 alphaUpdate=0`, so nothing was written to the screen.
- Replaced 11 stale translated functions (list in `docs/issues.md`), regenerated the shards and rebuilt. Same log line now reads `blend type=1 src=4 dst=5 colorUpdate=1`.
- Developer confirmed the smoke on screen in 8-1. A regression run (title, file select, a level, map, a bonus room) looks normal in stills.

What broke:
- Yesterday's theory was wrong: I took 12 other 64x64 IA8 textures, drawn along the whole level, for the smoke and suspected its position maths. Those draws belong to something else. What exposed it: `func_80008C50` binds three textures to maps 0-2, and only one set in the log did that, with `.9` 0x10200 past `.11` as in the file.
- During reproduction one run was started with `run_nsmbw.ps1`, which uses the real save. It could not be stopped early and ran its 75 s; the save's timestamp did not change. Test runs now use a portable copy.

What I learned:
- "Inlining" means the translator pastes a small function's body into its caller. The inliner does skip overridden functions, but only when a function is translated. An override added later does not reach callers that were translated earlier, and regenerating the shard manifest does not change them.
- Comparing `inline leaf 0x<addr>` in the generated shards against the override list finds these directly. After this fix three remain (0x8016EAB0, 0x80173DE0, 0x801A0870), in overrides from shared runtime files. Whether those three matter for NSMBW was not checked.
- A full re-translation is not automatically safe: it would drop 359 non-overridden functions from the output, 25 of them in the current build.

What's next:
- Re-check the darker-sky item: two of its suspects no longer inline the guest `GXSetDither`.
- Decide on a full re-translation. `build_release` needs a rebuild before v0.2.2 carries this fix.

## 2026-11-06 — Full re-translation of `build/`, after seeding what it would have dropped

What I did:
- Re-translated all five modules into a scratch folder and compared them with `build/`. This reproduced the earlier numbers: 412 function files lost, 53 of them overridden, 359 not, and 25 of those 359 in the current build (41,025 functions down to 41,000).
- Checked the 359 three ways: calls in the fresh output plus `function_map.txt` and `extract-data-function-pointers`; a separate scan of the original DOL and the REL relocation tables for any reference (a relocation table is the REL's list of addresses to fill in at load time, so it names every reference to another module); and a search of all hand-written source for each address.
- Added three seeds to `projects/nsmbw/function_map.txt` ("seeding" means listing an address so the translator translates it even though it found no caller), re-translated in place, regenerated the shard manifest and rebuilt `build_nsmbw`.

What broke:
- Nothing in the game yet: this was caught before any run. A plain re-translation would have dropped `0x800D0F80`, which the pause-menu override calls at `nsmbw_pause_options.cpp:1216` and `:1315`. The result would compile and link, then crash with `missing_target` on that path.
- The translator rewrites `<output.root>/RuntimeConfig.h` whenever it loads the image, even with `--outdir` elsewhere, so scratch runs need yml copies with `output.root` changed.

What I learned:
- A structural-copy override hides its callees. The translator cannot read native C++, so a function called only from such a copy looks dead. The other 24 lost functions in the build are different: only hand-written overrides that do not call them (GX display list, `GXSetTexCopyDst`, KPAD) or other lost functions refer to them.
- Of the other 334: 309 have no reference anywhere in the binaries, 17 are branch labels inside surviving functions, 3 are labels inside lost functions and 5 are called only from overrides. None were in the old build, because the shard step reads the metadata, not the folder; the leftover files were never compiled.
- The same search found two older gaps of the same kind: the EXI overrides call `0x801B93A0` and `0x801BA5F0`, which were never in the build. No log shows them being reached.
- Of the 41,000 functions in both builds, 153 changed, and nearly all of that is callers saving more registers (2,454 lines added, 2 removed; ABI masks were never narrower). The 3 `inline leaf` addresses from the last entry are fine: those overrides are Mario Kart only and are compiled out for NSMBW.

Result: 41,006 functions, the same set as the seeded scratch run. 0 compile errors. A portable smoke run on 2026-11-07 reached the map and 1-1 and went through pause -> Exit -> yes/no -> map with no `missing_target` or crash. It is weak evidence:
- A second game instance was running at the same time, and the Exit and OK presses did not come from the test script.
- The Enter-on-Continue press the test was meant to send never reached the pause menu, because the first Escape opened the Options overlay instead.
- A retry stopped at boot with "No DVD root is configured". The test's own `Set-Content -Encoding utf8` had written the portable `Config.toml` with a byte-order mark (BOM: three invisible bytes some editors put at the start of a UTF-8 file), and after that run the file held a second `[video]` table. That duplicate makes the TOML invalid, so the runtime fell back to defaults. Writing test configs without a BOM avoids it; whether the runtime should cope with a BOM is not investigated.

What's next:
- (Done 2026-11-07) The developer played the new build, including pause -> Continue: fine.
- Rebuild `build_release`. Add a check that fails the shard step when native code calls an address that is neither in the build nor overridden.

## 2026-11-06 — Animated tiles no longer freeze when the resolution changes

What I did:
- Traced why coins and item blocks freeze after a resolution change, fixed it in `aurora-main/lib/gx/scaled_tile_cache.cpp`, and added `NSMBW_RES_SCALE_SWITCH=<scale>@<seconds>[,...]` (`nsmbw_product.cpp`). The switch changes the render scale live, timed from the first level entered after the world map. It saves nothing and needs no keyboard focus.
- Tested the same source with the fix stubbed out and with it on, from portable copies, so the real save and Config.toml were not touched.

What broke:
- The animated tiles. NSMBW draws each tile frame and copies it into its slot in the tileset atlas (explained in the "Placed coins" entry of `docs/issues.md`). The scaled tile cache keeps that atlas as a GPU texture at one scale, and each new tile frame is pasted onto it.
- After a scale change, a tile copy at the new scale is refused by `slot_belongs`, because the scales differ. Only `lookup()` can resize an atlas, and `gx.cpp` calls it only if `lookup_unchanged` fails. That fast path never checked scale, and its hash skips the tile slots, so it kept succeeding and returned the old texture. The tiles stayed on their last pasted frame.
- The first test run was invalid. With no input, Mario was dead by about 14 s into 1-1 (lives ×05 -> ×04, an enemy most likely, not observed), so switches at 25 s and later landed on the map. The second run fit the switches into the first 13 s, but its burst after the return to 4x read 0 with the fix on too, because he was already dying, so a third run covered that return. The third run's self-test also stopped pressing before it re-entered a level (`NSMBW_AUTO_PRESS_TICKS`, default 4000), so a fourth pair of runs raised that limit for the re-entry case.

What I learned:
- The earlier guess in the open items (stale copy targets) was wrong: the log shows the copies resized correctly (`gpu=128x128` -> `64x64`). The atlas was the stale part.
- There were two more cases than the report. Non-whole scales (1.5x, possibly Auto): `note_tile_copy` returned before storing the slot, so the old atlas stayed in use. Changing scale on the world map and then entering a level also froze tiles, because the atlas outlives the level when its address and contents are unchanged.
- Without the fix, going back to the original scale does appear to resume pastes: the `?` block jumped to a different frame in that run. That fits the cause, though Mario's death freeze hid any further movement.

Result (changed pixels inside two `?` blocks across a 5-frame burst, fix off vs. fix on):

| Case | Fix off | Fix on |
|---|---|---|
| 4x, before any change | 101-161 | 92-192 |
| 4x -> 2x in the level | 0 | 162-204 |
| 2x -> 1.5x in the level | 0 | 128-213 |
| 4x -> 1.5x in the level | not run | 131-250 |
| 1.5x -> 4x in the level | not run | 130-209 |
| Scale changed on the map, level re-entered | 0 | 89-178 |

With the fix, the log shows `drop atlas ... x4: tile copies are now x2`, then `build atlas ... x2 -> 2048x2048, 6 tiles pasted`. Without it, no `build atlas` line follows the change. No `missing_target` in any of these runs.

Not tested: Auto (window size), coins by eye (only `?` blocks were measured; all six tile copies log the same way), frame interpolation on, or a developer playing it.

What's next:
- Developer confirms on screen with a normal play session, including coins.
- Remove the line from the README's Known issues in the release that ships this; the current release still has the bug.

## 2026-11-07 — Title screen stutter: HD textures preloaded while the screen is black
What I did:
- Measured the stutter with a new switch, `NSMBW_LOG_LONG_FRAMES=<ms>` (`runtime/src/hle/vi.cpp`): one line per frame whose production took at least that long, timestamped, so a single hitch can be lined up with the log lines around it. With the HD pack, the frame just after the title's logo and text appeared took 64-86 ms in every run. The lines right before it were 33 `texture_replacement: loaded ...` and one `patched tex1_256x256_7b53229a3b86fede_5.dds`.
- Broke that frame down with temporary timers: patching the button-icon font 24-31 ms (the HD base is 2048x2048), reading 33 pack files about 40 ms, uploading them about 20 ms (44 MB in total, because every pack file is uncompressed BGRA). With the pack off, the frame was 25 ms, mostly the font patch on a 1024x1024 upscaled base.
- A screenshot burst showed what is on screen: the title opens with an iris wipe on the level background, and the logo and prompt appear after it. So the loads happened in a visible scene; a hitch while the screen is black would not show, because the game's fades count frames, not time.
- Fix 1, per-scene preload (your suggestion of a longer black screen): NSMBW names each scene in `createNextScene`, which runs after the previous scene has faded out. aurora records every pack file that scene then loads on demand, and the next time the scene starts it loads those files first: reads on 8 threads, uploads on the game thread, about 25-30 ms for the title. A seed list ships with the exe, so a first launch on another PC already has the title, file select, 1-1, the W1 map and the course-in screen.
- Fix 2, the icon font is built on a worker thread when its patch list is set, so the title's first draw only uploads it (3-4 ms). This first failed to match: the patch lists are set one texture at a time and each call bumped one shared counter, so the font's prebuilt copy was always one or two generations old. Each texture now has its own generation.
- Details and evidence in `docs/issues.md` ("The title stuttered as its logo and text appeared").

What broke / what I didn't expect:
- The worst frames were not where I first looked. A 6-second watchdog dump lands in the same 2-second window, but `NSMBW_LOG_LONG_FRAMES` put the hitch before it.
- The context-dependent icons were costing ~25 ms on every map <-> level switch too, not only at the title; the prebuild fixed those as well.
- Taking screenshots during a run causes long frames of its own (PrintWindow), so the burst was only used for what is on screen, not for timing.

What I learned:
- *Preloading* (concept): doing the expensive part of a load before anything needs it, at a moment when a pause is invisible (here, the black between scenes). It needs to know in advance what will be needed; the recorded list per scene is that knowledge.
- A global "something changed" counter is fine for invalidating a cache but wrong for matching one result to one input: other inputs move it too.
- Reading pack files in parallel took the title's 40 ms of reads down to 11-14 ms; the GPU upload (13-17 ms) can't move off the game thread without making Dawn calls from other threads.

What's next:
- Developer: check the title (and file select, map entry) by eye, with your HD pack. Your own play will grow `nsmbw_data/Cache/texture_preload.txt`; merge it into the seed before a release with `python projects/nsmbw/tools/merge_texture_preload.py projects/nsmbw/assets/textures/initial_texture_preload.txt build_nsmbw/nsmbw_data/Cache/texture_preload.txt`.
- Not measured on the Iris Xe laptop or with a cold OS file cache (after a reboot), where the preload's black would be longer.
- The 36 ms frame on world-map entry is something else; not investigated.

## 2026-11-07 — F10 pauses everything; - skips the opening and hint movies
What I did:
- Found why F10 desynced hint movies. The game steps every player's recorded input in its system loop (`dScStage_c::play`, 0x80102250), which runs every frame outside the object updates F10 stops. That step (0x800DDD40) holds the replay only for the pause, Super Guide/hint-movie pause and warning bits of the game-stop word, not the HOME-menu bit F10 set. So Mario froze but his recorded input kept running. F10 now also sets the hint-movie pause bit (OTASUKE_PAUSE, 0x4).
- Found why sound kept playing under F10. The game's sound pause (0x8006A830) is only called from the code that recomputes the stop word each frame, inside an update F10 stops. The KPAD override now calls it on the game thread when the menu opens and closes. This reverses the 2026-10-28 choice to leave sound playing under the menu, at your request.
- Added a skip (`runtime/src/product/nsmbw_movie_skip.cpp`). The button is - rather than +: you chose to keep + for the game's own pause menu in a hint movie. The first press shows "Press (-) to skip" in the bottom-right corner, with the glyph of player 1's - binding (`nsmbw_button_glyphs`). A second press within 4 s skips. No game code changed. The host drives exits the game already has:
  - Opening: the movie scene's own code (0x80922910) already has a + skip for later movies but never for the opening. Its two writes (`mMovieEnded = 1`, `mState = 10`) send the opening into its normal end: it marks the opening seen, saves, and loads the world map.
  - Hint movie: the call the pause window's exit makes, `0x80102370(3, 0, 2, 5)`. In hint-movie mode it returns to the hint movie list.
- New test switches: `NSMBW_LOG_MOVIE_SKIP`, `NSMBW_AUTO_SKIP_TEST=<frames>` (scripted - presses), `NSMBW_LOG_REPLAY` (replay object words every 30 frames), `NSMBW_OPTIONS_MENU_TEST=<open>,<close>` (+ `_SCENE`; opens and closes F10 without keyboard focus), `NSMBW_F10_NO_REPLAY_HOLD=1` (old F10 behaviour, for A/B).

Evidence:
- Opening: a fresh save in the portable copy reached the movie scene (profile 8). The log shows `[skip] prompt`, then `[skip] skip`, then `createRoot(profile=0x3)`. Screenshots `build_nsmbw/shots/skipopen2_prompt_0.png` (prompt in the corner over the opening) and `skipopen1_end_0.png` (World 1 map).
- Replay: on the title screen's idle demo (same replay objects as hint movies), F10 opened for 300 frames. Old behaviour: the replay's frame index (+0x74) ran 0xDA → 0x224 while the menu was open. New: the replay entered its hold state and the index stayed at 0x111, continuing from there after closing (`nsmbw_f10b_old.err.log` / `nsmbw_f10b_new.err.log`).
- You reported "it works" from your own play. I couldn't test a real hint movie: no test save reaches one. So the hint-movie skip and the sound pause rest on your check.

What broke / what I didn't expect:
- The first prompt drew only the glyph: the menu font is loaded on the options menu's first open, so the prompt now loads it itself.
- The opening leaves its "playing" state between its parts. Resetting the prompt whenever the scene stopped being skippable hid it, so it is now reset only on a scene change.
- The plain title screen has no replay object; its idle demo (after about 40 s, via the attract-mode movie) does.

What I learned:
- *Game-stop word*: one 32-bit value the game ORs pause reasons into (pause menu, Super Guide pause, warning, HOME Menu). Each system checks the reasons it cares about, so setting one bit doesn't pause everything.
- Freezing a game by stopping its object updates misses whatever its system loop runs outside them: replay input, the fader, sound.

- Hint movie list (follow-up, at your request): it opens from the hint block in a small course at the far left of World 1, and it doesn't pause the game, so the course's Gameplay bindings applied. That's why B (bubble, Wii A) confirmed and Y (run, Wii 1) went back. Two wrong attempts first: I assumed the list was on the world map, then guessed its buttons from code. You then pointed me at the course, and I drove a fresh save there with scripted input (`NSMBW_TEST_INPUT`). A dump of the list's object (`NSMBW_DUMP_HINT_LIST`) showed its state field (+0x88) leaving the idle value 0x809930B8 exactly while the list was on screen. Now, only while the list is on screen, the controls use the Menu bindings with 2 and A swapped (confirm → Wii A, back stays Wii 1). The log of the final run shows the course using Gameplay (Mario jumped and hit the block), then Menu with confirm sent as Wii A, and back closed the list.
  - *Execute list* (concept): the framework keeps every live game object in a linked list that it walks each frame to update them. Reading it tells the host which objects exist, without calling game code. An object existing isn't the same as it being on screen, which is why the state field was needed.

What's next:
- You tested all of it in your own play (2026-11-07): F10 pause, both skips and the hint list.
- Check the hint-movie skip's fade and return to the list by eye.

## 2026-11-14 — A second exe for CPUs without AVX2
What I did:
- Traced the AVX2 requirement. It is one compiler flag, `-march=x86-64-v3`, inherited from upstream WiiCompiled's first commit and copied onto NSMBW's targets on 2026-08-31. Nothing in the game needs it. It lets the compiler use AVX2/FMA/BMI2 everywhere, and 7 FMA intrinsics in `ppc_isa_float.h` needed it to compile. aurora, SDL and Crypto++ were already built without it.
- The real constraint was accuracy, not instructions. Gekko's multiply-add instructions (`fmadd`, `ps_madd`, about 1,550 call sites in the translated code) are *fused*: they round once, at the end. The runtime got that from hardware FMA. The earlier futureplans idea ("becomes a multiply plus an add") would round twice and be off by one ULP on some inputs, enough to desync a recorded-input replay.
  - *ULP* (unit in the last place): the gap between a float and the next float. "One ULP off" = the smallest possible error, but not zero.
- Wrote an exact SSE2 replacement for the float lanes (`runtime/include/isa/ppc_isa_fma_compat.h`):
  1. widen to double, where a float times a float is exact (24+24 bits fit in 53);
  2. add in double (one rounding) and get that rounding's error exactly with *TwoSum* (six adds/subtracts that recover what the rounding threw away);
  3. *round to odd*: if the error isn't zero, nudge the result to the neighbouring double whose last bit is 1, on the side of the true value. A value rounded this way, in at least 2 more bits than the target, rounds to float exactly as the true value would;
  4. round once to float.
  Double-precision `fmadd` in that build calls the C library's exact software `fma`.
- Added `-DMKW_HOST_ISA=v2|v3` (default v3) in place of the three hard-coded flags. The CPU check (`host_cpu_baseline.cpp`) now takes its feature list from the same level. When the v3 exe finds the CPU lacking, it runs `NSMBWCompiled-compat.exe` from its own folder with the same arguments, so a player never picks an exe. `package_nsmbw.ps1` ships the compat exe when one is built; BUILDING.md has the commands.

What broke / what I didn't expect:
- My first `msub` helper flipped the sign of a NaN addend; the real instruction returns it as it was. The test caught it, and it's fixed.
- The perf script failed twice: the exe it copied over was still locked after the game had exited (antivirus scanning the new 223 MB file is my guess). Each build now runs from its own exe name. Runs 5-7 then exited before the 80 s were up, with no crash event in Windows' log. That looks like the windows being closed; the blocks before each exit are kept.

What I learned:
- Verified, not assumed:
  - `projects/nsmbw/tools/test_fma_compat.cpp` compares against the FMA instruction under all four FTZ/DAZ settings: 320M results, zero non-NaN differences.
  - The same test shows the wrong methods failing: multiply-then-add on 75% of near-tie inputs, double-without-round-to-odd on 47k of 20M. So the round-to-odd step is load-bearing.
  - One NaN case differs by design: when both multiplied inputs are NaN, which NaN comes out depends on operand order. The compiler picks that per call site in the v3 exe too.
- `llvm-objdump` scan: the compat exe has no AVX/FMA/BMI/MOVBE/LZCNT in our own code (the v3 exe has 2.1 million). The rest is in zstd and SDL paths that check the CPU first. About 700 instructions sit in stripped code in the Dawn and DirectX-compiler DLLs; they are probably CPU-checked too, but that is not proven.
  - *`tzcnt` is safe on old CPUs, `lzcnt` is not*: tzcnt is encoded as `rep bsf`, which an old CPU runs as `bsf` with the same answer for nonzero inputs; lzcnt runs as `bsr`, which answers differently.
- Speed, 7 alternating 80 s self-test runs from a portable copy: game-thread spare time on the map was v3 72.9% vs v2 73.3%, in the level 77.6% vs 78.7%. No measurable cost on this PC. But the game thread only works about a quarter of each frame, so this rules out a big slowdown, not a small one.

What's next:
- Ship it in the next release: build `build_release_compat\`, package, and only then change the CPU line in README and PLAYING.txt.
- Run it on a real pre-AVX2 CPU or under Intel SDE (`-snb`). That is the only way to prove the DLLs are safe and to see the speed there.

## 2026-11-14 — The game is a DLL; NSMBWCompiled.exe is a launcher

What I did:
- First step of multi-version support (docs/futureplans.md section 3, decided today: one launcher plus one game DLL per version and CPU level). PAL only for now; nothing about addresses changed.
  - *DLL* (dynamic-link library): a file of compiled code like an exe, but with no starting point of its own. Another program loads it with `LoadLibrary` and calls the functions it *exports*.
- `runtime/cmake/NsmbwProduct.cmake`: the game (translated code, overrides, runtime) is now the `NSMBWGame` target, built as `NSMBWCompiled-P1.dll` (`-compat` is added for an `MKW_HOST_ISA=v2` build). `NSMBWCompiled.exe` is the new `nsmbw_launcher.cpp`: it checks the CPU, picks the fast or compat DLL, loads it and calls its one export, `NsmbwGameMain()` (the old `main()` in `nsmbw_product.cpp`). The build command is unchanged; building the launcher builds the DLL first.
- What had to move or change, and why:
  - The 16 MB stack flag (`-Wl,--stack`) moved to the launcher. Windows reads a process's default thread stack size from the exe's header only; on a DLL the flag does nothing, and the old deep-call-chain crash would come back. Checked: `llvm-readobj` shows `SizeOfStackReserve: 16777216` on the exe.
  - The CPU check runs in the launcher (`MkwHostCpuMeetsLevel`, a non-exiting version of `host_cpu_baseline.cpp`'s check), because a v3 DLL runs AVX2 code in its own startup code during `LoadLibrary`. The DLL keeps its own check as a safety net. This replaces the old "start `NSMBWCompiled-compat.exe`" hand-off: the compat build is now `NSMBWCompiled-P1-compat.dll`, and `package_nsmbw.ps1` ships that.
  - The icon resource stays on the exe, where SDL looks for it. The 45 s screenshot shows it in the title bar.
  - Crash and stall logs printed offsets from `GetModuleHandleW(nullptr)`, which is now the launcher. They use `__ImageBase` (the linker's name for the base address of the module the code is in) instead: `memory.cpp`, `nsmbw_product.cpp` (2 places).
  - Window close (`ExitForAuroraWindowClose`, `aurora_events.h`) used `ExitProcess`. Inside a DLL, that sends the DLL `DLL_PROCESS_DETACH` (Windows' "you are being unloaded" call), which runs the DLL's `atexit` handlers and global destructors: exactly the C++ shutdown that function exists to skip, because it can fault while a guest fiber is active. It now flushes the logs, prints `[runtime] window closed - exiting` and calls `TerminateProcess`.
  - Only `NsmbwGameMain` is exported (`llvm-objdump -p`: 1 export). Marking one function `dllexport` also stops the linker from exporting every function, which with ~30,000 translated functions would come close to the 65,535 export limit.

What broke / what I didn't expect:
- `resolve_profile.py` named 58% of samples `?`: it subtracted the exe's default base address (0x140000000) from `llvm-nm`'s addresses, and a DLL's is 0x180000000. It now reads `ImageBase` from the file. Its default `--exe` is the DLL.
- The profile file is opened in append mode, so `NSMBWCompiled.exe+0x411342b` lines from older runs looked like a sampler bug at first. The last window (this run) names `NSMBWCompiled-P1.dll` 17,907 times and the exe never.

What I learned:
- Verified with self-test runs (`run_nsmbw.ps1`, the real save):
  - Run 1: boot, title, game setup, world map, a level, back to the map; then the developer closed the window at 40 s. No crash event in Windows' Application log.
  - Run 2 (`NSMBW_UNBUFFERED_LOG=1`): the same plus a second level entry, then `[runtime] window closed - exiting`, exit code 0 at 53 s. Screenshot at 45 s: 1-1, 179.9 FPS.
  - Profiler run: after the resolver fix, the busiest thread resolves to `func_801A39C0`, `Audio_HLE_Poll`, `MusicAttenuation::TickGuest`, etc.
- Not verified: the compat DLL (no compat build made), the "CPU too old" message boxes, a release (`-DNSMBW_RELEASE`) build of the launcher (GUI subsystem, log file) and the package script.

What's next:
- Move the first-launch setup out of the DLL into the launcher: game files (disc image or extracted folder; the disc ID will choose the DLL), HD texture packs, and a Riivolution mods slot to fill in later. The launcher must know the disc before it can choose a DLL, so `nsmbw_disc_setup.cpp` belongs there.
- Then the address layer and the USA (E1) DLL.

## 2026-11-14 — Setup screen in the launcher; tested with the USA and PAL discs

What I did:
- Second step of multi-version support. The launcher (`NSMBWCompiled.exe`) now shows a setup window before it loads any game DLL (`runtime/src/product/nsmbw_launcher_setup.cpp`). It has three parts:
  - *Game files*: "Disc image..." extracts an `.rvz`/`.iso`/`.wbfs` into `disc\` next to the exe with DolphinTool.exe; "Extracted folder..." takes a folder Dolphin already extracted.
  - *HD texture pack*: "Install pack..." copies the pack's `SMN` folder into `nsmbw_data\texture_replacements\` and turns the setting on, and a checkbox turns it on and off.
  - *Riivolution mods*: a greyed-out placeholder ("Add mod..." disabled). The shared runtime's loader (`hle/storage/riivolution.cpp`) is not wired into NSMBW yet.
- The disc ID in `sys\boot.bin` (bytes 0-5 game ID, byte 7 revision) chooses the DLL from a table: today only `SMNP01` rev 1 → `NSMBWCompiled-P1.dll`. Any other NSMBW disc is named (game ID, revision, region) and refused, and nothing is saved.
- When the window opens: the configured `dvd_root` is missing or not a supported disc, or Shift is held while the game starts (`NSMBW_SETUP_SHOW=1` does the same). Otherwise the game starts directly, as before. Self-test runs never open it.
- Settings are written to the same Config.toml through the same header the game uses (`runtime_config.h`), before the DLL loads. The game's own first-launch dialogs (`nsmbw_disc_setup.cpp`, release builds only) are deleted; the setup now runs in every build.
- Script hooks: `NSMBW_SETUP_IMAGE`, `NSMBW_SETUP_FOLDER`, `NSMBW_SETUP_TEXTURES`.
- The window is per-monitor DPI-aware (sharp text) and has a common-controls v6 manifest (themed buttons).
  - *Manifest*: an XML resource inside the exe that tells Windows which system library versions to use. Ours only asks for the newer button/control styles; it adds no DPI or OS-version entries that could change how Windows treats the game.

What broke / what I didn't expect:
- The first step's build had also compiled `nsmbw_launcher.cpp` into the DLL: the runtime's source list is a glob of `runtime/src/**/*.cpp`, and the launcher lives there. Harmless (an unused `main` in the DLL), but now excluded with the other product files.
- `LoadCursorW(nullptr, IDC_ARROW)` failed to compile: this project doesn't define `UNICODE`, so `IDC_ARROW` is the ANSI-string form. Used the numeric ID instead.
- The first screenshot showed the disc's long path cut off at the window edge; it is now its own label, shortened in the middle (`SS_PATHELLIPSIS`).

What I learned:
- Verified, all from a portable copy (its own empty Config.toml, never the real one):
  - Empty config: the window opens with "Not set yet" and Play disabled; Quit exits without loading the game (screenshot).
  - USA disc (the developer's dump in `C:\Emulation\roms\wii\`), extracted `DATA\` folder and the `.rvz`: both logged `This disc (SMNE01 revision 1, USA) is not supported yet`. No `dvd_root` written, no extracted files left behind.
  - PAL `.rvz`: extracted to `disc\`, `dvd_root` saved, `[launcher] disc: Europe (PAL), revision 1`, and the game ran boot → title → game setup.
  - Reopened with a disc set: Play enabled, PAL name and shortened path shown (screenshot).
  - HD pack install: 312 files / 174 MB copied, `texture_replacements = true` written, and the game started.
  - The developer's own setup (valid disc, no Shift): no window; the self-test reached a level.
  - The game process is per-monitor DPI-aware (`GetProcessDpiAwareness` = 2) without the launcher setting it, so setting it for the window should not change the game. That API reports 2 for both versions of per-monitor awareness, so this is likely, not proven.
- The USA dump's `main.dol` SHA-256 is `166eb6b7...`: the retail USA rev 1 pressing that calls `DVDDiskCheck` from `main` (the team branch's `variants.toml`). The USA DLL will need the BCA answer described in `MULTI_REGION_GUIDE.md` section 4.
  - *BCA* (burst cutting area): a barcode ring on real Wii discs that the game can read to check it is a pressed disc; with no drive, the runtime has to give the answer the game expects.

What's next:
- The address layer (`nsmbw_va.h` and the tools), then the USA (E1) translation and DLL. Adding a row to the launcher's version table is the last step.
- Not yet run: the compat DLL, a release (`-DNSMBW_RELEASE`) build of the launcher, `package_nsmbw.ps1`, and the window at a DPI other than this monitor's.

## 2026-11-14 — USA (E1) build: address layer, translation, DLL; boots until EGG::AsyncDisplay

What I did:
- *Address layer* (`runtime/include/nsmbw_va.h`; the approach is MULTI_REGION_GUIDE.md's, with PAL as the base): every guest address in our C++ stays written as a PAL rev 1 ("P1") address. For PAL every macro is the identity. A USA build (`-DNSMBW_GAME_VERSION=E1`) maps them at compile time with tables generated from NSMBW-Maps/address-map.txt. The macros:
  - `NSMBW_VA(0x...)` maps an address; one the map has no counterpart for fails the build.
  - `NSMBW_FUNC(tok)` names a translated function by the version's address.
  - `NSMBW_VA_PAIR(hi, lo)` handles an address copied code builds in two halves (`r3 = 0x80430000u; ... r3 + -23776`). Mapping the top half alone is wrong near a range boundary, so it maps the full address and subtracts the low half again.
  - `NSMBW_SDA13(off)` / `NSMBW_SDA2(off)`: for `r13 - off`. `r13` moved 0x300 but the small globals moved 0x2E0/0x2F8 (and other amounts in other parts), so each offset is mapped (USA offsets differ from PAL by +32, -16, +8 ... bytes).
  - `NSMBW_BY_VERSION(pal, usa)` for facts that are not addresses (a REL's size, the game code "SMNP"/"SMNE", the console region EU=2/US=1).
- The hook macros (`PPC_NATIVE_OVERRIDE`, `REGISTER_*`, `MKW_KNOWN_*`) map their own address argument, so the specialisations they define are keyed on the version's address, which is what translated code looks up.
- Tools, all in projects/nsmbw/tools:
  - `unpack_game_code.py` copies `main.dol` and LZ77-decompresses the four RELs from an extracted disc. It reproduces NSMBW-Decomp/original byte for byte from the PAL disc.
  - `nsmbw_address_map.py` reads the address map.
  - `map_function_map.py --prove` converts our function map and compares every word of every function between the versions.
  - `va_codemod.py` wraps addresses in our NSMBW code (idempotent, `--check`).
  - `gen_version_tables.py E1` writes `generated_nsmbw-E1/`: the compiler tables, the USA translator projects, and a converted copy of projects/nsmbw/native for the translator, which finds our overrides by reading those sources.
- USA code from the developer's disc (`main.dol` SHA-256 `166eb6b7...`, the pressing that calls `DVDDiskCheck`) translated into `build/nsmbw-E1*`. `build_nsmbw-E1\` builds `NSMBWCompiled-E1.dll`. The launcher's version table has the USA row.
- Region items: the game code seeded at 0x80000000 (which also picks the NAND title, so the USA save goes to `534d4e45`), the console region, and the options-menu font folder (`US/EngUS` on the USA disc).

What broke / what I didn't expect:
- My REL reader first read `d_basesNP`'s relocation tables where `d_enemiesNP` is loaded (a REL's relocation data comes after its sections and is freed after linking), which looked like 100 changed functions.
- The codemod also wrapped the stub names `nsmbw_runtime_shims.cpp` defines for Mario Kart addresses the shared runtime calls, so the USA DLL failed to link (6 undefined symbols). Such lines now carry `// nsmbw-va: not an address`.
- Shared runtime code outside NSMBW `#if` blocks has NSMBW addresses too: `os_thread.cpp` (OSInitContext, the first USA run's `missing_target 0x801AD0F0`), `gx_fifo.cpp` (`__gx`), and `vi.cpp`.
- `vi.cpp`'s `WriteGuestStateLocked` writes Mario Kart addresses into NSMBW memory on every retrace (an initialized flag, TV format, render sizes, frame-buffer pointers), and gates the post-retrace callback on Mario Kart's `sSystem` address. In PAL NSMBW those land on unrelated variables; the game has worked regardless. They are now mapped like everything else, so USA touches the corresponding words and behaves as PAL does. The bug itself is open (docs/issues.md).
- The first USA runs: a pointer read of the text "Expi" inside our EXIInit copy (`r13 + -N` offsets, fixed with `NSMBW_SDA13`), then the hang below.

What I learned:
- Verified:
  - `map_function_map.py --prove`: of 29,799 function-map entries, 24,602 are identical in USA, 5,159 differ only in ways the map explains (branch targets, r13/r2 and lis-built addresses, pointers), 36 differ, 2 have no counterpart. The 36 are the known region differences (language functions, 50/60 Hz `Configuration::initialize`, the strap screen, the disc check, a DVD-error check) plus a few the checker cannot judge (functions with no known end).
  - The USA translation has exactly PAL's function counts per module (main.dol 16,187; RELs 16,158 / 30,366 / 24,117 / 18,512). The PAL `build/` folders hold stale files from older translations; the metadata lists match.
  - `gen_version_tables.py`: 693 hook tokens, all mapped; no two-step address in the copied code needed review after `NSMBW_VA_PAIR`.
  - PAL after all of it (address layer in every file): title, map and three level entries in 60 s at 180 FPS.
  - USA boots through the launcher (`[launcher] disc: USA, revision 1`): threads, NAND (its own portable save), all four RELs reserved at the USA load addresses (d_enemiesNP 0x809A2CC0, d_en_bossNP 0x80B1C940).
- Not working yet: the USA main thread sleeps in `EGG::AsyncDisplay` (USA 0x802BB6A4, PAL 0x802BB904) on a thread queue at 0x807602F4 and is never woken. PAL sleeps in the same place and is woken. The pre-retrace callback (USA 0x802BAC30) and the waker (USA 0x802BB840) do run on USA, and the translated code of that whole area is equivalent to PAL's, so the waker's own condition must differ: something it reads (a counter, the TV mode) has a different value.
  - `NSMBW_LOG_RETRACE_CB=1` (new) logs the post-retrace callback and its guard. It never fires on either version: NSMBW registers only the pre-retrace callback.

What's next:
- Find which value the waker (PAL 0x802BBAA0) reads differs between the two runs, and from there what in the runtime sets it.
- Then title, map, level, text in English/French/Spanish, the USA save, and the disc check.

## 2026-11-15 — The USA version plays: title, map and levels

What I did:
- Routed the shared runtime's addresses through the address layer too (`va_codemod.py --shared`, 27 files). Every game-memory literal there is mapped, including Mario Kart Wii leftovers: for PAL the macro is the identity, and for USA each one moves to the matching location, so USA does whatever PAL does. `func_` names are left raw in shared files (the Mario Kart stubs in `nsmbw_runtime_shims.cpp` are called by those names). Three literals that are not addresses (a range bound, a stack pointer, an arena top) are marked `// nsmbw-va: not an address`.
- The codemod now also rewrites the hand-written `r13 - 20352u` form (`r13 - NSMBW_SDA13(20352u)`), not only the copied `r13 + -N` form. Five more sites: `nsmbw_os_init_stm.cpp` (3), `nsmbw_exi_probe.cpp`, and Mario Kart STM/interrupt code in `os_init.cpp` / `os_interrupt.cpp`.
- New diagnostics: `NSMBW_LOG_SCHED_DISABLE=1` (the scheduler-disable count: changes around alarm callbacks, SelectThread returning early because of it, and its value after each boot step) and `NSMBW_WATCH_WRITE_CALLS=<hex addr>` (checks a guest word on every dispatched call and reports the call after which it changed, the eight calls before with their r3/r4, and the 64 bytes around it; `NSMBW_WATCH_WRITE` only checks once per frame, too late for boot).

What broke / what I didn't expect:
- After mapping the shared runtime, USA got worse: it exited at boot (the game's global destructors ran) instead of hanging. `NSMBW_LOG_SCHED_DISABLE` showed `SelectThread` returning early because the scheduler-disable count at USA 0x8042A700 was 5,460,993 (0x00535401). The count is in .bss in both DOLs and still 0 after every native boot step, so the junk came from inside the game's start-up. `NSMBW_WATCH_WRITE_CALLS` put the write in the thread start, and the value was the giveaway: 0x00535401 is "ST" 01, the `/dev/stm/immediate` marker that our `__OSInitSTM` override writes to `r13 - 20352`. On USA that PAL offset is the scheduler-disable count (USA `r13 - 0x4F80`). With the count non-zero, the boot thread's suspend returned at once, `main` was never switched to, and the program ran off its end.
  - *.bss*: the zero-filled part of a program's memory, which is not stored in the file, so a non-zero value there was written at run time.
- Before that fix, mapping the scheduler globals (`kThreadQueueArrayAddr`, the pending mask, the reschedule counter, the disable count, the switch-thread callback; NSMBW addresses in a shared header) is what turned the old `EGG::AsyncDisplay` hang into this exit: the old hang came from the runtime's scheduler reading PAL's run-queue location while the USA game put its threads on its own.

What I learned:
- Verified (self-test runs, 60 s each, both rebuilt from the same tree):
  - PAL: boot, strap, course-in, title, game setup, map, level, map, level, map, level, map; no errors; 177.9 FPS average.
  - USA (portable copy, the developer's USA disc): the identical scene sequence, no errors. Screenshots: the title screen, the World 1 map in English with our key prompts, and World 1-1. 60 FPS: the portable copy's default settings (no frame interpolation).
  - The USA save is written to `UserData\NAND\title\00010004\534d4e45` ("SMNE"), separate from PAL's.
  - A fresh USA save plays the opening movie (scene 8) before the map.
- Not checked on USA yet: French and Spanish text, the options menu (F10) and its fonts from `US/EngUS`, the extra pause and map buttons (patched `Layout/*.arc`), quick-save-to-full-save, the HD pack, the disc check's BCA path, any world past 1, and 180 FPS interpolation.

What's next:
- Check the unchecked features above on USA.
- Package both DLLs together (`package_nsmbw.ps1` knows only P1 so far) and let the launcher's setup screen accept either disc.

## 2026-11-15 — One package for PAL and USA, with compat builds; map-cursor fix

What I did:
- Map-menu cursor (reported by the developer): choosing Options in the world-map menu left the map menu's selection brackets drawn behind the options menu. `nsmbw_map_options.cpp` hid the cursor with `dSelectCursor_c::Cancel(0)`, but the map menu's cursor is slot 4 (its `SelectCursorSetup(..., 4, false)`; the game's own close, `func_8077B190`, calls `Cancel(4)`). Now `Cancel(4)`. The pause window's slot 0 was already right.
- Release package: `package_nsmbw.ps1` ships four game DLLs next to one launcher: PAL and USA, each fast (AVX2) and compat (x86-64-v2). New build folders `build_release-E1\`, `build_release_compat\`, `build_release_compat-E1\` (configure lines in docs/BUILDING.md). The script warns about any that are missing.
- Player docs (README.md, PLAYING.txt): USA rev 1 discs are supported; the minimum CPU is SSE4.2 (the compat build), marked as untested on an older CPU; the setup steps describe the launcher's setup window (and Shift to reopen it); the USA save folder. Known issues say the USA version is tested only through World 1.
- The launcher clears `MKW_FORCE_UNSUPPORTED_CPU` after reading it (`nsmbw_launcher.cpp`).

What broke / what I didn't expect:
- The first compat test from the zip loaded the compat DLL but never wrote a log: the test switch `MKW_FORCE_UNSUPPORTED_CPU=1`, which makes the launcher pick the compat DLL, was inherited by the DLL, whose own load-time CPU check (`host_cpu_baseline.cpp`) honours it too and showed "unsupported processor" while loading. Only a test-switch problem (a real old CPU passes the DLL's level-2 check), but it made the compat path untestable on this PC. The old compat-exe hand-off cleared the switch for its child; the launcher now does the same.

What I learned:
- Verified from the zip itself (each a fresh portable copy, the setup hook pointed at the disc, 30-45 s self-test): PAL fast, PAL compat, USA fast, USA compat each loaded the expected DLL (read from the process's module list) and ran boot, strap, course-in, title, game setup and the opening movie with no errors; saves went to `534d4e50` (PAL) and `534d4e45` (USA).
- Not verified: the map-cursor fix on screen (it needs the map menu driven by hand); either compat DLL on a real pre-AVX2 CPU; the USA dev build (`build_nsmbw-E1`) has not been relinked with the cursor fix because a game started from that folder still has the DLL open.

What's next:
- The developer checks the map-menu Options button on screen.
- Check the remaining features on USA (F10 fonts, pause/map buttons, full save, French/Spanish, HD pack, later worlds, 180 FPS).
- Run a compat DLL on a real older CPU or under Intel SDE.

## 2026-11-15 — 180 FPS interpolation stuck at 40 fps: cause found and fixed

What I did:
- Developer report: with 180 FPS interpolation at 528p, the game drops to 40 fps and the log repeats `Presenter fell behind; dropped 140/147 stale presentation jobs` every second. The queue holds 9 jobs (`enqueue_presentations`, `aurora.cpp`), 3 per game frame at 180, and an overflow clears the 7 waiting, so 140-147 dropped of 180 made = about 40 shown.
- Ruled out with 90 s portable runs (each held 178-180 fps): window size (640x480 and borderless 2560x1440), render scale (4K behaved like 528p), the window being covered by a topmost window, the HD pack. The game thread had 66-96 % spare time throughout.
- Reproduced in a 200 s borderless run with the HD pack: about 140 s in, on the world map, it fell to exactly 40.0 fps and stayed there. In that state `AURORA_LOG_WORKER_TIMING` shows acquire 0.02 ms and Present 0.27 ms but **schedule wait 24.6 ms average, 44 ms max**: the presenter is not slow, it is sleeping until deadlines that are too far in the future.
- Added `AURORA_LOG_PRESENT_ANCHOR=1` (`encode_sealed_frame`): logs a group's lead over its own anchor whenever it changes.

What broke / what I didn't expect:
- Before the collapse, every run shows a slow ramp on the map: the presenter's wait for the GPU (acquire) climbs from 0.02 ms to about 5 ms over ~20-30 s, then sits at the 5.5 ms budget. Timed GPU work is flat (~75 ms per second, `AURORA_GPU_TIMING`), and Immediate present mode ramps the same way. The display here runs at 179.953 Hz (`DwmGetCompositionTimingInfo`: 10000000/55570), the game paces 180.0 presents/s: 0.047 extra frames/s, one 5.56 ms frame every ~21 s, which matches the ramp rate (~0.2 ms/s measured, 0.26 predicted). Once saturated, the frame worker is held up and a group occasionally finishes encoding after its own anchor.

What I learned:
- Root cause (the 40 fps lock): `encode_sealed_frame` slides a late group's anchor forward by whole periods, and the cursor `s_lastGroupAnchor` then forces every later group to `last + interval`. The cursor only advances, so a slide is never undone: the whole schedule stays that many periods ahead for the rest of the session. Evidence: the anchor log showed lead 0, then one slide to 16.67 ms (1 period) after a late group (`encode done +4.25 ms vs own anchor`), and the lead stayed at 1.0 period for the remaining ~150 s with no further line.
- Why 2 periods locks it: a group's first slot is due ~14 ms after it is enqueued plus the lead. With 1 period of lead, 5 jobs are still waiting when the next group of 3 arrives (8 <= 9, fine). With 2 periods, 8 are waiting (11 > 9), so every arrival clears the queue and the presenter sleeps toward deadlines it is never allowed to reach. Arithmetic, not yet logged at the moment of a 2-period slide.
- Two other game instances (a USA build and another session's package test) were running during some of these runs, so the GPU timings are not clean. The pacing logic itself does not depend on that.

- Fix (same day): the cursor now lets a lead decay. A group whose own anchor is earlier may start up to 1/24 period (~0.7 ms) before `last + interval`, so one period of lead is gone after ~24 groups (0.4 s); groups still never share an anchor. A 240 s run with the fix: 11 slides to 1.0 period, each logged back down to 0.0 within ~0.4 s, never above 1.0, every 2 s window 179.9-180 fps, one drop of 7 jobs.
- Trade-off seen in that run: slides happen more often than before (11 vs 1 in a similar run), because a lead no longer stays around to absorb the next late group. Each slide holds one frame for a period; not checked on screen whether that is visible.

- Frame interpolation "Match display" (same day, developer's request): Config.toml `frame_interpolation_fps = 1`, F10 and ImGui pickers. aurora caches the window's display refresh (`aurora_get_display_refresh_hz`, `window.cpp`): SDL's display mode, replaced on Windows by DWM's composition rate when they agree within 1 Hz, because Windows modes report whole hertz. On each paced frame `vi.cpp` (`MatchDisplayRateTick`) picks slots = round(refresh / 60) and, within 0.5 % of that multiple, stretches the 60 Hz game frame to slots / refresh (16671 us here), so presents equal the refresh exactly; otherwise it uses the multiple below the refresh with the clock unchanged (144 Hz -> 120). The VI interval is now kept in nanoseconds. 240 FPS is offered again (the config reader used to rewrite 240 to 180).
- Match display test (240 s, borderless 2560x1440, 528p, HD pack): log `179.953 Hz (DWM 179.953, display mode 179.959) -> 180 fps interpolation, game frame 16671.000 us`; 0 slides (11 with fixed 180), fps 178.9-180, one drop of 7 jobs, audio backlog 0.002 s.
- **Correction:** the creep is not the refresh mismatch. With presents matched to the display it still ramps the same way (acquire 0.02 -> ~1.8 ms, then Present 0.2 -> ~3.8 ms over ~30 s on the map, back to 0.2 after a scene change). The ~0.2 ms/s agreement above was a coincidence. Ruled out since: live textures and texture caches (`AURORA_LOG_TEXTURE_STATS`, flat or cycling), GPU work (flat), GPU clock (flat ~1150-1170 MHz across a ramp), present mode (Immediate ramps too). With the lead-decay fix it no longer costs frames, only up to ~5 ms of extra latency. Cause unknown.
- DWM's reported rate varied between runs (179.953 in most, 180.002 in two), so the matched interval follows whatever DWM reports when the window opens or changes display.
- 240 FPS test (150 s, 2560x1440 borderless, scale 4.09 in the config): presented 178-181 fps (the display's limit), 8821 jobs dropped (~60/s), 17 slides, game thread 56-76 % idle, timed GPU work 113 ms/s. The log only shows aurora's initial "scale 1" line, and the GPU-timing labels are logical sizes, so the 4K render scale is unconfirmed; the screenshot's geometry edges look smooth.

What's next:
- The developer plays with Match display and reports hitches or latency.
- Find the creep: PresentMon (present mode composed vs independent flip, display latency per present), and whether it happens at 120 or with interpolation off.

## 2026-11-15 — Render scale not kept between launches (fixed); it also explained the missing HD tiles

What I did:
- **Render scale not remembered.** `runtime_config.h` `IsSupportedResolutionMultiplier` accepts only 0, 1, 1.5, 2, 3, 4, 6, 8 when Config.toml is read (unchanged since `ec226e8`). Since `31d39f4` (2026-11-07, presets by height) the menu saves 720p = 1.3636, 1080p = 2.0455, 1440p = 2.7273, 4K = 4.0909, 5K/6K likewise, so every preset except Auto and 528p is written correctly and rejected on the next launch, which falls back to 1.0. Evidence: the same portable copy with `resolution_multiplier = 4.09091` rendered `native 640x528` passes (`AURORA_GPU_TIMING`); with `NSMBW_RES_SCALE=4.09091` the same config gave `native 2618x2160`. Consequence: the 240 FPS "4K" test above actually ran at 528p.
- **HD pack missing on ? blocks, bricks and placed coins in levels.** These are animated tiles; their pack art is the 32x32 format-5 frames in `World\Blocks\{Yellow,Blue,Orange}` and `World\Bricks`. Old builds run from scratch copies (same save, scale 4, their own pack): 10/28 (`fde1606`) shows the HD art; v0.2.2 (`32e8f44`, 11/07) and current looked like the original 32x32 art upscaled. Aurora commits in that range: `cd62742`, `e9039fb`, `65ad310`.
- **Render-scale fix:** `IsSupportedResolutionMultiplier` accepts 0 or any finite 1-8. A second cap hid behind it: `nsmbw_product.cpp` pulled any saved scale above 4.0 (the old "4x" preset) back to 4.0 at startup, so a saved 4K would have become 4.0 / "Custom"; the cap is now the 4K value (2160 / 528, +0.01 for the 6-digit rounding in Config.toml). 5K/6K are still pulled back to 4K at launch, as that comment intended. Verified on a portable copy without `NSMBW_RES_SCALE`: saved 4.09091 rendered `native 2618x2160`, saved 2.72727 (1440p) rendered `native 1745x1440`, and Config.toml kept both values.
- Added `AURORA_LOG_REPLACEMENT_LOOKUPS=1` (`texture_replacement.cpp` `find_replacement`): each pack lookup's outcome once per key (cached / loaded now / no pack entry / failed earlier) and the size handed back.

What broke / what I didn't expect:
- **Three wrong turns, all from screenshots judged by eye.** (1) "Removing the preload lists brings the HD tiles back": a clean A/B (no lists at all vs the seed list) looked the same in 1-1, and the lookup log shows the 17 tile frames resolving to their 256x256 pack textures in both (`loaded now` then `cached`, or `cached`). The preload is not the cause. (2) Building with the 10/28 `scaled_tile_cache.cpp` (before `e9039fb`) looked HD in one run, but three repeat runs of the current file looked the same as it, and `e9039fb`'s only behaviour change (dropping an atlas whose tile copies change scale) never logged a drop. The ? block's "?" animates, so crops from different frames differ in shape; judging HD vs original from that shape is unreliable.

What I learned:
- **The HD-tile report is the render-scale bug.** ? blocks, bricks and placed coins are animated tiles: each frame the game draws the tile's animation frame (HD pack art, bound as 256x256 - `NSMBW_LOG_TILE_FRAME_BIND`) into a 32x32 area of the frame and copies it into the tileset atlas with a strided `GXCopyTex` (`NSMBW_LOG_SMALL_COPIES`: six slots in 1-1, the blue coin, brick and ? block at (480/512/544, 32), coins at (960, 0/32) and (992, 0)). That copy is made at the render scale, so at 528p it is 32x32 and the HD art is squeezed back to the original size; sprites sample the HD texture directly and stay HD at any scale. Dumped slot copies (`AURORA_DUMP_TILE_ATLAS`): the ? block at 1x is 32x32 with square rivets and a stair-stepped "?", at 4x 128x128 with round rivets and clean 45-degree chamfers - the pack's art, which is itself drawn in a pixel style. Since `31d39f4` (11-07) every launch ran at 528p whatever the menu said, so the tiles looked un-HD from v0.2.2 on; with the render-scale fix they are HD again at any scale above native.
- The earlier "not caused by the render-scale bug" was wrong: I judged the pack's pixel-style "?" as original art. The atlas dump with and without `e9039fb`'s scale drop was identical, and the preload made no difference, so neither is involved.
- Coverage of this pack (not a regression): the ? block strip has 20 frames, 16 in the pack (`World\Blocks\Yellow`); 4 have no entry. The brick animation frames (RGB5A3) have no entry either - the pack's one `World\Bricks` file is format 14 - so animated bricks stay original art even at 4x. The 10/28 build loaded the same 16 Yellow frames.
- At 528p these tiles cannot show HD art in any build: the copy is native size by design.
- The pack's tile frames are 256x256 BC7 DDS (DX10 header, 65,684 bytes).

What's next:
- The developer checks ? blocks and coins at their usual render scale after a restart.


## 2026-11-15 — Player 1 character: every write found (investigation, no code yet)

What I did:
- Traced everything that writes `daPyMng_c::mPlayerType[4]` (0x80355160), the table of which character each player slot plays, as groundwork for an F10 "player 1 character" option. The plan and the full table of writers are in docs/futureplans.md section 7a.
- The DOL side was easy (NSMBW-Decomp's `syms.txt` names it). The Add/Drop Players screen lives in `d_basesNP.rel`, which has no symbols, so two small scripts did the mapping:
  - a relocation scanner: a REL stores, for every instruction that refers to a DOL address, a *relocation* entry (the loader patches the address in at link time). Listing every relocation that points at 0x80355150-0x803551A0 gives every REL function that touches the player tables, without reading 1.8 MB of code;
  - a class labeller: each class's state table (pointers to its state functions) sits right before its `Class_c::StateID_Name` strings in the REL's data, so a state function's pointer location names its class. That labelled `dCharacterChangeSelectBase_c` (the selector), `dNumberOfPeopleChange_c` (the Add/Drop screen that owns the selectors) and ~20 others.
  - Both scripts were in the session's temporary folder, not the repo.
- Read the save manager's two copy loops, the five writers and the selector's scroll and "taken" logic in the translated code (`build/nsmbw*/functions/func_<addr>.cpp`), and read the constant tables they index straight from `NSMBW-Decomp/original/d_basesNP.rel`.
- Checked the disc and the HD pack for a Mario portrait in the selector's style: there is none (the selector only ever shows Luigi and the two Toads). Made candidate images from an upscaled Mario Kart Wii mugshot (Real-ESRGAN's anime model, then reframed to match Luigi's portrait); which image to use is not decided.

What broke / what I didn't expect:
- My first pass only matched the table's exact address and decided the Add/Drop screen never writes it. It does, through a register that holds the table's base with an offset in the store (`FlatWriteRam32(r6, ...)` after `r6 = 0x80350000 + 20832`), which my "write through the base register" count missed. Reading the loop bodies found the commit (0x807A0BF0) and the slot reset (0x807714C0; *corrected later the same day: it runs when a slot's selector starts, not on cancel*).
- Two of the relevant helpers are inlined into their callers (0x800BB180 into the `dInfo_c` constructor and 0x807A0DB0; 0x8076FE60 / 0x8076FE40 into 0x807702A0 / 0x80770D80), so overriding them at their own address would not change those call sites (CLAUDE.md's second bug class).

What I learned:
- The save already keeps the table (it stores, per character, the slot that plays it), so a changed player 1 survives save and reload without new code.
- Player 1 turns back into Mario because `dNumberOfPeopleChange_c` (0x807A1E80) resets the whole table to Mario/Luigi/Yellow/Blue when a file is started from game setup (scene 10), and a slot's selector starts it on a fixed default (0x807714C0). Player 1 never gets a selector of its own: the reset marks slot 0 as already joined.
- Nobody but player 1 can ever be Mario: the selector cycles positions 1-3 only, and position 0 (Mario) has no portrait in `charaChangeSelectContents.arc`.
- Not verified by running: the meaning of the `+0x6C8 == 1` condition in 0x807A1E80 (probably "one player"), and what the selector shows if a slot is handed Mario. Everything here is PAL; the USA REL has not been compared.

What's next:
- On the developer's go-ahead: the F10 option and the overrides in futureplans 7a steps 1-3, tested with `NSMBW_WATCH_WRITE=80355160`; then decide on step 4 (Mario for players 2-4, needs a fourth portrait).

## 2026-11-15 — Player 1 can play any character (F10 > Advanced)

What I did:
- New option "Player 1 character" (F10 > Advanced; Mario, Luigi, Blue Toad, Yellow Toad), changeable on the world map. It writes `daPyMng_c::mPlayerType[0]` and swaps with the slot that had that character. The save already stores that table, so the choice is per game file. Design and open points: docs/futureplans.md 7a.
- The investigation entry above planned five code overrides. Reading every reader of the selector's constants (through the REL's relocation table) showed the Add/Drop Players code only knows characters through five constant tables in d_basesNP's read-only data, all loaded from memory at run time. So `nsmbw_p1_character.cpp` rewrites four of them every frame with Mario and player 1's character swapped (a *transposition*: a swap of two values that leaves the others alone). The game's own code then keeps player 1's character at file start, starts no other slot on it, and offers Mario in its place. No code override was needed for steps 2-3.
- Two overrides, both structural copies with marked `EDIT` lines:
  - 0x80773840, the selector card's lives cache: the card standing in for Mario shows Mario's lives.
  - 0x809027C0, the world-map player's constructor: it always built Mario's model (model type 0). It now passes player 1's character.
- The selector card's picture: `nsmbw_mario_portrait.cpp` overwrites player 1's character's portrait with a Mario picture right after the game reads `charaChangeSelectContents.arc`. Same size and format, so every pointer into the archive stays valid; the original is put back when player 1 changes.
  - To know when and where the archive was read, the shared DVD layer got a read notification, `RuntimeDvd::SetReadObserver` (`dvd.cpp`, `dvd_generated_files.h`).
  - The picture comes from `nsmbw_data/portraits/Im_plofileMario_00.tpl`, made from any PNG with the new `projects/nsmbw/tools/make_portrait_tpl.py`. Failing that, the disc's own Mario head from the score screen is used.
- `NSMBW_DEBUG_P1_CHARACTER` now calls the option's setter once on the first map; `NSMBW_LOG_P1_CHARACTER=1` logs the swaps and patches. `nsmbw_product.cpp` exposes `NsmbwDataDirPath()` for native files.

What broke / what I didn't expect:
- **The Toads' numbers are the other way round from NSMBW-Decomp's `PLAYER_TYPE_e`.** Setting 2 ("Yellow Toad" there) gave Blue Toad in the level and on the HUD. The decomp's own code agrees with the game: its map HUD table maps 2 to `P_BkinoFace`, and the selector card that shows lives of 2 makes `P_kinoB` visible (pane slot card+4; the names are fetched in the order lui, kinoB, kinoY). The menu labels and the portrait mapping were fixed, and the investigation entry above is corrected. Trust the decomp's code over its enum names.
- **The map player stayed Mario** while the HUD showed Luigi, even in a freshly built map scene. The world-map player's constructor hardcodes model type 0.
  - My first fix took the model type from the REL table 0x8093CDF0 ({0,1,3,2}), which the other map players use. Blue Toad then walked the map as Yellow Toad: that table maps a slot to its default character, it does not map a character to a model. The model type is the character number itself.
- **A build error:** `runtime_config.h` includes `toml.hpp`, which the native-override target has no include path for. That's why the data folder now comes through `NsmbwDataDirPath()`.

What I learned:
- Verified in game (portable copy, self-test with `NSMBW_AUTO_PRESS_STOP_IN_LEVEL=1`, so the player dies and the map is rebuilt):
  - Each of Luigi, Blue Toad and Yellow Toad set on the map gave that character in 1-1, with its own HUD head and lives (Luigi x04, Blue x05, Yellow x05).
  - The next map showed that character's model and head.
  - Shots: `build_nsmbw/shots/p1luigi3_map2_0.png`, `p1c2_*`, `p1c3_*`.
  - The portrait patch found the archive at file select (scene 10) and on every map, and logged the right picture (Luigi -> `Im_plofileLuiji_00`, 2 -> `Im_plofileKinoB_00`), from both the disc fallback and a made TPL.
- `make_portrait_tpl.py`'s XXH64 matches the reference test vectors. Hashing the disc's three portraits reproduces the three file names in the developer's HD pack exactly (`tex1_150x150_4b19253008e5a918_5` = Luigi, etc.), so the HD name it prints for a new portrait is the one the loader will look for.
- USA: the five tables and both overridden functions are at the same addresses with identical bytes in the USA REL. The DOL's player tables are -0x300, mapped by `NSMBW_VA`. The USA DLL compiled; it did not link because a USA game was running from `build_nsmbw-E1`.
- Not verified:
  - the Add/Drop Players selector itself (needs a second player): Mario offered in player 1's character's place, with his portrait and lives;
  - the F10 row on screen;
  - switching back to Mario;
  - starting a file whose save has a non-Mario player 1;
  - the other players' map models in multiplayer (0x808EB7D0 indexes the slot -> default character table by its actor parameter);
  - the USA build running.

What's next:
- The developer: check the F10 row, then Add/Drop Players with a second controller, and save, quit and reload with Luigi.
- Choose the Mario portrait; install it with `make_portrait_tpl.py --hd-pack`.
- Link and run the USA build once its running game is closed.
- (Later the same day) Developer report: changing the character in F10 did not change the map. The constructor fix only applies to a map player built afterwards. Now the map reloads itself after a change: `NsmbwP1CharacterTick` remembers the model type the constructor used, and when it differs from player 1 on the map, F10 has been closed for 30 frames and no scene change is pending, it calls `0x809218B0` (dScGameOver_c's "back to the map": `setNextScene(WORLD_MAP, 0x80102B50())`, the parameter built from `dInfo_c`'s current world and node). The first test showed nothing because the test switch fired on the map's first frame, before the map player existed (logged `model 1`); it now waits 300 frames. Verified: the map reloaded and showed Luigi on the same node. The USA build was linked (its game had already been closed) but not run.

## 2026-11-15 — Mario in the Add/Drop Players selector (four characters)

What I did:
- The developer asked for a character select for player 1 even after choosing 1 player, using the game's own Add/Drop screen. Stage 1, done: that screen's carousel now offers all four characters. Design: docs/futureplans.md 7a.
- Layout (`nsmbw_layout_patch.cpp`, `PatchCharaContents`), generated at boot like the pause menu:
  - adds `Im_plofileMario_00.tpl` to `charaChangeSelectContents.arc` (new: inserting a node into a U8 archive, `AddArchiveFile`);
  - adds a texture-list entry (`AddTexture`) and two materials cloned from Luigi's (`CloneMaterial`);
  - adds `P_mario_00` / `_01` cloned from `P_lui_00` / `_01`.
  Verified by parsing the generated archive: texture 5, materials 14 / 15, panes using them, a 150x150 RGB5A3 picture.
- Code, in `nsmbw_p1_character.cpp`:
  - native `0x8076FD70` (position -> card value; Mario is 7, greyed 10);
  - copies of `0x807708E0` (Mario taken check; scroll to position 0), `0x807736B0` (show Mario's pane and lives for his value), `0x8076E600` and `0x8076EA00` (arrow ends).
- Retired from the first version, because Mario now has his own position and card:
  - swapping the position tables;
  - the lives-cache override (0x80773840);
  - overwriting a portrait in memory, and the DVD read notification it needed (`dvd.cpp` and `dvd_generated_files.h` are back to their committed state).
  What stays swapped: the file-start reset, each slot's start character, and the slot -> start position table.
- `NSMBW_TEST_INPUT` entries can start with `p<N>:` to script players 2-4; a scripted player counts as connected (`nsmbw_controls.cpp`).

What broke / what I didn't expect:
- The first design (swap Mario and player 1's character in the position tables) was only half right. The selector's confirm code (0x807708E0) and its greyed-out check (0x8076FD70) map positions to characters by hand, not through the tables, so a Mario sitting in Luigi's place would have been judged "Luigi, taken" and could not be chosen. Replaced by the four-position carousel.
- Scripting player 2: the first runs confirmed player 2 at once.
  - A logged confirm (now permanent under `NSMBW_LOG_P1_CHARACTER`) moved by exactly 120 frames when the "join" tap did, so it was that tap.
  - A scripted remote is connected from the start, so its selector opens without joining, and the first `2` is the confirm.
  - Also: `$Input` is a reserved PowerShell variable, which emptied the script in an earlier run.
- The scroll directions are the reverse of what I assumed: screen-right goes down a position. Luigi is position 3, so Mario is three presses right.
- Arrows: both showed on Mario's card. The arrow code (0x8076E600, and 0x8076EA00 when arriving at an end) hard-codes position 1 as the first end.

What I learned:
- Verified (portable copy, scripted players 1 and 2; shots `build_nsmbw/shots/sel10_*`, `sel12_*`, `sel13_*`):
  - player 2 scrolls Luigi -> Yellow -> Blue -> Mario, with the portraits and x05 lives on each card;
  - with player 1 as Mario, Mario's card is greyed and confirming it is refused (logged);
  - with player 1 as Luigi, player 2 opens on Mario with only the left arrow, scrolls to Blue (both arrows) and back (left arrow only), confirms Mario, jumps in next to Luigi, and the map HUD shows Luigi x05 and Mario x05.
- The card picture value is the selector's only notion of a portrait (0 Blue, 1 Yellow, 2 Luigi, +3 greyed, 6 none); the card code has a function per character for the picture and lives.
- Not verified: player 2's map model as Mario; the custom-TPL portrait in the selector (only the disc fallback was on screen this time); USA with these overrides.

What's next:
- Stage 2: player 1's own selector after "1 player".
  - Log the 2-player game-setup path (script "2 players" with a `p2:` player).
  - Then make 1 player take it with slot 0 not pre-joined (`dInfo+0x384`).
- USA: `gen_version_tables.py E1`, compare the new functions' bytes, build and run.

## 2026-11-15 — A character select for 1 player

What I did:
- Stage 2 of the developer's request: choosing "1 player" on the Number of Players screen now opens the game's own Add/Drop screen ("1 Players") with a selector for player 1, offering all four characters. Code: `nsmbw_p1_character.cpp`. Design: docs/futureplans.md 7a.
- How game setup works, from state logs of both paths (scripted input):
  - "1" went StartMember -> LowBatteryCheck -> map.
  - "2" went StartMember -> ConnectionCheck, with the Add/Drop screen (`dNumberOfPeopleChange_c`) running one selector for the extra player.
  - StartMember's execute (0x80918B00) decides: it writes the join states `dInfo+0x384 = {3,0,0,0}`, and for an index > 0 sets the screen's count (`+1732`) and changes to ConnectionCheck.
  - A 2-player run with player 2 choosing Yellow Toad showed the choice survives into the game (map: Mario and Yellow Toad).
- Overrides (structural copies, `EDIT` lines, all only when `OnePlayerSelect`: scene 10, count 1, Mario in the selector):
  - 0x80918B00: "1 player" takes the multiplayer branch (count 1); player 1 starts not joined.
  - 0x807A0DB0: the slot -> remote table's entry for player 1 stays -1 instead of remote 0.
  - 0x807A11A0, 0x807A14D0, 0x807A1510: the loops that wire, start (`+665`), wait for (`+666`) and finish selectors run over `count` selectors instead of `count - 1`.
  Selector 1 is the card in the middle; it claims the first free connected remote at the start of its select state (0x8076FAE0), which is now player 1's.

What broke / what I didn't expect:
- First attempt (only StartMember): the screen opened with no selector, because it only ever starts selectors for *extra* players. I removed that override until the rest existed rather than leave a worse 1-player start.
- Then I started selector 0 (slot 0). It worked logically: logged card values showed position 0 -> Mario, then Blue after a scroll. But the card on screen stayed blank and didn't follow the scroll: selector 0's card is never placed, and the middle card belongs to selector 1. Switching the loops to selector 1 fixed it.
- Two flags I misread before checking: `+662` is "animating", not "chosen" (`+666` is chosen); 0x807A0D20 is "player 1 pressed back" in game setup (that branch is the cancel path that resets the table), not "done".
- Two more `
`-in-a-heredoc build breaks while adding log lines (C++ strings written through a shell heredoc lose their escapes); fixed with the editor.

What I learned:
- Verified (portable copy, scripted player 1; shots `build_nsmbw/shots/one8_*`, `one9_*`):
  - "1 Players" with player 1's card on Mario (x05, left arrow only);
  - left x3 -> Blue, Yellow (both arrows), Luigi (one arrow);
  - confirm (logged at position 3); Luigi jumps in; Start Game; the map HUD shows Luigi x05.
- USA: all 13 new overridden functions and tables are byte-identical at the same addresses in the USA REL; the USA DLL builds and links. Not run.
- Not verified: Back from the "1 Players" screen; a real controller; the title says "1 Players" (the game's own plural text, never meant for 1).

What's next:
- The developer tries it with a controller (F10 option, Add/Drop with two players, "1 player" select).
- The "1 Players" title; the Mario portrait image; committing.

## 2026-11-15 — Character select: fixes from the developer's play test

**What I did**
- Carousel order: Mario is now the leftmost card (positions 3, 2, 1, 0 = Mario, Luigi, Yellow, Blue; the position <-> character tables are rewritten with Mario on, and 0x8076FD70 / 0x807708E0 map through them instead of hard-coding position 0).
- Player 1 chooses with any player count in game setup, each card in its own column (0x807A0170 copy places selector 0 too).
- Voices: no Mario "here we go" on choosing "1" (0x807AC7A0); Mario's own join voice on his card (0x80771090); Start Game plays player 1's character's decide voice and VoiceEndWait waits on it (0x807A1B60, 0x80919130).
- Back on Start Game / Back re-opens the character select (0x807A1B60 flag + 0x80918D10 copy).
- Map reload after a character change waits on the game-stop word (0x8042A228) instead of the options menu's own state, and the request is cleared when a map player is built.
- Default portrait: made from the developer's original 64x64 Mario Kart Wii image, resampled to 150x150 without the AI upscale (developer request); the HD file is renamed to the new hash (`tex1_150x150_809770f85bf8b175_5.png`).

**What broke**
- Scripted 2-player runs played as 1 player: with the stop scene set to the map, the self-test's own presses picked "1" first. Scripts that need game setup must stop the self-test at scene 10.
- The Number of Players screen has "1" on top and 2/3/4 below, so "2" is a down press, not right.

**What I learned**
- A *structural copy* is our own C++ copy of a translated game function with one changed line (marked EDIT), registered at the function's address so the game calls ours.
- Card placement per player count is a 4x4 table (0x80935330: count 2 -> spots 7/8, 3 -> 4/5/6, 4 -> 0..3) into ten null panes at screen+1500.
- Sound names come from the disc's BRSAR: Mario JOIN 797/798, DECIDE 803/804; Luigi 869 / 875; Blue Toad (KO) 940 / 946; Yellow Toad (KO2) 1010 / 1016.

**What's next**
- Developer play test with sound; Free Mode / Coin Battle number-of-players screens with the "1" voice skip; map model after an F10 change from the real menu (checked here through the debug setter, which uses the same setter).

## 2026-11-15 — Player 1's character moves from F10 to Add/Drop Players

**What I did** (developer request: remove the F10 option, let the map's Add/Drop Players change player 1)
- Removed the "Player 1 character" row from F10 > Advanced (`nsmbw_options_menu.cpp`). The setter stays for `NSMBW_DEBUG_P1_CHARACTER` and the map pick.
- World map Add/Drop Players: player 1 now has its own card (left spot) running the same selector as game setup. Inside the screen player 1 starts not joined (0x807A0DB0 copy writes state 0 into the screen's copy only), selector 0 claims remote 0, and OK (0x807A1510 copy, 0x807A0D20) is taken only once player 1's card is confirmed.
- After OK the map reloads with the new model once the screen has closed.

**What broke**
- The first version reloaded the map as soon as player 1's card was confirmed, under the open screen: the selector writes `mPlayerType[0]` on confirm and the map's Add/Drop screen does not set the game-stop word. Fixed by also waiting until the screen's per-frame card placement (0x807A0170) has stopped for 30 frames (docs/issues.md).
- Test scripting: after a fresh game setup the map's opening swallowed early menu presses; the 2-player test used the second map visit (`3.2@...`).

**What I learned**
- On the map the recruit state ends only on player 1's OK; it never waits for choices (that wait is game-setup only), so the OK had to be gated on player 1's card.
- The map HUD lists players in character order, not slot order (Luigi above Blue Toad with player 1 as Blue Toad).

**Verified** (portable copy, scripted): 1 player picks Blue Toad on the map -> map reloads with Blue Toad's model and HUD; same with player 2 as Luigi in the game. **Not checked:** the 2-player Add/Drop screen itself on screen (only its result), dropping/adding other players in the same visit, a real controller, USA.

**What's next**
- Developer play test of the map pick.

## 2026-11-16 — Map reload after the Add/Drop pick: the fade starts on OK

**What I did** (developer: "it waits way too long", then "make the black fade start immediately" and "shouldn't even see the old model")
- Measured with VI ticks in the log: OK at tick 2282, reload requested at 2333 (51 frames), because the reload waited 30 frames after the game-stop word cleared and 30 after the Add/Drop screen stopped drawing. Cut both to 2 frames: 23 frames, the screen's exit animation.
- Screenshots 0.2 s apart then showed the old map (Mario's model, HUD sliding in) for ~0.6 s after the screen closed, then the wipe. My earlier "about one frame" was wrong: those screenshots were 1 s apart.
- Now the OK itself (0x807A1510 copy) requests the reload on that frame and starts the fade-out with `dFader_c::startFadeOut` (0x800B0A90). First with 20 frames; the developer then asked to try it without the fade, and a 1-frame fade-out (a cut to black on the OK frame; `nofade_*.png`: the screen mid-exit, then black, then the wipe in) is what they kept. `NSMBW_P1_OK_FADE_FRAMES=<n>` sets another length for A/B. Result (`build_nsmbw/shots/reloadt9_*.png`, 0.2 s apart): the screen's exit animation, at most one shot of the map, then black, then the wipe in with Blue Toad. The developer watched it and said it was good.

**What broke**
- `startFadeOut` returned 1 but nothing changed on screen. Logging the fader (`mFader_c::mFader`, 0x8042A720; status at +4) every 3 frames: it stayed in FADE_OUT (3) for 63 frames, then OPAQUE (0), then the new scene's FADE_IN (2). The game does not run the fader's calc while the map's menu is up.

**What I learned**
- The fix runs `dFader_c::calc` (0x800B0B00) from our per-frame tick on any frame the game did not (the fader's current frame, u16 at +12, unchanged since the last tick), only while our OK fade is running. Once the fader is OPAQUE, the scene change proceeds with it as it is (its own fade-out is not repeated).
- A *fader* is the game's full-screen transition object (fade, circle wipe, Mario wipe); one is current at a time, and a scene change fades it out, swaps scenes, and fades it back in.

**What's next**
- Developer play test.

## 2026-11-07 and 2026-11-14 — Aspect ratios, resolution presets, save backups (recorded 2026-11-18)

These were committed without a progress-log entry; the details are in the commit messages, docs/futureplans.md 1a/1b and docs/issues.md (2026-11-07 entries). Summary for the record:

**What I did**
- `31d39f4`: resolution presets named by render height (528p native, 720p ... 6K; the base frame is 640x528, so a preset of H rows is scale H/528); `graphics_api` honoured for NSMBW, with `auto` meaning Vulkan under Wine/Proton; a save backup per launch (`SaveBackups/`, 10 kept); a 16:9 / 4:3 row in F10, applied after a restart; the button-prompt style row.
- `98b406c`, `9dac290`, `30d53ab`, `48590fe`, `fddf2d4`: `[video] aspect_ratio` and an experimental 21:9 that widens the game's own view (the level view width at 0x8042D058 drives both the projection and the culling), with the HUD, fades and the world map's camera corrected.
- `8a7d19b`, `73e5935` (2026-11-14): 21:9 menu backgrounds widened to the screen edges (9 layouts), and the tile drawer draws enough columns that the ground no longer pops in at the right edge.

**What broke**
- The first 21:9 attempt only stretched the picture (same projection, wider viewport); measured from captures and withdrawn the same day (`30d53ab`) before the version that widens the view.
- 4:3 turned out to be the game's own letterboxed mode (3D viewport top=52 height=352), so the F10 row says so.

**What I learned**
- Not verified: the save-backup rotation past 10 files, Proton (no Linux test here), fractional render scales, 21:9 in later worlds, bosses and cutscenes.

**What's next**
- Covered by the v0.3.0 checklist (next entry).

## 2026-11-18 — Upstream #420/#421 reviewed, power-up freeze toggle investigated, version 0.3.0

**What I did**
- Version number set to 0.3.0: `runtime/cmake/NsmbwProduct.cmake` (exe version resource, `0,3,0,0` / `0.3.0`) and `package_nsmbw.ps1` (zip name). Nothing built from it yet.
- docs/futureplans.md: the triage table now says what was built since 2026-11-07 (items 1-4, 8, 9, 11), 0.2.3 is recorded as never released (its items ship in 0.3.0), and two new sections: 7b (freeze toggle) and 7c (upstream review).
- Read upstream WiiCompiled #420 and #421 (on `origin`, 172 commits past our merge base) for fixes that matter to NSMBW.
- Investigated the "item pickup lag" toggle promised in the v0.2.2 notes.

**What broke**
- Nothing; no code other than the two version strings changed. The translator was patched temporarily for the test below and the patch reverted (`git diff -- translator` is empty).

**What I learned**
- Upstream: `crorc` is computed wrong in our `ppc_isa_cr.h` too, but NSMBW's translated code never calls it. Translating the PAL DOL with upstream's GQR-loop and `nor.` fixes applied gave the same 16,187 files with no differences (both runs to the scratch folder; RELs not tried). The rest is runtime robustness (crash-safe save writes, fiber lifetimes) and a GX performance rework that would conflict with our GX changes. None of it is needed for 0.3.0; details and the order to port it in are in futureplans 7c.
- The freeze: `dAcPy_c::executeChangeInit` (0x80141080) calls `daPlBase_c::stopOther` (0x8004E050), which sets the actor execute-stop request, but only while bit 1 of `dInfo_c::mGameFlag` (0x8042A260) is set; with the bit clear the game already has a no-freeze path. An *execute-stop request* is a bit mask the game copies once per frame into `dActor_c::mExecStop`; every actor whose own mask overlaps it skips its update that frame. A structural-copy override of 0x80141080 can take the no-freeze path behind an option. It can't be done at `isPlayerGameStop` (0x8004E040) because the translator inlined that leaf into 2 shards, and that check also drives the pipe, door and goal-pole freezes. Estimate: about half a day with testing. Not built.

**What's next**
- Decide whether the freeze toggle goes into 0.3.0.
- The release checklist: rebuild the four DLLs from one commit, test PAL and USA (USA past World 1), the compat build on an older CPU or Intel SDE, the package from outside the repo, then the release notes and the `v0.3.0` tag.

## 2026-11-18 — Option: no power-up freeze (F10 > Advanced)

**What I did**
- `projects/nsmbw/native/nsmbw_power_up_freeze.cpp`: structural copies of `dAcPy_c::executeChangeInit` (0x80141080) and `executeChangeNormal` (0x80141460), generated by a script from `build/nsmbw/functions/func_<addr>.cpp`. With the option off, the first skips `stopOther` (0x8004E050) and the inlined `dAudio::pauseMove`, and both return 0 instead of `isPlayerGameStop()`. With it on (the default) they do what the originals do. Each changed line is marked `EDIT`.
- Setting `[gameplay] power_up_freeze` (`runtime_config.h`), `settings_overlay::settings::PowerUpFreeze()` / `SetPowerUpFreeze()`, and a "Power-up freeze" row at the top of F10's Advanced tab with the note "Off: the level keeps moving while Mario changes size". It applies from the next power change.
- Test hook `NSMBW_DEBUG_P1_POWERUP=<power-up>@<ticks>` (`nsmbw_tick_read_pump.cpp`): that many VI ticks into the first level after a world map, it writes player 1's pending power-up (`mPowerupCopy2`, +5344), as a pickup does, then logs `dActor_c::mExecStopReq` (0x80429FD8) and `mPowerup` (+4240) for 90 ticks.
- Shard manifests (PAL and USA) and `gen_version_tables.py E1` re-run; `va_codemod.py --check` and `--shared --check` report 0 files. Version 0.3.0 docs: README features, its Future Plans (USA and the AVX2 requirement were still listed as plans), futureplans item 16 / 7b.

**What broke**
- The first test run changed nothing: the save's Mario was already Super Mario, so a mushroom (1 -> 1) is not a change. Fire flower (2) after that.
- Planned as one override; reading `updateChange` showed `executeChangeNormal` also returns `isPlayerGameStop()` on every frame of the flashing, and a true return makes `executeMain` stop the player himself. So both functions are overridden.

**What I learned**
- Results (1-1, ~2 s in, self-test presses stop in the level; PAL from a portable copy of the dev build with a copy of the save, USA from `build_nsmbw-E1`'s portable folder, its Config.toml restored afterwards):

| Version | power_up_freeze | Frames with `mExecStopReq` = 0x0F | `mPowerup` after |
|---|---|---|---|
| PAL | true | 58 (+0 to ~+57) | 2 |
| PAL | false | 0 | 2 |
| USA | true | 58 | 2 |
| USA | false | 0 | 2 |

  So with the option on the game's own freeze runs unchanged (0x0F = every actor kind is told to skip its update, about 1 s), and with it off nothing is stopped and the change still completes. The word around the byte read `0x0F000F00` while frozen, i.e. the request and, two bytes later, the applied `mExecStop` copy.
- Screenshot of the F10 Advanced tab: the row, its On/Off buttons and the note are drawn, and five rows fit (the tab's limit; there is no room for a sixth).
- Not verified: by playing (a real ? block pickup, damage, mini mushroom, propeller/penguin, Yoshi), that enemies visibly keep moving (only the stop request is measured), and multiplayer (which already takes this path).

**What's next**
- Developer play test with the option off.

## 2026-11-18 — Options menu audit: Bloom removed, what the Advanced switches do

**What I did**
- Traced every options-menu row to the code that consumes its value. All are live for NSMBW except Bloom.
- Removed Bloom (issues.md, 2026-11-18): the row and setters, the Shift+F10 "Disable bloom" box, `[video] disabled_post_processing_paths`, `game_graphics_options.h`, and `ApplyRuntimeCallOptions`, which compared every call's target with Mario Kart's `ScnRenderer::createPath` (0x8023BD38, not a function in NSMBW). The shard emitter no longer emits that call in `MKW_STATIC_TRANSLATED_CALL`; shards re-emitted for PAL and USA, emitter tests pass (4/4), both dev builds rebuilt.
- Measured the three Advanced switches the developer saw no difference from (USA portable build, 4K, 180 fps; its Config.toml restored afterwards).

**What broke**
- Nothing. The Bloom row had already been invisible since 2026-11-07: "Aspect ratio" made Graphics 6 rows, and the menu draws 5.

**What I learned**
- *Copy filter* (on = the Wii's display-copy deflicker, a vertical blur meant for CRTs; off by default): two captures of the same paused frame (F10 open over the title, which freezes the scene) differ in 32% of pixels, but only 1.1% by more than 16 levels; the "on" frame is slightly softer vertically (visible on the flowers when zoomed). Real, and small at 4K, which matches not noticing it.
- *Audio mixing thread* (moves the AX voice mixing off the game thread): two alternating runs each (70 s self-test, title to map to level) gave the game thread 70.6% / 72.7% spare with it on and 74.0% / 69.7% with it off. The audio work left on the game thread drops from ~74 to ~60 ms per 2 s with it on, about 0.7% of the game thread, smaller than the run-to-run spread. No sound difference by design. On this PC it has no measurable effect.
- *Skip draws while compiling*: only acts while a shader is compiling for the first time (aurora `pipeline_cache.cpp`: a draw whose pipeline isn't built yet is skipped instead of waiting). With the seeded pipeline cache prewarmed at boot there is usually nothing compiling, so nothing changes. The 2026-10-16 cold-cache runs still showed 0.5 s stalls with it on, so even its intended case is unproven. Not measured today.

**What's next**
- Developer decision on the three switches (keep, relabel, or hide from the menu with their defaults kept).

## 2026-11-18 — Two Advanced switches hidden

**What I did**
- Removed "Skip draws while compiling" and "Audio mixing thread" from F10's Advanced tab (developer's decision after the audit above). Their settings are unchanged: both default on, both still read from Config.toml (`[video] skip_unready_pipelines`, `[audio] mix_worker`) and both stay in the Shift+F10 developer bar, so a player with an old config keeps whatever they set. Advanced now has Power-up freeze, Show FPS and Copy filter.
- README's feature line for Advanced updated.

**What broke**
- Nothing.

**What I learned**
- Nothing new; the reasons are the measurements in the previous entry.

**What's next**
- Commit with the rest of today's work after the developer's play test of the power-up freeze.

## 2026-11-19 — Developer report: death freeze, Add/Drop sends you to World 1, soft coins at 4K

**What I did**
- **Death freeze:** "Power-up freeze" off now also skips the freeze when a player dies while others are still alive. `nsmbw_death_freeze.cpp` is a structural copy of `dAcPy_c::stopOtherDownDemo` (0x8013DA30) that skips its `daPlBase_c::stopOther` call (0x8004E050) when the option is off. The last player's death (`m_7c` set by `initPlayerDownCommon` when `daPyMng_c::mNum` reaches 0) sets the stop request itself and ends the level; left alone. Built, **not run**: it needs a 2+ player death, which is hard to script; the developer will test.
- **Add/Drop -> World 1:** reproduced with a script (Select World to World 5 through `NSMBW_AUTO_PRESS_MAP_MINUS_TICK` + `NSMBW_TEST_INPUT`, then `NSMBW_DEBUG_P1_CHARACTER=1@2400`, which now takes a delay in map frames). The reload's parameter builder 0x80102B50 packs world = `dInfo_c`+0x3C, sub-map = +0x40, mode 5; those were 0/0 while `dScWMap_c::m_WorldNo` was 4, so it reloaded World 1. They hold the world of the last file load / course entry, not where the map is. Fix: copy `m_WorldNo`/`m_SceneNo` (0x8042A52D/E) into them just before the reload. After: the map reloads in World 5 with Luigi on Mario's node.
- **Soft coins at 4K:** the 2160p preset is 4.09x, so tile copies are 131x131, and since e9039fb a non-whole copy drops the tile atlas (0 `build atlas` lines in the log), leaving coins and ? blocks drawn from the 32x32 RAM write-back. Now such a copy is resampled on the GPU to the nearest whole scale (128) and the atlas uses it. Tile-slot dumps show 128x128 coins.
- The menu showing "Power-up freeze: On" after reopening: the developer said it was fixed before I found a cause; nothing changed for it.

**What broke**
- My first look at the coins blamed nothing (the screenshot looked fine at a glance); a 3x crop at native pixels showed the stair-steps, and the copy log's `gpu=131x131` gave the cause.

**What I learned**
- A *structural copy* override is a C++ copy of a function's translated body with one line changed, so every other store the original makes still happens (see the CLAUDE.md debugging notes).
- Non-whole render scales reach code that assumed whole ones: anything that divides a copy's size by its source size has to handle the remainder.

**What's next**
- Developer: test the death freeze with 2 players. Not checked: Add/Drop reload from a node other than a world's start, and from sub-maps; coins at full window size on screen.
- Still open from this report: ultrawide stretch on Select World, the character select and items screen models; geometry cut off on the World 3 map and the 3-2 pipe area; the World 4 Big Bertha camera jumping (likely the camera clamp at 0x8007A860..0x8007A8D4 when the zone is narrower than the 21:9 view: left limit > right limit).

## 2026-11-19 — 21:9: menu models, narrow-zone camera and edges; test warps

**What I did**
- **Menu 3D models at 21:9** (Select World islands, character select, items): they use a 16:9 orthographic camera (853x456) that the world-map perspective fix didn't reach. `AuroraSetModelOrthoXScale` narrows each model around its own origin while that camera is current. Verified on Select World.
- **Narrow zones** (World 3-3's pipe room, 576 units wide; the developer first called it 3-2): the camera sat at the room's right limit and the room's wall stopped with bare background on one side. Now `dBg_c::getLeftLimit` / `getRightLimit` are wrapped so the limits centre any zone narrower than the view (every camera mode then centres), and aurora scissors the level's tile draws to the zone so both sides show the level's own background. Verified in that room with 2 players; 1-1 unchanged.
- **Big Bertha camera jump** (World 4): `nsmbw_wide_camera.cpp` centres when 0x8007A6C0's clamp range is empty. The limits wrapper above should cover it too. Not played.
- **Test tools to reach a room by script:** `NSMBW_DEBUG_WARP`, `NSMBW_DEBUG_GOTO` (scene change the way a pipe does), `NSMBW_DEBUG_SWAP_AREAS`; 2-player setup through `NSMBW_TEST_INPUT` (CLAUDE.md).
- Also today (earlier entries in issues.md): death freeze follows "Power-up freeze", Add/Drop reload keeps the world, coins sharp at the 2160p scale.

**What broke**
- Several dead ends on the narrow-zone look, each tried and shown to the developer: repeat the edge column (stripes), mirror (copied the room's pipe), fill from the wall's own tiles (seams), black bars (wanted the background), a fade into the background (worked, but the clean edge was preferred; kept off in aurora).
- My first look at "3-2" was the wrong level (a World 3 map ambush room); the room came from the developer's correction to 3-3.
- Two aurora traps: the runtime's raw FIFO draws skip `handle_draw`, and the pipeline config is cached across draws (a texture change alone doesn't rebuild it), so per-draw decisions have to be made before the pipeline lookup.

**What I learned**
- A *scissor* is a rectangle the GPU won't draw outside; changing it per draw lets one class of draws (the tiles) be cut to the zone while others (background, HUD) draw full width.
- The level tile drawer draws from the zone's own tile buffer and wraps past its ends; the level files have almost nothing past a zone's edges.

**What's next**
- Developer: play the Bertha arena at 21:9, a 2-player death with "Power-up freeze" off, and a few other rooms narrower than 21:9.

## 2026-11-21 — World 2 sandfall black (palette objects); World 4 clouds investigated

**What I did**
- Reproduced both reports in the portable test copy (`build_nsmbw/portable_p1`) with the developer's completed save copied in (the old test save stopped at a "Save?" prompt after `NSMBW_DEBUG_MAP_WORLD`). World 2 scrolls vertically: walking up (`NSMBW_TEST_INPUT` screen-up pulses) then free-look reached the developer's view.
- **World 2 sandfall:** found the material in the disc files first (`mtSandTide`, CI8 `W2SandFall` mixed with `W2SandTide` by vertex alpha), then bisected with `NSMBW_DEBUG_TEXWHITE=256x128:9` (bands gone, so the palette texture is the black input). Logs showed the texture converted with the ground's 32-entry palette every frame, and the game never loading the sandfall's own palette. The translated NW4R palette loader (0x8024BAD0) explains it: it skips `GXLoadTlut` when a material's `GXTlutObj` bytes equal the ones last loaded, and our native `GXInitTlutObj` left them zero. It now writes them the way the game's 0x801C7660 does. Developer confirmed fixed.
- **World 4 clouds:** not a runtime bug. The opaque backdrop (`mtCloudB`, one continuous sheet) shows the colour of its texture even where alpha is 0, and the HD pack's replacement (`SMN/World/Clouds/tex1_256x80_5040f01a9e7ecc48_6.dds`) has blocky colour there. With texture replacement off the same view matches the developer's reference. Ruled out first: the indirect ripple, the blended layer (`mtCloudA`), vertex colours, the texture decode (`NSMBW_DEBUG_SKIP_DRAWS`, `NSMBW_DEBUG_TEXWHITE`).

**What broke**
- My first theory for World 2 (a copied palette object with zero bytes) was wrong in its route but right in its cause: the object was never copied; NW4R *compared* its bytes.
- I spent several W4 runs on the runtime before checking the HD pack: every test copy links the same pack folder. Check `texture_replacements = false` first when a texture looks wrong.
- Several logging runs missed the cloud draws: a frame on the W4 map has thousands of draws, and NW4R skips reloading an identical texture object, so the bind-armed log never saw `mtCloudA`. `NSMBW_LOG_DRAW_TEXGEN_TEX=256x80` (new) filters by texture size instead.

**What I learned**
- A palette (TLUT, "texture look-up table") texture stores an index per pixel; the palette turns indices into colours. A palette with too few entries makes every larger index transparent black in aurora.
- Bug class 3 can also bite through a *cache*: game code that compares an object's bytes to decide whether to reload it treats all unwritten objects as the same object.
- After any change that stops an inlined SDK copy (like 2026-11-05), the native version must mirror every store the guest version made, not only those another SDK function reads.

**What's next**
- World 4 clouds: done. The developer chose to drop that pack file for everyone: aurora's replacement index now skips it by name (`kIgnoredReplacements`), verified with the pack on. A repaired HD version could replace it later.
- Other `GXInitTlutObj` callers re-translated on 2026-11-05 (0x801826E0, 0x80245C80, 0x8029C960, 0x802B4D80) also get real bytes now; nothing else seen to change, not checked beyond the W2 map.

## 2026-11-22 — 21:9: camera zoom for zones narrower than the view (prototype)

**What I did**
- Surveyed the narrow zones again (2026-11-21, docs/futureplans.md 1 item 9): 152 zones, 114 distinct tile layouts. Widening them by hand is about 50-100 h; the developer chose to zoom the camera in for now and widen rooms later.
- Built `projects/nsmbw/native/nsmbw_narrow_zone_zoom.cpp`, an override of 0x80078EB0. That function returns the camera's zoom factor Z (from the zone's zoom type and ID); every user of it sets the visible size to base size × Z. After the original body, if base width × Z is wider than the current zone, Z becomes zone width / base width, so the view exactly fills the zone. It has 7 callers and is not a leaf, so the translator never inlines it and this one override sees every use. It applies only when the base width is above 16:9's 408.7.
- The zone width comes from the course data: `dScStage_c::mCurrFile` / `mCurrAreaNo` (+0x120E / +0x120F) → `dCd_c` file → `sAreaData` with that ID. dBg_c's zone limits (+0x90030 / +0x90034) can't be used, because they still read 0.0 when the zone-entry code (0x801549E0) asks for the zoom.
- Settings: `NSMBW_NARROW_ZONE_ZOOM=0` turns it off, `=<factor>` caps the zoom-in (default: no cap). `NSMBW_LOG_NARROW_ZONE_ZOOM=1` logs each change with both widths and the caller.
- Tested in a new portable copy (`build_nsmbw/portable_zoom`, `NSMBW_ASPECT=21:9`, `NSMBW_DEBUG_WARP` + `NSMBW_DEBUG_GOTO`):
  - **1-1 bonus room** (area 2 zone 1, 512 × 272): zoom 1.2143 → 0.9545 (×1.272). Visible area x 992-1504, exactly the room. The room fills the screen with its walls at both sides. Lost: the rock ceiling above the brick rows (visible y 266-480 of the room's 208-480, 58 units ≈ 3.6 tiles). The floor, Mario, all coins and the bricks stay visible.
  - **3-3 pipe room** (area 3 zone 2, 576 × 304): zoom 1.3571 → 1.0738 (×1.264). Fills the width. Lost: the row of icicles along the ceiling, and the top coin rows now sit at the frame edge under the HUD score.
  - **16:9**, same bonus room: no zoom log lines. View 496.3 × 272, unchanged (the room's full height).
  - Screenshots: `build_nsmbw/shots/zoom11_*.png`, `zoom11off_0.png`, `zoom33_1.png`, `zoom33off_0.png`, `zoom169_0.png`.

**What broke**
- The camera scrolls up in a fixed room when Mario climbs: confirmed by the developer playing it (2026-11-22), so the lost ceiling can still be seen by jumping. My scripted jumps had not shown it: the visible y stayed at 266 for 286 samples with Mario on the floor in every screenshot.
- My first two jump scripts never ran: `NSMBW_TEST_INPUT` counts a new visit only when the scene *profile* changes. A pipe-style `NSMBW_DEBUG_GOTO` is stage → stage, so the room after it is still the same visit, with frames counted from the course start.

**What I learned**
- The 16:9 view at zoom setting 4 is 496.3 units wide (Z = 1.2143), not the survey's estimate of 480. The narrow-zone survey's per-zoom widths are therefore a few percent low, and the zoom these rooms need is about 1.27×, not 1.23×.
- A "zoom factor" here multiplies the visible size: bigger Z shows more. Zooming in means making Z smaller.

**What's next**
- Developer: judge the look in a few rooms (1-1 bonus room, 3-3 pipe room, a tall shaft such as 3-5), and decide between full zoom and a capped zoom with background at the sides (`NSMBW_NARROW_ZONE_ZOOM=1.1`).
- Still untested: walking between two zones without a pipe (3-5's two shafts), multiplayer, and the Big Bertha arena.

## 2026-11-22 — 0.3.0 release candidate: four DLLs rebuilt, shader seed expanded, package tested

**What I did**
- Merged the pipeline caches from the developer's play sessions (`build_nsmbw\nsmbw_data` and its portable copies, `build_nsmbw-E1`, `build_compat`) into `projects/nsmbw/assets/pipeline/initial_pipeline_cache.db`: 1532 -> 1957 recipes (all config version 19, none dropped). `build_nsmbw\nsmbw_data`'s cache already held every row of the others.
- Checked VA wrapping (`va_codemod.py --check`, `--shared --check`: 0 files), re-ran `gen_version_tables.py E1`, regenerated both shard manifests, and rebuilt `build_release`, `build_release-E1`, `build_release_compat`, `build_release_compat-E1` (all within 4 minutes of each other).
- `package_nsmbw.ps1`: 32 files, 255 MB, no warnings.
- Tested the zip extracted to `C:\Users\ryanl\nsmbw_reltest\` (outside the repo, so the `runtime/assets` fallback could not hide a missing file), each copy portable, with the setup scripted from the developer's `.rvz` images (`NSMBW_SETUP_IMAGE`):
  - PAL: DolphinTool extraction, `[launcher] disc: Europe (PAL), revision 1`, seed merged (1957 rows, 0 skipped, prewarm 20.3 s), fresh save -> opening movie -> W1 map -> 1-1 on screen.
  - USA: same, to 1-1 (screenshot).
  - PAL and USA with `MKW_FORCE_UNSUPPORTED_CPU=1`: the process's loaded modules show `NSMBWCompiled-P1-compat.dll` / `NSMBWCompiled-E1-compat.dll`; both reached 1-1.

**What broke**
- The USA run sat on the World 1 map of its fresh save for about 5 minutes until the developer pressed confirm by hand. Not a game fault: the self-test presses 2 only twice on the map (ticks 3780 and 3900) and then stops. The compat runs added `NSMBW_TEST_INPUT=3.1@200+3000=100/60:8` and needed no help.

**What I learned**
- In `NSMBW_TEST_INPUT` the bits are Wii Remote buttons as held sideways: 2 (jump / confirm) is 0x100, and 0x1 is d-pad left, not a confirm.
- The launcher does not log which game DLL it loaded; the process's module list is the evidence.

**What's next**
- Developer playtest of the package (same day), all confirmed: the 21:9 zoom (full zoom kept; 3-5 between zones, multiplayer, Big Bertha, USA), power-up freeze (pickups, damage, mini mushroom, death), character select (title and map Add/Drop, real controllers), 180 FPS and Match display, save-backup rotation (10 kept), USA past World 1, shader stutter in later worlds, the World 2 sandfall / World 4 clouds / W1 map edge fixes, and the setup window by hand. Not confirmed: tilt direction on a tilting platform, and the sky above water against hardware (both stay in docs/issues.md's open list).
- README: Known issues gained the narrow-room zoom line; the USA line no longer says "tested through World 1". Release notes drafted in `dist/RELEASE_NOTES-v0.3.0.md` (not in the repo).
- Still open for the release: the `PLAYING.txt` Config.toml items, then the `v0.3.0` tag.

## 2026-11-22 — Native Linux launcher and AppImage

**What I did**

Contributed by RivierGrullon in PR ral1009/NSMBWiicompiled#7; the Linux testing below is theirs (Bazzite on a desktop and a Lenovo Legion Go). The developer has not run Linux. On Windows the PR was built separately (2026-11-23, portable copy) and still reached title, map and 1-1.

Built USA rev 1 with Clang 18 on Ubuntu 24.04. Imported a WBFS through the
packaged file picker and ran the AppImage on Bazzite with Vulkan. The title,
World 1 map and level 1-1 all rendered. Holding Shift reopened setup.
ISO and RVZ copies of the same disc produced the same main.dol.

**What broke**

A clean translation stopped at character selection with a missing call to
`0x80773220`. The card setter and the world map camera call at `0x809079B0`
both come from handwritten C++ and needed entries in the function map.

**What I learned**

Raising the main thread's stack limit only fixed part of the problem. libco
allocates each guest fiber separately. A 129-frame test reproduced the crash
with the old 64 KiB stack and passed with 16 MiB. NSMBW also needs to install
the page-fault handler itself because it has a separate entry point from MKW.

**What's next**

Test the PAL and x86-64-v2 game libraries on Linux and try the AppImage on
Steam Deck.

## 2026-11-23 — GitHub issue #10: setup deleted a disc image kept inside `disc\`

**What I did**
- Read the report (v0.3.0): the tester put `DISC.rvz` in `<game folder>\disc\`, chose "Disc image...", saw "Could not move the extracted disc into the game folder", and the image was gone.
- Read `ExtractDiscImage` in `nsmbw_launcher_setup.cpp`. After extracting into `disc_extracting\`, it ran `fs::remove_all(disc)` to clear any earlier extraction, then renamed the new one into place. The code assumed `disc\` holds only the launcher's own extraction.
- Reproduced in a portable copy (PAL `.rvz` at `disc
smbw.rvz`, `NSMBW_SETUP_IMAGE` pointing at it): the old build deleted the image; the new build kept it, extracted `sys` and `files` beside it, and the launcher accepted the disc and started the game.
- Fix: stop wiping or replacing `disc\`. Its entries are removed one at a time, skipping the picked image (compared with `fs::equivalent`/canonical path), a failed removal aborts with a message saying the image was untouched, and the extracted entries are then moved in.

**What broke**
- The reporter's "Could not move" error did not reproduce (the rename succeeded here), so that half of the report is unexplained. Likely, not proven: an Explorer window or antivirus holding the emptied directory so it could not be removed or replaced. The new code never removes the directory, so it avoids that case, but that was not tested.

**What I learned**
- A function that "owns" a folder must not delete it wholesale when the user can point it at a file inside that folder. `remove_all` also fails quietly unless its `error_code` is checked.
- Why it was not seen before: the developer's images are outside the game folder and the private package skips the picker.

**What's next**
- Reply on issue #10 (image is not recoverable; re-copy it and keep it outside `disc\`), then close it once released. README Known issues and `PLAYING.txt` (whose "extracted into a disc folder" wording is the likely reason the tester put the image there) now warn about v0.3.0 and earlier. Entry in docs/issues.md.

## 2026-11-25 — PR 11: choose the game language (tested and merged)

**What I did**
- Built and tested ElAmine01's draft PR ral1009/NSMBWiicompiled#11, written without a toolchain. It binds `SCGetLanguage` (0x801DD460), which always returned its English fallback because the runtime has no SYSCONF, to a `[game] language` setting limited to the language folders on the extracted disc, with an F10 > Advanced row.
- Checked its claims against the translated body (`func_801DD460.cpp`: IPL.LNG item 11 lookup, English fallback, not a leaf so no inlining) and the USA mapping (0x801DD320, same body).
- Ran the PR's checklist in portable copies: PAL map in French/German/Italian, Spanish title, French pause menu, Spanish course clear (via `NSMBW_DEBUG_GOTO=1:5` near the 1-1 goal), French and Spanish game over (new `NSMBW_DEBUG_P1_LIVES=1`), unknown and missing-on-disc languages, the F10 row through a restart, and the USA build in French and Spanish. File opens were confirmed with NTFS last-access times, since the DVD layer does not log them.
- Fixed two bugs in it: `auto` used the regional format instead of the display language; and the F10 row showed the `NSMBW_LANGUAGE` override, so presses were saved but the row did not move (the developer's report).

**What broke**
- A test disc made of directory junctions hung at the strap screen in every language; a real copy (342 MB) worked. Not investigated: a test-setup problem, not a game one.
- Synthetic Right presses with scan code 0 were ignored by the options menu: it reads SDL scancodes, which come from the scan code field. Pass the real one (0x4D for Right).

**What I learned**
- The language-specific files are only the fonts, `Message.arc`, `staffroll.bin` and the `corseClear` / `gameOver` / `wiiStrap` layouts. The French, German and Italian game-over layouts are the English one renamed, so "GAME OVER!" in English is correct there.
- A setting with a test override needs two readers: what the run uses (override first) and what the menu edits (saved value only).

**What's next**
- Unchecked: `auto` on a non-English Windows, the staff roll, and the USA pause / course-clear / game-over screens. Thank the contributor and close the PR as merged by hand (their fork is gone, so the branch could not be updated).

## 2026-11-26 — 0.3.1 scope; a broken Config.toml now says so

**What I did**
- Listed what changed since v0.3.0 (the tag is `c59d260`; the release zip was built from `8e0dab2`, only docs between): the issue #10 setup fix, the language option (PR 11), and the native Linux launcher (PR 7, Rivier Grullon). Decided 0.3.1 ships Windows only; the AppImage waits until there is a Linux build machine (WSL2 was considered: about 10-12 GB, and its Vulkan path is uncertain), and Linux players use Proton in the meantime.
- Fixed the first item on the 0.3.1 list: a Config.toml with a TOML syntax error was ignored with no message. The launcher now reads the file before anything else does and, if it does not parse, shows the parser's error with Yes (keep it as `Config.toml.bad`, start with defaults) or No (quit). Entry in docs/issues.md.
- Tested in a portable copy with `dvd_root = "C:\Games\NSMBW"`: No, Yes and a valid file all behaved as intended (details in the issues entry).

**What broke**
- My first test sent its "y" keypress and screenshot to whatever window was in front (the developer's Claude window), not the game's dialog. Answering a dialog by key press needs the dialog in front, which a test from another app can't guarantee. Fix: find the process's dialog window (`#32770`), read its text and image from that window (`GetDlgItemText`, `PrintWindow`) and post the button's command to it, which never touches the foreground.
- PowerShell variable names are case-insensitive: `$p` (the process) overwrote `$P` (the folder path) in the same script.

**What I learned**
- The open item about the template's `nand_root` example was a Mario Kart leftover: NSMBW's template only has `dvd_root`, in single quotes, where a backslash is literal. (TOML: in a "double-quoted" string `\` starts an escape such as `\n`; in a 'single-quoted' one it is just a character.)
- The runtime's config is a static inside a header, so the launcher exe and the game DLL each keep their own copy; anything that repairs the file has to happen before either reads it.

**What's next**
- Rest of 0.3.1: port the `crorc` fix from upstream WiiCompiled #420, the developer's test pass (language `auto`, USA screens, issue #10, the release package, a PAL regression run), release notes.
- The Linux launcher has no equivalent check.

## 2026-11-29 — Four reports: 2-2 sky exit (issue 13), 2-2 crash at 21:9, F10 language, quitting from the title

**What I did**
- **Issue 13, 2-2 sky area kills you on the way down.** Reproduced at 16:9 only at the right end of the sky zone. The zone's exits are sprite 179 (`AC_NEXTGOTO_BLOCK`) triggers at y 1360, just below the zone; only 3 of 9 were ever created. The actor spawner's scroll check needs the camera's bottom tile row to reach the triggers' top row, 85. The camera's y was −1055.999878, one float step off −1056, so the row came out 84. That value came from the per-frame camera's structural copy (`nsmbw_wide_camera.cpp`), whose single-precision rounding casts the compiler had dropped: `projects/nsmbw/native/` was built with `-ffast-math`. Fix: give `nsmbw_native` the translated shards' strict FP options. Now −1056.0, 8 triggers, and falls at 16:9 and 21:9 take the exit.
- **2-2 at 21:9 crash.** `EGG::TextureBuffer`'s pool (2.6 MB, 128 objects, set at boot) is sized for the 16:9 canvas. At 21:9 screen-sized buffers didn't fit, the allocator leaked an object each time, and after 128 the next request called address 0. Fix: a structural copy of `TextureBuffer::initialize` scales the pool by the canvas width factor. 2-2 now runs at 21:9, but its background still shows a column 16:9 doesn't (open).
- **F10 stays English.** Added a translation table (`nsmbw_menu_text.cpp`: German, French, Spanish, Italian, drafted by me) and wrapped every string our menus show. The menu now loads the running language's fonts, because each language's fonts carry only its own accents. A missing accent draws as the plain letter. `check_menu_text_glyphs.py` lists where that happens; I reworded five strings it flagged.
- **Quit from the title (discussion 12).** + on the title shows "Press (+) to quit" for 4 s, like the cutscene skip; a second + exits through the window-close path (`nsmbw_title_quit.cpp`).
- Test tools: `NSMBW_DEBUG_P1_POS` (move player 1 to a course position, holding it while the camera catches up) and `NSMBW_LOG_CAMERA_Y` (exact camera y and its inputs); `NSMBW_AUTO_QUIT_TEST` / `NSMBW_LOG_TITLE_QUIT`.

**What broke**
- Sending "right" as WPAD bit 0x2 in `NSMBW_TEST_INPUT` grabbed the vine: with the remote held sideways, 0x2 is screen-up and 0x4 is screen-right (0x1 down, 0x8 left).
- A one-shot teleport of the player past the screen edge snaps back: the game clamps the player to the camera every frame. The tool now holds the position for 300 ticks; a read-back check failed because the tick hook can run twice in one game frame and saw its own write.
- My first theory for issue 13 (the camera drifting up while my tool held Mario mid-air) was a side effect of the tool; the wrong value was there from the zone's first frame.

**What I learned**
- A "ulp" (unit in the last place) is the gap between neighbouring floats; near 1056 it is about 0.00012. Game code that truncates floats to whole numbers or tiles can turn a one-ulp error into a whole tile.
- `-ffast-math` lets the compiler skip a `float` cast, and those casts are where the translation reproduces the PPC's single-precision rounding. Any structural copy has to build with the same FP options as the translated code.
- Each NSMBW language folder has its own fonts with only that language's accents, and the Mario font has fewer than the message font.

**What's next**
- The developer: review the translations, try the bindings screen in another language, and play 2-2's sky exit by hand.

**Later the same day: the 2-2 background at 21:9**
- At 21:9 two rectangles stayed fixed on screen while the level scrolled: a blurred panel and a band. Something fixed in screen space pointed to a screen-capture effect. `NSMBW_LOG_TEXFMT` showed the chain (capture the frame, blur passes in the frame buffer's corner, copy back, restore the corner). `NSMBW_LOG_DRAW_TEXGEN_TEX=420x228` showed the passes' viewport: the game sets a canvas-wide viewport with its origin at the corner, and aurora's 21:9 squeeze, meant for the full-frame view, had squeezed it too (`(220,108)` -> `(168,108)`). Fix: squeeze only viewports that start at the frame's left edge. 2-2 now matches 16:9; 1-1 and the World 1 map unchanged. A copy-source squeeze I tried first made no visible difference, alone or with the fix, and was removed.
- Learned: a "corner viewport" is a GameCube/Wii trick for rendering into a scratch area of the one frame buffer. The viewport keeps the full canvas size but moves its origin, and the scissor keeps the draws inside the scratch area.

**Later the same day: F10 "Advanced" is now "System", with Quit game**
- Developer request. The tab is renamed (de/es/it "System"/"Sistema", fr "Système") and gets a fifth and last row, "Quit game" (`nsmbw_options_menu.cpp`, new row kind `Action`). The first Select turns its button into "Confirm" and the note into "Select again to quit"; a second Select exits through `ExitForAuroraWindowClose`, the window-close path, after the button's press animation. Moving off the row, changing tab or closing the menu disarms it. Its note says progress since the last save is lost, since nothing is saved on the way out.
- Test hook `NSMBW_OPTIONS_MENU_TEST_SELECT=<t>[,<t>...]`: Select presses while a scripted `NSMBW_OPTIONS_MENU_TEST` menu is open.
- Verified (portable PAL copy, world map): English and German screenshots of the tab, the German one armed ("Bestätigen", "Zum Beenden erneut wählen"); two scripted Selects log `quit: System tab` then `window closed - exiting`. The developer tried it too. Glyph check clean.
- Looked into a title-screen biome option; built below.

**Later the same day: title-screen biomes (F10 > System > Title screen)**
- Developer request: the title's flat grass level in other worlds' looks, or a random one. Options Grass (the disc's own), Desert, Snow, Beach, Forest, Mountain, Sky, Lava, Underground, Underwater, Random (the default, at the developer's request); saved as `[game] title_biome`.
- How: `dScRestartCrsin_c::startTitle` (0x801018E0) always loads `/Stage/01-40.arc`: one area, no sprites, a 73-object layer on tileset slot 1 (`Pa1_nohara`). At DVDInit, `nsmbw_layout_patch.cpp` builds one copy per biome from the player's disc. Each copy takes tileset slots 0-1 and the background file numbers (blocks 4/5, +10..+15) from that world's first course (02-01 ... 08-01). It keeps the ground, objects 0 (top) and 1 (fill), which are the same in every outdoor slot-1 tileset (the most used objects in each world's courses). It drops the grass tufts and flowers (41-51). All copies are padded to one size (1276 bytes), because the file table fixes a file's size at boot. A structural copy of `startTitle` (`nsmbw_title_start.cpp`, EDIT line on the title path only, not the idle demo) calls `NsmbwTitleBiomePick`. That points the title's path at the chosen copy (`RuntimeDvd::RetargetFile`, new in `dvd.cpp`: same size only; reads open the host file each time, so the next read sees it). Random never repeats the previous biome.
- Decorations (developer's follow-up): for each world, I listed the small slot-1 objects that sit on top of a wide ground object in that world's courses. The title gets those at the grass tufts' columns. Forest flowers (41-43), sky grass and flowers (31-41) and snow mounds (27) work. The desert, beach, mountain and lava candidates were solid terrain: sandstone blocks, sand ramps, rock blocks and stone pillars. The title's runners piled up behind them, so those four have bare ground. Snow's 2x2 object 21 is a snow-capped brick block; dropped.
- The System tab now has six rows, 25 apart instead of 30 (`kRowY6`; other tabs unchanged).
- Verified (portable PAL copy, `NSMBW_TITLE_BIOME`): screenshots of all eight biomes. Each shows the world's ground and background, with the four runners on it. Random over about two minutes picked desert, lava, then sky, one pick per title load and none for the idle demo. No `missing_target` or faults. Six-row System tab screenshot. Glyph check clean (French "Écran titre" draws as "Ecran": the French font has no É).
- Lava, after the developer's feedback ("not enough red", "a tad bland", then "make the meteors spawn in places that guarantee no contact"):
  - **Background:** I compared 8-3 (lavafall cave, background 0x0D02, the reddest), 8-6 and 8-22 by screenshot (`NSMBW_DEBUG_TITLE_SOURCE=lava=<course>`). The developer kept 8-1's volcano, where the rocks come from, with the embers and red lighting added.
  - **Lighting:** every biome now copies its zone lighting (block 9, +8) from the source course, so the runners are lit as in that world. World 8's is 0x12.
  - **Sprites:** new blocks 7/8 added to the course, holding four of 8-1's `OBJ_SPARKS` (sprite 358, embers). I identified the sprites through `dActorData_c::l_actor_data_tbl` (0x8030A340, 40 bytes each, profile first).
  - **Rocks (tried, then removed at the developer's call):** 8-1's `KAZAN_MGR` (sprite 293) throws `KAZAN_ROCK`s, created by 0x8081DB60 (d_basesNP) at screen left + fraction × screen width, from fixed pattern tables (0x80937D18, 0x80937E80). They hit the runners, and the blue Toad vanished in two runs.
    - A structural copy of that spawner moved where rocks start on the title. Measured with a per-tick tracker: a rock has no sideways speed. It falls from y -256 to -436 at one of several speeds, while the camera scrolls right with the runners. So on screen it slides left by 0.44-0.66 of the screen width before landing, and by 0.275-0.418 once low enough to touch a runner.
    - Outer bands put them on the runners anyway (right-side rocks slid into the middle). A left band kept them clear but landed them off-screen, all in one place ("boring").
    - A two-band placement worked out from the measurements was built but not tested. The developer dropped the rocks instead; the override, its tracker and the sprite are removed.
  - The developer chose 8-1's volcano over 8-3's cave.
- Underground and Underwater biomes (developer request, same day). The generator now takes an area number per biome.
  - **Underground:** 1-2 area 2: `Pa0_jyotyu_chika` + `Pa1_chika`, background 0x0302, its zone lighting.
  - **Underwater:** 1-4 area 2: `Pa1_suichu`, background 0x4D02. It adds 1-4's `AC_BG_WATER` (sprite 138, the water, at the zone's top-left with zero parameters, as in 1-4) and nine `OBJ_SEAWEED` (453; parameter byte 5 its size) standing on the ground. No fish: they hurt players. The runners walk along the bottom.
  - **Verified:** screenshots of lava without rocks, underground, and underwater. Each logs its biome, with no faults. Underwater went from the title to the opening movie (profile 8) about 17 s in and back to the title, which is the title's normal idle cycle.
  - **Underwater's first frames:** the developer then saw a stale, magnified tile picture for about half a second before the water settled. The cause, the ruled-out alternatives and the fix are in docs/issues.md (2026-11-29, "Underwater title"). In short: the water's first frames read its screen capture before it is filled. In 1-4 those frames are under the course-in screen; on the title the wipe shows them. The underwater title is now held black for 0.75 s and then faded in.
- Not checked: 21:9 (the title ground's edge fix with other tilesets), USA, the HD pack's tiles in other biomes, choosing the row by hand.

## 2026-11-29 — 0.3.1 builds and package

**What I did**
- Ported the `crorc` fix from upstream WiiCompiled #420 (`630ce58`). `PpcCrLogicalResident` case 6, which is `crorc` in the translator's numbering (`PpcLifter.cs`), computed `~a | b`; `crorc` is `a | ~b`. Nothing in NSMBW is known to use it.
- Version 0.3.1 in the exe's version resource and the package name (`447c527`).
- Regenerated the USA tables (`gen_version_tables.py E1`) and the USA shard list. The USA native scan now includes `nsmbw_texture_buffer_pool.cpp` and `nsmbw_title_start.cpp`. The function map had no changes since the USA translation, so no re-translation was needed.
- Built all six configurations from the committed `447c527`, with a clean tree: `build_nsmbw`, `build_nsmbw-E1`, `build_release`, `build_release-E1`, `build_release_compat`, `build_release_compat-E1`. No errors; 1.5-2 minutes each.
- Packaged: `dist\NSMBWCompiled-v0.3.1-447c527.zip` (273 MB, 32 files, all four game DLLs, no missing-file warnings).

**What I verified**
- Extracted the zip twice into folders outside the repo, each with `portable.txt` and a copy of a test save. Each was set up with the launcher's scripted setup (`NSMBW_SETUP_FOLDER`): PAL from `NSMBW-Files`, USA from `C:\Emulation\roms\wii\DATA`. In both, the launcher wrote `dvd_root` and picked the matching DLL. The self-test reached the title (random biome: sky / underwater), the map and 1-1, with no `missing_target` or faults (screenshots).
- The first PAL run stopped on the map: that save shows a prompt that the self-test's two map presses don't clear (the known case in CLAUDE.md). With `NSMBW_TEST_INPUT=3.1@200+3000=100/60:8` it entered 1-1.
- This is the first USA run with the 11-29 changes (release build).

**What's next**
- The compat DLLs were packaged but not run (they load only on a CPU without AVX2, or with `MKW_FORCE_UNSUPPORTED_CPU=1`).
- The developer's own play pass (several PAL worlds, 21:9, + to quit and Quit game by hand), then release notes.

## 2026-11-29 — Auto-update, steps (a) and (b): one version number, and a check that only logs

**What I did**
- Planned auto-update from GitHub releases (docs/futureplans.md section 7e): the launcher asks GitHub for the newest release, offers it, downloads the zip, swaps the program files and restarts. Program files only: saves and settings live outside the zip's files (`%LOCALAPPDATA%\WiiCompiled`, or `UserData\`, `nsmbw_data\`, `disc\`), so "replace only what is in the zip" leaves them alone.
- (a) The version is now set once, `NSMBW_VERSION_DOT` in `runtime/cmake/NsmbwProduct.cmake`. It feeds the exe's version resource, a new `NSMBW_VERSION` define for the launcher, and `package_nsmbw.ps1`, which reads that line instead of keeping its own `$Version` default (`-Version` still overrides it). Before, a release bump had to change two files by hand (`447c527` did both).
- (b) `runtime/src/product/nsmbw_launcher_update.cpp`: on a background thread from the first line of the launcher's `main`, a WinHTTP GET of `https://api.github.com/repos/ral1009/NSMBWiicompiled/releases/latest`. It reads `tag_name`, `body` (the release notes) and the `NSMBWCompiled-v*.zip` asset's URL, size and `sha256:` digest (a fingerprint of the file, so the later download can be checked). The launcher collects it just before `LoadLibrary` (waits at most 1.5 s) and logs one `[updater]` line. Nothing else uses the result yet.
  - WinHTTP is Windows' own HTTP library (`winhttp.dll`), so the package gains no DLL. GitHub needs no login for a public repo (60 requests per hour per IP address) but requires a User-Agent; it sends the generic `NSMBWCompiled-updater`.
  - Versions compare as numbers per field (`0.10.0 > 0.9.9`; a text compare gets that wrong).
  - A small JSON reader is in the same file rather than a new library, for one small document. It rejects nesting deeper than 64 so a bad response can't overflow the stack.
  - Any failure (offline, timeout, rate limit, bad JSON, prerelease) logs and the game starts as before.
  - Skipped in self-test runs and with `NSMBW_NO_UPDATE_CHECK=1`. `NSMBW_UPDATE_URL=<url or local file>` replaces the GitHub address, even in a self-test run; a value not starting with `http` is read as a file (a fake release JSON).

**What broke / what I didn't expect**
- First build: `nsmbw_runtime_common` failed with the file's own `#error "NSMBW_VERSION must be defined"`. That library compiles every `src/product/*.cpp` except a list of launcher files (`NsmbwProduct.cmake`, the `REMOVE_ITEM` list), so a new launcher file has to be added to that list as well as to the launcher's sources. (A second error was `std::ifstream` taking a `std::wstring`: libc++ wants `.c_str()` or a `std::filesystem::path`.)

**What I verified**
- `projects/nsmbw/tools/test_launcher_update.cpp` (build line at its top): 24 of 24 pass. It covers version order, a newer / same / older release, a prerelease, broken, cut-off, array, GitHub's rate-limit error and 1000-deep JSON, a missing file, an unresolvable host (failed in 17 ms with WinHTTP error 12007), escapes and an emoji surrogate pair in the notes, and with `--online` the real API: latest 0.3.1, 286017583 bytes, the same sha256 curl showed.
- Real launches of `build_nsmbw\NSMBWCompiled.exe` (self-test, 15 s each). With `NSMBW_UPDATE_URL` at a fake v0.4.0: `[updater] running 0.3.1, latest release 0.4.0: update available (zip 272.8 MB, sha256 faa54...)`. Without it: `[updater] running 0.3.1, check skipped`, and the game reached the title (`createRoot(profile=0x6)`).
- The exe's version resource still reads 0.3.1. The package script's version lookup finds 0.3.1. A full package was not rebuilt.
- Not tested: a real launch that checks GitHub (only the test program did), or a release build. Release builds have no console, so the `[updater]` line goes nowhere visible; the launcher writes only to stderr.

**What's next**
- (c) the prompt dialog with the notes, and a "skip this version" setting; (d) download and hash check; (e) install with rollback and restart. Plan in docs/futureplans.md 7e.

## 2026-11-29 — Auto-update, step (c): the "new version available" prompt

**What I did**
- `runtime/src/product/nsmbw_launcher_update_prompt.cpp`: when the check finds a newer release, the launcher shows a Windows task dialog (`TaskDialogIndirect`; comctl32 v6, which the launcher's manifest already selects) after setup and before the game DLL loads. It shows the version, the download size, a link to the release page and the release notes. The notes are Markdown, so `#`, `**`, `__` and backticks are removed, "- " becomes a bullet, and they are cut at 1800 characters so the dialog never outgrows the screen. It has three buttons:
  - **Download version X**: opens the release page in the browser and closes the launcher. This is a stand-in until the download and install steps exist, and stays the fallback for a folder the launcher can't write to.
  - **Not now** (the default, so Enter starts the game as before).
  - **Skip this version**: writes `update_skipped_version` to the user-data folder (`%LOCALAPPDATA%\WiiCompiled`, or `UserData\` when portable). The prompt then stays away until a release newer than that one.
- The check now also reads the release's `html_url`. The dialog only ever links to `https://github.com/ral1009/NSMBWiicompiled/releases/...`; any other address in a response is replaced by our latest-release page.
- The prompt lives in its own file so `nsmbw_launcher_update.cpp` still compiles alone for `test_launcher_update.cpp`, without the config headers the skip marker needs.
- Self-test runs never show it. `NSMBW_UPDATE_PROMPT_TEST=<download|later|skip>` shows it anyway and presses that button after 3 s; in that mode the browser is never opened (it logs `would open <url>`).
- `projects/nsmbw/tools/test_update_prompt.ps1`: the four cases below, end to end in a portable copy of `build_nsmbw` (so the real save, config and skip marker are untouched), against generated fake releases. It saves a screenshot of each prompt.

**What broke / what I didn't expect**
- The first end-to-end run reported `check failed: response is not a JSON object`. The fake release had been written with PowerShell 5.1's `Set-Content -Encoding utf8`, which puts a byte-order mark (the 3 bytes EF BB BF that mark a file as UTF-8) in front, and that is not valid JSON. GitHub never sends one, but the reader now skips it rather than depend on how a file was saved. There is a unit test for it.
- My test script's `$P` (folder) and `$p` (process) were the same variable: PowerShell names ignore case. The script now uses `$Port`.

**What I verified**
- `test_launcher_update.cpp`: 27 of 27 (new: byte-order mark, missing `html_url`, a foreign `html_url` replaced).
- `test_update_prompt.ps1`, run twice:
  - Not now: logged `player chose: not now`, and the game reached the title (`createRoot(profile=0x6)`).
  - Skip: `player chose: skip 0.4.0`, marker file contains `0.4.0`, and the game reached the title.
  - Same 0.4.0 again: `0.4.0 was skipped by the player; not asking`, no dialog.
  - A fake 0.5.0 with Download: the dialog came back despite the skipped 0.4.0. It logged `would open https://github.com/ral1009/NSMBWiicompiled/releases/tag/v0.5.0` and the launcher exited without loading the game.
- Screenshot of the prompt: title "Version 0.4.0 is available", "You have version 0.3.1. The download is 273 MB.", the link, the cleaned notes, the three buttons, with "Not now" focused.
- Not tested: clicking the buttons by hand, Escape and the close box (coded as "Not now"), high-DPI scaling of the dialog, a release build, and the real browser opening.

**What's next**
- (d) download with progress and the SHA-256 check; (e) install with rollback and restart. Players on 0.3.1 and older have no updater: the first release that has one must be downloaded by hand, and its release notes should say so.

## 2026-11-29 — Auto-update, step (d): download with progress and a SHA-256 check

**What I did**
- `DownloadUpdate` (`nsmbw_launcher_update.cpp`) downloads the release zip into `update\` next to the exe as `<name>.part`. It computes the SHA-256 while the data arrives, through Windows' own `bcrypt` library, so the 273 MB file is never read twice. It renames the file to `<name>` only when the byte count and the hash both match what the release lists. Any other outcome deletes the part file.
- It refuses:
  - a download address outside `https://github.com/ral1009/NSMBWiicompiled/releases/download/` (a local test server is allowed only while `NSMBW_UPDATE_URL` is set);
  - an asset name containing `/`, `\`, `:` or `..`, since the name becomes a file name;
  - a release without a size or SHA-256;
  - a disk with less than 3x the zip size free (zip + extracted copy + old files kept for rollback in step (e));
  - more bytes than listed.
- The release-check fetch became a streaming GET (`HttpGetStream`) shared by both: the check keeps its 5 s read timeout and the download uses 30 s. WinHTTP follows GitHub's 302 redirect from `github.com/.../releases/download/` to the file host by itself.
- In the prompt, "Download" now opens a progress dialog (task dialog with a progress bar, "14 of 40 MB", Cancel). The download runs on its own thread, and the dialog polls it every ~200 ms.
  - After a verified download (until step (e) exists): a message names the zip and says to extract it over the folder, Explorer opens with it selected, and the launcher exits.
  - Cancel: the game starts.
  - Failure: the error is shown, with Yes to open the release page or No to start the game.
- Test switches: `NSMBW_UPDATE_CANCEL_TEST=<ms>` presses Cancel that long after the progress dialog opens. In test runs (`NSMBW_UPDATE_PROMPT_TEST`) no message box, browser or Explorer opens.
- `projects/nsmbw/tools/update_test_server.py`: a local server (127.0.0.1 only) that serves a file normally, slowly (~4 MB/s), cut off halfway, with 1 MB extra, or answers 404.

**What I verified**
- `test_launcher_update.cpp --server ...` against that server with a 40 MB random file: 10 new cases pass. Unit total: 37 of 37.
  - Good download: zip in place, no `.part` left.
  - Rejected, with nothing left behind: a wrong SHA-256, a cut-off connection ("20971520 of 41943040 bytes"), extra bytes, a 404.
  - Upper-case hash accepted.
  - Cancel stopped in 448 ms with nothing left.
  - Refused: a foreign address, `..\evil.zip`, a release with no SHA-256.
- `test_update_prompt.ps1` (portable copy, server started by the script), all six cases:
  - Not now, Skip and the skipped version behave as in step (c).
  - **download:** progress dialog screenshot at 7 s showed "Downloading version 0.5.0 / 14 of 40 MB" with the bar about a third full; the log says `downloaded and verified ...\update\NSMBWCompiled-v0.5.0-abc1234.zip`, the file is 41943040 bytes, and the launcher exited.
  - **cancel** at 3 s: `download cancelled; starting the game`, title reached, no file left.
  - **fail** (404): `download failed: HTTP 404`, title reached.
- Not tested: a download from the real GitHub (redirect, 273 MB), a slow or dropping real connection, a read-only game folder, the disk-space refusal, the message boxes and Explorer in a non-test run. Cancel and failure leave an empty `update\` folder.

**What's next**
- (e) install: extract the verified zip, swap files with `.old` copies for rollback, restart, and clean up `update\` on the next start.

## 2026-11-29 — Auto-update, step (e): install, rollback, restart, and recovery after a crash

**What I did**
- `runtime/src/product/nsmbw_launcher_update_install.cpp`. After a verified download, "Update to version X" now installs and restarts:
  1. Unpack the zip into `update\new\` with Windows' own `C:\Windows\System32\tar.exe` (by full path, so no other `tar.exe` on PATH is used). It reads zip files, and it refuses entries with `..` or absolute paths. It shows setup's existing "please wait" window (`RunWithWaitWindow`, now shared through `nsmbw_launcher_setup.h`). Our zips hold one folder, `NSMBWCompiled\`.
  2. Write `update\installing.txt`: the version, then every file the zip brings. Paths under `UserData\` or `update\`, and `portable.txt`, are refused (player data).
  3. Per file, rename the current one to `<name>.old`, then move the new one in. Windows won't overwrite or delete a running exe or a loaded DLL, but it does allow renaming one. The launcher itself has `libc++.dll` and `libunwind.dll` from the game folder loaded (`objdump -p` on the exe), so this is the only way those files can be swapped while it runs.
  4. Rename the journal to `installed.txt` and start the new `NSMBWCompiled.exe` (`RestartGame`). The child inherits handles, so a test's redirected log continues. Then exit.
- `FinishPendingUpdate` runs first thing in every launcher start. It deletes a finished install's `.old` files and then `update\`, retrying the old exe for up to 3 s because the old process may still be closing. Leftovers of a cancelled or failed download go too.
- **If a file can't be swapped**, every file done so far is put back from its `.old`. Files new in that version are removed. `update\` is deleted, and the player sees the error and can open the release page or start the game.
- **If the process dies mid-install** (power cut), `installing.txt` is still there at the next start, and that start completes the install. Each file's step only looks at which of new / current / `.old` exist, so it is safe to repeat from wherever it stopped.
- **Loop guard:** `RestartGame` sets `NSMBW_UPDATED_TO=<version>`, and the restarted launcher never offers that version again. Without it, a release whose exe still reports an older `NSMBW_VERSION_DOT` than its tag would ask to update forever.
- The prompt's first button is now "Update to version X: downloads it, installs it and restarts the game. Your saves and settings are kept."
- Test hook `NSMBW_UPDATE_CRASH_TEST=<n>`: ends the process after n files, like a power cut.
- `projects/nsmbw/tools/test_update_install.ps1`: three cases, each in a fresh portable copy, with a fake v0.5.0 package made from the current build. It adds a changed `PLAYING.txt`, a marker file, `licenses\NEW_LICENSE.txt`, `zz_lock.txt` (last in order), and `UserData\evil.txt` + `portable.txt` (must be refused).

**What broke / what I didn't expect**
- The first crash-case run finished the interrupted install correctly, but then logged `cannot delete ...\libc++.dll.old (Windows error 5)` for `libc++.dll.old`, `libunwind.dll.old` and `NSMBWCompiled.exe.old`. That start was still the *old* launcher: it had just renamed its own exe and loaded DLLs away. It would then have loaded the *new* game DLL on top of the old, already-loaded `libc++.dll`, which in a real update could be a mismatched pair. The fix: a start that completes an interrupted install now restarts into the new version, exactly like a normal install, and the new process does the cleanup. (Error 5 is "access denied"; error 32, seen in the rollback case, is "file in use by another process".)
- The prompt test's random-bytes "zip" now reaches the install, which fails at unpacking (`tar exit code 1`). That failure first left the 40 MB download in `update\` until the next start; a failed install now deletes `update\` immediately.

**What I verified**
- `test_update_install.ps1`, after the fix:
  - **install:** `installed 0.5.0 (29 files)`, `started the new version`, then from the new process `cleaned up after installing 0.5.0` and `just installed 0.5.0, but this build says it is 0.3.1; not offering it again`, and the title was reached.
    - Files afterwards: `PLAYING.txt` = "new 0.5.0", marker and `licenses\NEW_LICENSE.txt` present, `UserData\evil.txt` absent, `portable.txt` unchanged (empty), no `.old` files, no `update\`.
  - **rollback** (`zz_lock.txt` held open with no sharing): `install failed: cannot rename ...zz_lock.txt (Windows error 32)`, and the game started.
    - Every file was back as before, including the exe and `libc++.dll`, which had both been swapped and restored: `PLAYING.txt` = "old 0.3.1", no marker, no `licenses\NEW`, no `.old`, no `update\`.
  - **crash** after 5 files: the cut left five `.old` files and `update\`. The next start logged `finishing an interrupted install of 0.5.0`, `started the new version`, `cleaned up after installing 0.5.0`, reached the title, and ended in the same final state as the install case.
- `test_update_prompt.ps1` (six cases) again: unchanged results except `download`, which now ends `install failed: unpacking the zip failed (tar exit code 1)`, starts the game, and leaves no `update\`.
- `test_launcher_update.cpp`: 37 of 37 still.
- Not tested:
  - the whole path against the real GitHub release (a 273 MB download, the redirect, a real package);
  - a release build (no console: the `[updater]` lines go nowhere visible);
  - a folder the player can't write to;
  - a real power cut, rather than the process being terminated;
  - a release that *removes* a file (it would stay: there is no package manifest yet);
  - a second running copy of the game during an install.

**What's next**
- Test against a real release: publish a test prerelease, or point `NSMBW_UPDATE_URL` at a copy of the real API JSON with a newer tag.
- The release notes of the first version with the updater must say it has to be downloaded by hand once; older versions have no updater.
- Later: a package manifest so the updater can delete files a release dropped.

## 2026-11-30 — Motion tilt from controller accelerometers (prototype, untested on hardware)

**What I did**
- Investigated gyro support (futureplans item 10). Tilt and shake already reach the game through one path each: `NsmbwControlsReadTilt` gives −1..+1, which the KPAD override turns into `acc.z` / `acc_vertical`, and the shake button sets `kHostShake`, which starts a burst of fake `acc.y` values. So motion support only needs to produce that same −1..+1 value. Nothing on the guest side changes.
- SDL 3.4.4 (aurora's) reports motion sensors for the Switch Pro controller, Joy-Cons, DualShock 4, DualSense and Steam controllers. Xbox pads have none. aurora already wraps the SDL calls (`PADHasSensor` etc. in `pad.cpp`), but nothing used them.
- Added motion tilt to `runtime/src/product/nsmbw_controls.cpp` (`GyroTiltLocked`). It reads the **accelerometer**, not the gyro. At rest an accelerometer measures gravity, so it gives an absolute angle, the same thing a real Wii Remote's tilt is. A gyro measures turning speed, and adding that up drifts over time. Roll = `asin(-accel.x / |accel|)` in SDL's axes (+X right, +Y up, +Z toward the player). Dividing by the total keeps the result the same however far the pad is tipped toward you. Then a 3° dead zone, linear up to the chosen range, and exponential smoothing (0.35 per frame). Whichever of motion and the stick/keys tilts further wins.
- Off by default. Per player in `nsmbw_controls.ini`: `gyro_tilt = off | <degrees for full tilt, 10..90>`. `NSMBW_GYRO_TILT=<degrees>` turns it on for every player in a test run; `NSMBW_LOG_GYRO=1` logs sensor setup and every 15th sample (raw accel, roll, tilt). The accelerometer is switched on only while a course reads tilt with the option on, and off again when the option is off.
- `NSMBW_HIDAPI_WII=1` (in `nsmbw_product.cpp`, before `aurora_initialize`) enables SDL's HIDAPI Wii driver, so a Bluetooth-paired Wii Remote can be opened as a gamepad with its accelerometer. SDL leaves that driver off by default because it fails with a DolphinBar, so this is test-only.
- Options menu (F10 > Controls, sixth row, the same packing the System tab uses): **Motion tilt** Off / Low / Medium / High = full tilt at 60° / 45° / 30° of roll, for every player at once (`SetGyroTiltRange`). Its note says whether player 1's controller has an accelerometer.

**What broke**
- Nothing seen. A self-test run (`NSMBW_GYRO_TILT=45`, `NSMBW_LOG_GYRO=1`) reached the title, map and a level with no `missing_target`. No controller was connected, so no `[gyro]` line was logged: **the sensor path has not run yet.**

**What I learned**
- The game wants absolute tilt. The remote-tilt door opens at ≥ 0x2000 (45°), and lifts follow the angle, so an accelerometer (absolute) fits better than an integrated gyro (relative).
- Unknowns that need hardware: the sign (a guess from SDL's documented axes, like the first tilt sign on 2026-09-28, which was wrong); whether SDL already rotates a single sideways Joy-Con's axes to match how it is held; how SDL's Wii driver orients a Wii Remote's accelerometer.

**What's next**
- Developer test with the Switch Pro controller, Joy-Cons and a Wii Remote on a tilt platform (1-5 / 1-20). Use `NSMBW_LOG_GYRO=1` to check the sign and that the axis is right for each.
- Later run with the developer's Switch Pro controller (`nsmbw_gyro2.err.log`, Motion tilt High): `accelerometer on (200 Hz), full tilt at 30 deg`; held still it read 9.4-9.9 m/s^2 mostly on +Y (gravity "up", as SDL documents), roll 2-4 deg, tilt about 0; one handling of the pad logged `shake |a|=55.8 m/s^2`. Whether the game spun, and the tilt direction on a platform, were not checked. The F10 row was checked in a screenshot (Controls, sixth row, note "Roll the controller to tilt platforms").
- (Same day, after the developer asked why shaking did nothing: motion shake had not been built.) With Motion tilt on, an accelerometer total more than 1 g away from gravity holds `kHostShake` for 4 frames (then a 20-frame cooldown), so the KPAD override's usual burst and the game's own detector make the spin. While the total is more than 0.3 g off, tilt keeps its last value, because shaking makes the gravity direction meaningless. Untested on hardware; `NSMBW_LOG_GYRO=1` logs each `shake`.
- Then: a separate shake on/off (spot a jolt and set `kHostShake`), and for a real Wii Remote perhaps passing its raw accelerometer straight through, so shake is real too.

## 2026-11-30 — Riivolution file mods: tested, save redirect fixed, plan for the rest

**What I did**
- Read the Riivolution path end to end. The shared runtime's loader (`hle/storage/riivolution.cpp`) was already built into the NSMBW DLL and called from NSMBW's own `DVDInit` override, so packs set in Config.toml's `[paths] overlay_roots` were already applied. Nobody had tried it.
- Made a test pack (`build_nsmbw/riivo_sd/`, not in git): `riivolution/swaptest.xml` replaces `/Stage/01-01.arc` with the disc's 01-02 and redirects the save. Ran it in a portable copy (`build_nsmbw/portable_riivo/`) with `NSMBW_DEBUG_WARP=1-1`.
- Result: `[riivolution] ... 1 active patch(es), 1 mapping(s)`, `[dvd] ... 1 overlay registration(s)`, and the course that loads is 1-2's opening (`shots/riivo1_0.png`). The control run without the pack shows 1-1 (`riivo0_0.png`). The replacement is 4 KB larger than the original, so that path ran too.

**What broke**
- The `<savegame>` redirect created its folder but nothing went into it. `NSMBW_LOG_NAND=1` showed why: NSMBW opens `/title/00010004/534d4e50/wiimj2d.sav`, in the title folder, while the redirect only matched paths under `.../data/` (Mario Kart Wii's layout). Fixed in `nand_fs.cpp` (issues.md 2026-11-30); the save and banner are now cloned into the pack's folder.
- The game was running from `build_nsmbw` (started by the developer), so the fix was built and tested in `build_release` instead. `build_nsmbw` has not been rebuilt with it.

**What I learned**
- *Overlay root*: a folder laid out like an SD card; its `riivolution/*.xml` say which of its files replace which disc files. The runtime adds them to the disc's file table (the FST) once, at `DVDInit`, so mods must be chosen before the game starts.
- Riivolution `<memory>` patches split in two. Writes to data can be applied by writing guest memory before the game runs. Writes to code cannot: the instructions were turned into C++ before the build, so changing their bytes does nothing. The translator already has the code-side answer for Kamek mods (built upstream for Retro Rewind): re-translate the patched functions into a separate build.
- The full gap table and an order of work are in docs/futureplans.md section 6a.

**What's next**
- Rebuild `build_nsmbw` once the game there is closed.
- Try a real community file-only pack (needs the developer to pick one and approve the download).
- Then, for 0.4.0: the launcher's mod menu, refusing packs that replace `.rel`/`main.dol`, partial file patches, data memory patches.

## 2026-11-30 (later) — Two community Riivolution packs run unchanged

**What I did**
- Downloaded two GameBanana packs with the developer's OK: "Riivolution: Wario & Waluigi" (skins) and "Primm Level Pack" (World 1 levels). Both are file-only. Ran each in the portable copy with `overlay_roots` pointing at its extracted folder (`build_nsmbw/mods_test/run_pack.ps1`).
- Wario & Waluigi: with player 1 as Blue Toad, the level shows Waluigi's model and the HUD and course intro show his icon.
- Primm: purple World 1 map, a new 1-1, the "Primm Edition" title logo and its title course.

**What broke**
- Nothing crashed. Neither pack's options are on by default; each needed a `riivolution/config/SMNP.xml` turning them on (Riivolution's own menu writes that file on a Wii).
- Our title biomes restyle a mod's replaced title course when the F10 title setting is not the default.
- The release build's log file lost the Riivolution lines (issues.md open items).

**What I learned**
- *Option choices file*: Riivolution keeps the player's choices outside the mod's XML, in `riivolution/config/<game>.xml`, keyed by option id (or section name + option name). The launcher's mod menu is in effect an editor for that file.
- File-only packs need no new runtime work. Details in docs/futureplans.md 6a.

**What's next**
- The launcher mod menu (add a folder, show its options, write the choices file).
- Skip our title biome when a mod replaces `/Stage/01-40.arc`.

## 2026-11-30 — Infinite lives and a death counter (F10 > Gameplay)

**What I did**
- Researched how official NSMBW speedruns are timed (speedrun.com's rules via its API, and the community guide). Full-game runs use real time: from the first input on the World 1 map to the 8-Castle switch, with loadless timing only for fast disc runs. Individual levels use the course timer's difference ("IGT"), shown on screen the whole run. Emulators are banned and PC ports aren't mentioned. So a frame-count timer here would be a practice tool, not something leaderboards accept.
- Infinite lives: a structural copy of `daPyMng_c::decRest` (0x80060600) in `projects/nsmbw/native/nsmbw_infinite_lives.cpp`. With the option on it skips only the store to `mRest[type]` and returns the unchanged count; every other call and store is kept.
- Death counter: the same copy calls `NsmbwDeathCounterRecord(plrNo)` on entry. `decRest`'s only caller is `dAcPy_c::initPlayerDownCommon` (0x8013D920), which every "player went down" state goes through and which skips the Item Toad, so one call is one life lost. `runtime/src/product/nsmbw_death_counter.cpp` counts per course (`m_startGameInfo` mWorld1/mLevel1) in normal play only (mGameMode 0, so no title demo, Super Guide or hint movie). It draws "Deaths N" bottom-left in the game's font.
- A fifth F10 tab, Gameplay (added last, so `NSMBW_OPTIONS_MENU_TEST_TAB` indices of the others are unchanged): Power-up freeze (moved from System, which was full at six rows), Infinite lives, Death counter. Config: `[gameplay] infinite_lives`, `death_counter`, both off by default. Translations for de/fr/es/it; the glyph check reports only the existing "Écran titre" line.
- `NSMBW_LOG_DEATHS=1` logs each death with the course, the count and the lives before it.

**What broke**
- The first counter reset on the world map. The first test run showed why that's wrong: in single player every death goes back to the map (`[deaths]` line, then `createRoot(profile=0x3)`), so the count never passed 1. It now resets only when a different course is entered.

**Evidence** (portable copy `build_nsmbw/portable_lives`, test save with 99 lives, both options on)
- `nsmbw_lives4.err.log` (`NSMBW_DEBUG_WARP=1-1`, scripted run right into the first Goomba): `died in course 1-1: course deaths 1 ... lives before 99`, then `course deaths 2 ... lives before 99`. Without the option the second would read 98.
- `nsmbw_lives3.err.log`: a death in 1-1, then one in a map-enemy course (logged as 1-33, mLevel1 = 32), which counted from 1 again. Screenshot `shots/lives_e_0.png` shows "Deaths 1" in that course; `lives_a_0.png` shows "Deaths 0" in 1-1.
- `shots/lives_menu_0.png`: the Gameplay tab with its three rows.
- Not tested: a second player's deaths, the USA build (version tables regenerated, `build_nsmbw-E1` not rebuilt), the compat DLL, the release build.

**What I learned**
- *Structural copy*: an override made by pasting the translator's own C++ for a function and changing only marked lines, so every other effect of the original stays.
- In NSMBW single player, losing a life always returns to the world map (unless lives are 0, which goes to the game-over screen), so a "per attempt" count and a "per course" count are different things.
- `cCounter_c::m_exeFrame` advances every main-loop pass, pause included (`d_system.cpp`), so a level timer can't use it as is.

**What's next**
- Play test with two controllers (co-op deaths count together, and dying in a bubble shouldn't count twice).
- Co-op collision toggle (futureplans item 18).

## 2026-11-30 (evening) — Mod menu in the launcher; release log and title fixes

**What I did**
- **Release log:** found why the release log lost lines. stdout and stderr each opened the file separately, so each had its own write position and stdout's flushes overwrote what stderr had appended. stderr now shares stdout's handle (`_dup2`). The Riivolution lines are back in the release log.
- **Title screen:** when a mod replaces the title course (`/Stage/01-40.arc`), our title biomes are not built, so the mod's own title shows. New helper `RuntimeDvd::IsReplacedByMod`.
- **Mod menu:** a "Mods..." button in the setup window opens a Mods window (`runtime/src/product/nsmbw_launcher_mods.cpp`). It installs, enables, orders and removes mods, and sets each option's choice. Details in docs/futureplans.md 6a.
- **Code mods:** the game now skips a mod's `.rel` / `.rel.LZ` / `.dol` files with a warning, and the menu warns about mods that change code.

**What broke**
- My first window test drove nothing: PowerShell passes `$null` to a `string` parameter as `""`, so `FindWindow(class, $null)` looked for an empty title. `[NullString]::Value` fixed it.
- The first fake code mod used `.rel`; the disc's modules are `.rel.LZ` (compressed), so both checks needed that ending too.
- Display fixes after the first screenshots: the mod path was cut at the first line, and folder names like `riivolution-nsmbw-wario-waluigi` read badly. Mods are now named after their XML's options section.

**What I learned**
- *Duplicated handle vs second open*: two `fopen`s of one file give two independent positions; a duplicated handle (`dup2`) shares one, so writes queue up instead of overwriting.
- The disc's REL modules are LZ-compressed (`d_profileNP.rel.LZ`), so any check on game-code file names needs both endings.

**What's next**
- The developer: try the Mods window by hand (Add mod... with a downloaded pack).
- Remaining Riivolution gaps (partial file patches, data memory patches, macros): futureplans 6a.

## 2026-11-30 (night) — Riivolution: macros, partial file patches, data memory patches, F10 list

**What I did**
- Read Dolphin's `RiivolutionParser.cpp` / `RiivolutionPatcher.cpp` (master) for the exact rules, then implemented:
  - **Macros** (`riivolution_contract.h`): `<macros id name>` adds a copy of option `id` under a new name with its own `<param>`s.
  - **Partial file patches** (`dvd.cpp`, `ApplyFileMapping`): `offset` (low 2 bits ignored), `fileoffset`, `length` (0 = the rest), `resize` (file ends at the patch's end, can shrink) or not (only grows), zero-fill when the external file is short. Also `disc="name"` without a slash (the first disc file with that name).
  - **Memory patches** (`riivolution.cpp`, `ApplyMemoryPatches`, called right after DVDInit): hex `value` or `valuefile`, `original` check, `search` patches. Each write is sorted by `/sys/main.dol`'s section table: data and low memory are written; code, ocarina hooks and anything outside the DOL are skipped and logged.
  - **F10 > System > Mods**: the enabled mods by name, plus a note when parts were left out.
- Tested with a generated pack covering all of it (`build_nsmbw/mods_test/make_feature_pack.py`); results in docs/futureplans.md 6a.

**What broke**
- Nothing in the game. A bash heredoc holding C++ with `\"` broke the shell's quoting; the edit scripts went into files instead.

**What I learned**
- Dolphin's parser builds the macro copy and then drops it (it is never added to the section). So Dolphin effectively ignores macros, and this port now does more than Dolphin there.
- Why data patches can work at all: the translated code reads its constants from guest memory at run time (the tile drawer's 28.0 at 0x8042C1A4 is read with a load, which the 21:9 code already relies on). Changing an *instruction* has no effect, because the instructions were turned into C++ ahead of time.
- *Search patch*: rather than a fixed address, it looks for a byte pattern and patches where it is found. Here the search covers low memory and the DOL only, since on a Wii nothing else is in RAM yet when Riivolution runs.

**What's next**
- Try a community pack that uses memory patches (most NSMBW ones that do are Kamek-based, so expect most of their patches to be skipped).

## 2026-11-30 (later) — Player collision toggle, level timer, Restart course

**What I did**
- Found the decomp's own build output, `NSMBW-Decomp/bin/wiimj2d.elf`, which has a full symbol table: `llvm-nm NSMBW-Decomp/bin/wiimj2d.elf | grep <name>` gives the PAL address of any function the decomp has named, including ones not in `syms.txt`. That is how the addresses below were found.
- **Player collision** (F10 > Gameplay, default on): a structural copy of `dAcPy_c::ccCallBack` (0x80141E10) in `projects/nsmbw/native/nsmbw_player_collision.cpp`. With the option off it returns at the game's own "can't collide with this player" check (`mpNoHitPlayer`, +936) whenever the other collider is a player's body, or a Yoshi someone is riding. An empty Yoshi still gets through, because landing on it is how you mount it.
- **Level timer** (default off): `projects/nsmbw/native/nsmbw_practice.cpp` adds the change in `cCounter_c::m_exeFrame` (0x8042A64C) each VI pump while in a course in normal play and not paused (stop word bits 0x1 / 0x4). It starts at 0 when the STAGE scene begins (a course entry or a restart; a pipe to another area keeps it), and stops when a player enters the goal-pole state: a hand-written override of `daPlBase_c::initializeState_DemoGoal` (0x80051400), which records the time and then makes the original's one tail call through the vtable. `runtime/src/product/nsmbw_level_timer.cpp` draws m:ss.cc bottom-left, green once stopped. The death counter moves up a line when the timer is shown.
- **Restart course** (an action row in the same tab): closes F10. Then, on the game thread once nothing is paused, it calls `dCyuukan_c::clear` (0x8008EDB0) on `dInfo_c::mCyuukan` (`dInfo_c::m_instance` + 0x8), then `dInfo_c::startGame` (0x800BB7D0) with `dInfo_c::m_startGameInfo` itself as the argument. That is how the world map enters a course, so the game runs its own course intro.
- The Gameplay tab now has six rows: Power-up freeze, Infinite lives, Death counter, Player collision, Level timer, Restart course.
- Test-only logs: `NSMBW_LOG_PRACTICE=1` (timer start, goal with frames, restart) and `NSMBW_LOG_PLAYER_X=1` (players 1 and 2's x every 10 ticks).

**What broke**
- `NSMBW_DEBUG_P1_POS` near the 1-1 goal didn't put Mario there on screen (the log said x 6560, but the shots show the start of the level), so the goal test used `NSMBW_DEBUG_GOTO=1:5` (a pipe exit at x 5456, found by reading `course1.bin`'s entrance block) and held right with jumps.
- One compile error: `Close` used before its definition in `nsmbw_options_menu.cpp` (forward-declared).

**Evidence** (portable copy `build_nsmbw/portable_lives`)
- Timer: `nsmbw_timer3.err.log`: `timer start: course 1-1`, the goto, then `goal: 1226 frames (20.433 s)`. Shots `timer_c_0.png` and `timer_c_2.png` (3 s apart, the second on "Course Clear") both show 0:20.43 in green. `timer_b_5.png` and `timer_b_9.png` show it running (0:05.63, 0:09.76) under "Deaths".
- Restart: `nsmbw_restart2.err.log`: `restart requested`, menu closing, `restart: startGame(course 1-1)`, profile 7 then 5, `timer start` again. `restart_after_0.png`: Mario at the start, timer 0:03.06, course clock 497.
- Collision, two scripted players, player 2 walking right 40 frames then left 80 (`nsmbw_coll_false.err.log` / `nsmbw_coll_true.err.log`): off, player 1 stayed at 748.0 while player 2 went from 770 to 724, through player 1's position. On, player 2 pushed player 1 from 772 to 790.
- Not tested: carrying another player and head bounces with collision off; a ridden Yoshi; a restart past a checkpoint (the clear is there, not seen working); castle/tower ends; the USA build (tables regenerated, not built).

**What I learned**
- *Vtable tail call*: a function whose whole body is "load a function pointer from the object's table and jump to it" can be overridden by hand: do the extra work, then make the same jump with `InvokeIndirectJump`.
- The game's VI pump (0x801BE010) runs about twice per VI tick here (every x line was logged twice), so anything counted there must use a delta of a game counter rather than counting calls.

**What's next**
- Polish pass (developer's call): restart as a pause-menu button, timer end for boss courses, carrying with collision off, the input display.

## 2026-11-30 (late) — In-game Mods menu

**What I did**
- At the developer's request, built a Mods menu of its own in the style of F10. It is a third screen of the options window (`Screen::Mods`), opened with F9 (a new rebindable `mods` binding in the Options context) or with F10 > System > Mods > Open.
- One tab per installed mod. Rows: Enabled, Load order, and the mod's own options. Changes are saved at once and apply after a restart.
- Moved the mod list/read/save code out of the launcher into `runtime/src/product/nsmbw_mod_config.cpp`, so the launcher's window and the game's menu edit Config.toml and the choices files identically.
- Added test hooks `NSMBW_OPTIONS_MENU_TEST_SCREEN=mods` and `NSMBW_OPTIONS_MENU_TEST_KEYS=<t>:<cmd>,...`.

**What broke**
- Test-side only. My first scripted run removed `overlay_roots`, because the test script treats an empty root as "no mods"; `run_pack.ps1 -Root KEEP` now leaves it alone. A second run selected the wrong row: with Primm on, the System tab has no Title screen row, so row 2 was Show FPS. Restored Show FPS in the test copy.
- "Öffnen" needs an Ö that the German message font lacks (check_menu_text_glyphs.py); the German label is "Aufrufen".

**What I learned**
- The options window already had a second screen (the control bindings), so a third screen reuses its art, input, sounds and game pause without a new window.
- Mods can't be switched live: the disc's file table is built once, before the game runs. That is why the menu says "Applies after a restart", like Language.

**What's next**
- Developer: try it with a controller and by hand (F9 at the title and in a level).

## 2026-11-30 (late) — Mods menu: list on the left, settings on the right

**What I did**
- Reworked the in-game Mods screen to the developer's layout. The mods are now a vertical, scrolling list on the left. The hovered mod's settings (Enabled, Load order, its options) show on the right. Select or right moves the cursor into them, and Back returns it to the list.
- `DrawRow` takes an optional label position and size, so the right column reuses the normal row drawing; the other screens are unchanged.
- Checked with seven installed mods: the list scrolls, the right side follows the hovered mod, and the cursor moves into the settings and back.

**What broke**
- Nothing. List names were first cut at 16 characters ("Wario Waluigi .."); the button has room for 19, which fits "Wario Waluigi NSMB".

**What's next**
- Developer: try it with a controller and keyboard by hand.

## 2026-11-30 (night) — Options menu polish: one grid, scrolling, mouse, 21:9; Restart in the pause window

**What I did**
- The developer reported the F10 menu as messy: buttons in different places, odd to navigate, not clickable. Drafted the reorganisation as an artifact first ("NSMBW Menu Polish", drawn with the game's fonts and frames); the developer chose: tab order Gameplay, Input, Graphics, Audio, System (Controls renamed Input); Restart course moved to the pause window as "Restart", above Exit; at most five rows shown with scrolling instead of packing; the window wider on 21:9; the Player buttons screen kept as it is; everything clickable.
- `nsmbw_options_menu.cpp`:
  - One row grid. Every row is a label at the window's left and a control box at its right (202 units at 16:9). Pickers fill the box with ‹ › inside its ends, always visible. On / Off are the box's two halves. A Player row is the controller plus Rebind. Sliders put their number at the box's end. Nothing grows when selected.
  - Five rows at the old 30-unit spacing. Up / Down stop at the ends and scroll the page; a scroll bar (arrows and a track, drawn with a new `Canvas::Arrow`) appears when a tab has more.
  - Width: `MakeLayout` takes the running aspect ratio's picture width (not the display's, so a pillarboxed 16:9 picture keeps the 16:9 window): 588 units at 16:9, 778 at 21:9, the control box growing to 280. The Mods screen uses the same layout and its mod list widens with it.
  - Mouse: each frame's drawing records where its controls are (`AddHit`), and the next frame's `HandleMouse` reads the pointer (ImGui's position, in layout units through `Canvas::Units`). Pointing selects a row; clicks step pickers, set toggles, drag-free slider positions, switch tabs, open Rebind / Mods, press the prompts (which are now buttons, including a new Tabs prompt with the real LB / RB or Q / E glyphs); the wheel scrolls; right click is Back.
  - Rows moved: Copy filter to Graphics; Frame interpolation labelled Frame rate ("60 fps" instead of Off, with a note); HD texture pack shortened to HD textures; System > Mods opens the Mods screen (no › on it: the developer turned that marker down); the note line sits above the prompts (a long note ran into them once Tabs joined).
  - The empty Mods screen says how to add a mod in two steps.
- Pause window (`nsmbw_layout_patch.cpp`, `nsmbw_pause_options.cpp`): a fourth button, Restart, cloned like Options (panes, group `B04_restartBtn`, animation tracks), between Options and Exit, the window grown by another 70 units. Game side: its four animations registered after Options' (15..18), its pane registered for the cursor, the cursor order Continue / Options / Restart / Exit (Restart skipped outside a normal course). A press asks `nsmbw_practice.cpp` for the restart and is then handed to the game as Continue, so the game's own hit, close and unpause run; the window plays Restart's hit animation.
- Test hook `NSMBW_OPTIONS_MENU_TEST_CLICK=<t>:<x>:<y>` clicks a layout point through the same hit test without moving the real pointer.

**What broke**
- The first pause test crashed in `Pausewindow_c::create` (`missing_target` 0x0 from `AnmGroupBase_c::setAnmEnable`). The generated archive showed the group as `B04_restartButto`: layout group names are 16 bytes and "B04_restartButton" has 17, so `GroupRegister` found no group and the animation stayed empty. Renamed `B04_restartBtn`.
- Two compile errors on the way (a variable used before its declaration, a missing namespace).
- The developer's real save opened the opening movie in a self-test run (a new file), so the pause test ran in the portable copy `build_nsmbw/portable_lives`.

**Evidence**
- 16:9 screenshots of every tab (`shots/p_tab*`): aligned boxes, the scroll bar on Input and Graphics, notes clear of the prompts after the fix.
- Clicks (`nsmbw_mc.err.log`, `shots/mc_sheet0.png`, `mc_sheet.png`): Input tab, scroll arrow (rows moved to Player 2..Motion tilt), Motion tilt › (Off -> Low; `gyro_tilt = 60` in the portable ini), Graphics tab, HD textures Off (`texture_replacements = false`), System tab, Mods row (Mods screen), Back prompt (`back: click`, back to System).
- 21:9 (portable `build_nsmbw/portable_zoom`, aspect 21:9, window resized to 1260x540 by script): `shots/uw_input.png`, `uw_audio.png` show the wider window and box.
- Pause (`nsmbw_pz.err.log`, `shots/pz_t24.png`): Continue / Options / Restart / Exit with Restart selected; after Select `restart requested`, `restart: startGame(course 1-1)`, the course intro (`pz_t26.png`) and a new timer start.
- Player 1 buttons screen opened by a click on Rebind, unchanged (`shots/bind_t17.png`).
- Not tested: a real mouse (only the scripted click), the mouse wheel, right click, the pause window on 21:9, Restart in a castle or a course with a checkpoint, the USA build (no new override addresses, but not built), the Mods screen with mods installed.

**What I learned**
- *Hit list*: an immediate-mode menu has no widget objects to ask "was I clicked"; recording each control's rectangle while drawing and testing the pointer against last frame's list gives the same result.
- Reusing the game's own Continue path for Restart avoided re-implementing the unpause: the pause window, the sound pause and the game-stop flags are all the game's.

## 2026-11-30 (night, later) — Input tab by player, Restart without the map, menu fitted to a letterboxed 21:9 picture

**What I did**
- Input tab redrawn as two columns (developer's design, artifact "NSMBW Menu Polish"): Player 1-4 on the left, the chosen player's Controller, Motion tilt, Buttons (opens Rebind) and Button prompts on the right. Motion tilt is now set per player (`SetGyroTiltRange(player, degrees)`; the ini already kept one value per player). It is dimmed and read-only when that player's device has no accelerometer, as is Rebind for a player with no controller. Button prompts stays one setting: the game draws each prompt from one shared texture, which our glyph code paints, so every player's bubble shows the same art.
- Restart: the developer heard the course music carry on after a restart. It now stops the music first (the goal pole's own stop), hides the course intro and re-enters with `dInfo_c::startGame`, all without leaving the course. A first fix that went out to the world map and back in was turned down by the developer before it was kept.
- The menu fits the game picture, not the window: a 21:9 picture letterboxed in a 16:9 window now gets a 21:9 menu of the picture's height.
- The › on System > Mods was removed (developer's call).
- Restored the developer's save from `SaveBackups/wiimj2d_20261115_203852.sav` at their request: the save had been rewritten at 3:25 PM with less data (687 non-zero bytes, down from 895). No test run of this session used the real save at that time; the cause is unknown. The replaced save is kept as `wiimj2d_20261130_173946.sav`.

**What broke**
- A Python edit turned a `\n` in a C string into a real line break (compile error); written as a raw string after that.

**Evidence**
- `nsmbw_rs.err.log`: `restart: music stopped, startGame(course 1-1)`, profile 7 then 5, `timer start ... intro-hidden 0` (the intro clears the flag again). `shots/rs_sheet.png`: black at the restart, then the course from 0:00.71.
- `shots/in_right_t17.png` (Input, Player 2 chosen, cursor on Motion tilt, dimmed with its note), `in_list_t17.png`.
- `shots/lb_graphics_t17.png`: the menu inside a 21:9 picture letterboxed in the 4:3 test window.
- Not verified: that the music actually restarts (needs listening), the Input tab with several real controllers, per-player motion tilt in a two-player game.

## 2026-11-30 (night, last) — Restart: circle wipe, input held, course-entry state restored

**What I did**
- Restart now sets the circle fader (`dFader_c::setFader(FADER_CIRCLE_MIDDLE)`, 0x800B0DB0) before `startGame`, holds every player's input from the press until the course is back (`NsmbwRestartBlocksInput`, read by `nsmbw_controls.cpp`), and puts back what the course changed: at each entry from the map it copies the save slot (0x980 bytes), daPyMng_c's power-ups / items / lives / star timers, the star coins (`dScStage_c::mCollectionCoin`), the per-character coins (0x803551A0) and the score (0x80429FA0); a restart writes them back once the course intro starts. Rebind is open for players with no controller. Test-only `NSMBW_DEBUG_RESTART_GIFT=1` adds 7 coins and 1000 points 60 ticks into a course.

**Evidence**
- `portable_lives/nsmbw_rb.err.log`: gift 58 -> 65 coins; restart restored `coins 65 -> 58; score 8479460 -> 8478460`. `shots/rb_sheet.png`: the circle closing, then the course.
- Not verified: the music restarting (needs listening); the power-up restore on screen; about 0.35 s of play (input held) still shows between the pause window closing and the wipe starting.

## 2026-12-01 — Linux port: scope, launcher config check, smoke harness (by LeRatierBretonnien)

Contributed by LeRatierBretonnien in PR ral1009/NSMBWiicompiled#17. The work, the test runs and this write-up are theirs, on their own Linux PC; only the attribution wording was changed, after the merge (2026-12-09). The developer of this project has not run Linux.

**What LeRatierBretonnien did**
- Planned the scope of this PR: finish the existing native port (PR #7), AppImage only, a CI Linux runner with Vulkan, and "core only" parity (updater, mod-install UI, profiler parity and further Proton fixes deferred). No new plan doc; this entry and `docs/futureplans.md` section 5 are the record.
- Ported `CheckConfigReadable` from the Windows launcher to `projects/nsmbw/linux/setup.cpp`: an SDL3 Yes/No box (Reset / Quit) for attended launches, a clear log for unattended ones, and the `Config.toml.bad` backup plus `EnsureConfigFile()` reset. Added `NSMBW_CONFIG_ERROR_TEST=reset|quit` and four cases in `test_linux_launcher.py`.
- Added `projects/nsmbw/tools/run_nsmbw_linux.py`, the Linux counterpart of `run_nsmbw.ps1`: a combined stdout/stderr log, `[scene] profile=...` lines from `createRoot`, best-effort screenshots (`scrot` / ImageMagick `import` / `gnome-screenshot`), a fixed-duration run, and pass-through of the launcher's exit code. `test_run_nsmbw_linux.py` exercises it with a stub launcher; both are documented in `docs/BUILDING.md` and the harness test runs in the existing `linux-launcher` CI job.
- Reconciled the README (Future Plans and FAQ) with `docs/BUILDING.md`: the native Linux build exists and reached 1-1 on Bazzite, but no Linux release is shipped yet.

**What broke**
- The disc offered for the build, `/mnt/datadisk/games/wii/SMNE01.wbfs`, is **USA revision 2**, not revision 1: `sys/boot.bin` reads `SMNE01 00 02` and `disc/header.bin` agrees. `disc_setup.cpp` rejects revision 2 (its own test asserts this), and the E1 tables are built from rev 1. `wit extract` pulled the WBFS apart offline, but its code cannot be used to translate.
- At that point the full build was blocked: the P1 build needed a PAL disc, `translate-recursive` needed a .NET 8 restore (only .NET 10 is installed), and `linuxdeploy` was absent. LeRatierBretonnien then supplied a PAL rev 1 RVZ and authorised the dependency downloads; the completed build is recorded in the 2026-12-01 (late) entry below.

**What LeRatierBretonnien learned**
- CI cannot build the game libraries. `NsmbwProduct.cmake` requires a generated `shards.cmake`, the manifests read the gitignored `NSMBW-Decomp/original/*.dol|*.rel` (the player's own disc), and no translation output is committed. The existing `linux-launcher` job already tests launcher setup and AppDir staging with fixtures, so a second staging job would be redundant; the useful addition was the harness test.
- `RuntimeConfigFile::Get()` is a function-local static, so repairing Config.toml must happen before the first read, or the launcher and the game library each keep the stale defaults for the whole session. That is why the check sits at the top of `PrepareLinuxGame`.
- `vulkaninfo` reports an instance on their PC (1.4.363), but that is not evidence of a usable GPU for rendering; the runner question stays open.
- Verified locally without a disc: `setup.cpp` passes `clang++ -fsyntax-only`; 18/18 `test_linux_launcher.py` cases (including the four new ones) and 5/5 `test_run_nsmbw_linux.py` cases pass against a launcher compiled from the real sources with system SDL3 and a local imgui stub; `test_expand_embeds.py` passes. At that point no Linux game session had been run; see the 2026-12-01 (late) entry.

**What's next (LeRatierBretonnien's list)**
- (Done later the same day for P1: see the 2026-12-01 (late) entry.) Build and validate E1 and the x86-64-v2 libraries with the harness.
- Test the x86-64-v2 library and Steam Deck on Linux; verify F10, HD textures, 21:9 and SDL controls there.
- Test an AppImage from outside the repo; reconcile `PLAYING.txt` and the release notes when a Linux release is actually cut.

## 2026-12-01 (late) — PAL rev 1 build, `missing_target` fixed, level 1-1 on Linux (by LeRatierBretonnien)

Also from LeRatierBretonnien's PR ral1009/NSMBWiicompiled#17 (see the note on the previous entry).

**What LeRatierBretonnien did**
- LeRatierBretonnien supplied a PAL rev 1 RVZ. `sys/boot.bin` and `disc/header.bin` both read `SMNP01 00 01` after `dolphin-tool extract -g`; `unpack_game_code.py` produced `NSMBW-Decomp/original/wiimj2d.dol` and the four decompressed `.rel` files (all gitignored). The earlier USA WBFS is rev 2 and is not supported.
- With the downloads authorised, `dotnet restore` and `dotnet build translator/Translator.sln -c Release` succeeded (0 warnings, 0 errors) under `DOTNET_ROLL_FORWARD=Major` on the .NET 10 runtime. Translated the DOL at `0x80004050` (16 177 functions) and the four RELs at their `_prolog` addresses from `modules.txt`, each with `--rel-projects` listing all four; generated the combined data initializer (7.47 MB, main.dol + 4 RELs) and 200 shards (40 972 unique functions).
- Configured `build-linux-nsmbw` with `-DMKW_BUILD_MKW=OFF -DMKW_BUILD_NSMBW=ON -DNSMBW_RELEASE=ON`, SDL3 `system` and Dawn/nod `package` providers (avoiding a Dawn source build), and built `NSMBWCompiled` + `NSMBWCompiled-P1.so` in 847 steps.
- Seeded `0x802D3590` in `function_map.txt`, re-translated the DOL (16 179 functions) and regenerated the shards (40 974 unique functions) after the first run's crash; see `docs/issues.md`.
- Ran the smoke test via `run_nsmbw_linux.py` for 180 s with an isolated `XDG_DATA_HOME` and `NSMBW_TEST_INPUT=3.1@200+3000=100/60:8`. Scene log: `BOOT (0x0) -> RESTART_CRSIN (0x6) -> CRSIN (0x7) -> STAGE (0x5, title) -> GAME_SETUP (0xA) -> MOVIE (0x8) -> WORLD_MAP (0x3) -> CRSIN (0x7) -> STAGE (0x5, level) -> WORLD_MAP (0x3)`. No crash, no `missing_target`.

**What broke**
- The first run crashed with `SIGSEGV` at 12 s: `missing_target - guest address 0x802d3590 was called but is not translated or registered (caller LR=0x802d37f0)`. The instruction at `0x802d37ec` is a direct `bl 0x802d3590` (`4bfffda5`) inside `EGG::TextureBuffer::initialize`, and the DOL word at `0x802d3590` is a normal prologue (`9421fff0`, `7c0802a6`). The address was absent from `function_map.txt`, so a clean translation never seeded it - the same class as the 2026-11-22 fresh-translation bug.
- Screenshots are all black on their machine. `ffmpeg` x11grab cannot see the composited window under Wayland/XWayland (also with `SDL_VIDEODRIVER=x11`), `grim` reports "compositor doesn't support the screen capture protocol", and ImageMagick 7's `import -window` rejects the output filename. The harness now prefers `scrot` / `ffmpeg` / `gnome-screenshot`. The scene transitions in the release log are the evidence, not an image.
- `NSMBW_RELEASE=ON` redirects stdout/stderr to `nsmbw_data/NSMBWCompiled.log`, so a harness watching only the launcher's streams saw an empty log for the first crash.

**What LeRatierBretonnien learned**
- A clean translation from a fresh disc needs `function_map.txt` seeds that an accumulated Windows `build/` can already contain. The repo's documented procedure (seed → re-translate → regenerate shards → rebuild) fixed it in one pass.
- `vulkaninfo` reported an Intel iGPU, but aurora selected an NVIDIA RTX 5090 (driver 580.196.07) and ran Vulkan at 640x528; the seed pipeline cache merged 1957 rows. Four REL ranges reserved in the dylink heap, 181 DOL static constructors ran.
- The `generate-nsmbw-data-init` assembly is host-format dependent, which is why the Linux translation has to run on Linux; here it did.

**What's next (LeRatierBretonnien's list)**
- E1 (needs `NSMBW-Maps/address-map.txt` and a USA rev 1 disc), the `x86-64-v2` library, Steam Deck, F10 / HD textures / 21:9 / SDL controls on Linux, and an AppImage built and tested outside the repo.

## 2026-12-02 — Restart from the open pause window

**What I did**
- The developer confirmed that the music now starts over after Restart and that the power-up goes back, and asked for the pause window to stay up, with the game paused, until the circle wipe covers it. The ~0.35 s of the course between the window closing and the wipe is gone.
- `nsmbw_pause_options.cpp`: a press on Restart no longer goes on as Continue. It plays the decide sound and Restart's hit animation, then asks for the restart at once (`NsmbwRequestCourseRestartNow`). The pause handler does nothing more while that window exists (`g_restartLockedWindow`), so a second press can't reach the game. The window is never closed: the scene change deletes it with the course.
- `nsmbw_practice.cpp`: the restart runs on its next tick even though the game is paused.

**What broke**
- Nothing seen. The risk was that the new course would start paused, since the pause's Continue (which clears the game-stop flag) never runs. It doesn't: the stop word is 0 at the new course's start.

**Evidence**
- `portable_lives/nsmbw_rb.err.log`: `restart requested at tick 1877` and `startGame ... at tick 1877` (same tick), coins 65 -> 58, score restored, `timer start ... game-stop 0x0` in the new course.
- `shots/rb_sheet2.png`: the window stays with Restart selected while the course timer stays at 0:03.81 (paused), the circle closes over it, and the course comes back with its timer running.
- Not verified: that the sound un-pauses after the restart (the game paused it with the window; needs listening).
- Later the same day the developer found the pause menu dead after a restart: the handler lock matched the new course's pause window, allocated at the old one's address. The lock is now cleared when any pause window is created; developer confirmed it works (issues.md).

## 2026-12-02 — Unlimited time, HUD switches, and the timer and death counter in the HUD's own style

**What I did**
- Planned the course HUD with the developer as an interactive mockup page (claude.ai artifact "Course HUD plan"), then built it as agreed: each stat the options make meaningless leaves the HUD, our stats take its place, and coins, Star Coins and score each get a Show switch. All the switches are rows of F10 > Gameplay (it scrolls past five rows): Infinite lives, Unlimited time, Power-up freeze, Player collision, Death counter, Level timer, Show coins, Show Star Coins, Show score.
- **Unlimited time** (`projects/nsmbw/native/nsmbw_unlimited_time.cpp`): the course clock is `dStageTimer_c` (only `m_instance` 0x8042A350 is named in the decomp). Watching its `mTimeValue` (object at 0x80D25A74 in 1-1, value at +4, start value 500 at +8; `NSMBW_WATCH_WRITE=80D25A78`) showed it fall by 0x5C a frame. Searching the translated code for the constant 92 found its per-frame function, 0x800E3A20, next to the class's constructor (0x800E38E0) and destructor (0x800E3910). A structural copy keeps the value in place of `value - 92`, so it never reaches 0 and time-up never starts. *Fixed point*: the value has 12 fraction bits (4096 = one displayed unit), so 92 a frame is one unit every 44.5 frames, about 0.74 s.
- **HUD switches** (`runtime/src/product/nsmbw_layout_patch.cpp`, `hud` part): the HUD is `Layout/gameScene/gameScene.arc` (`gameScene_37.brlyt`). Each part is turned off by clearing its pane's visible flag: lives `N_areaZanki_00`, clock `P_timer_00` + `T_time_00`, coins `N_coin_00`, Star Coins `N_collection_00`, score `N_areaScore_00`. The shown left-column parts move up (rows at y 189 / 153 / 120). The score moves to the right edge when it's alone on its row, or left when the timer takes the clock's place. The settings give a 7-bit mask, and each mask's copy of the archive is built on first use (same size as the disc file) and swapped in with `RuntimeDvd::RetargetFile` while the course-intro scene runs. A new test log, `NSMBW_LOG_DVD_READS=1`, showed the game reads the archive right after each STAGE scene is created, so the intro is a safe moment to swap it. A mod that replaces the archive turns the switches off.
- **Timer and death counter restyled** (`nsmbw_level_timer.cpp`, `nsmbw_death_counter.cpp`, shared rows in `nsmbw_hud_slots.h`): the HUD's Mario font, the HUD's sizes, no boxes. The timer uses the HUD's clock icon (`im_timer_00`, loaded as optional menu art), goes in the clock's place with Unlimited time and otherwise under it, and turns gold at the goal. With Infinite lives the death counter takes the lives row, one entry per player in the game (a placeholder badge with the player's number, a small red miss mark and that player's count). Otherwise it's one total under the timer with the miss mark. The badge and miss mark are generated placeholders, as agreed.

**What broke**
- Clearing `N_time_00`'s visible flag didn't hide the clock: the game sets that pane visible at run time (`hudA` / `hudB` shots, the score drawn over "500"). Hiding its two children works (`hudB2`).
- Our digits first drew with a black box behind each one: the text style used an opaque black for the font's dark texels. The game's own text uses a transparent black, so the Mario font's built-in outline shows and the rest of each glyph cell stays clear (`hudA2` vs `hudA3`).
- `va_codemod.py --shared` wrapped a memory-range constant in `riivolution.cpp` (issues.md).

**Evidence** (portable copy `build_nsmbw/portable_lives`, 1-1, 16:9)
- Unlimited time: `nsmbw_utime1.err.log`: the clock word written once at course start (0x1F4000 = 500) and not again in 15 s.
- `hudA3.png` (Infinite lives, Unlimited time, Death counter, Level timer; mask 0x63): no lives row and no clock; the badge, miss mark and "1" in the lives row after one death; the score moved left; the timer with the clock icon in the clock's place.
- `hudB2.png` (mask 0x03): coins and Star Coins moved up a row, score at the right edge, no clock.
- `hudC2.png` (mask 0x00): the game's HUD unchanged, timer under the clock, deaths under the timer.
- `hudD.png` (coins and score hidden, mask 0x14): Star Coins moved up into the coins row, no score, clock kept.
- Not tested: co-op (per-player entries, and whether the game turns lives slots back on), collecting a coin with coins hidden (the game might show `N_coin_00` again), 4:3 and 21:9 (our rows are measured at 16:9, and the options canvas now follows the picture's shape), the F10 rows on screen, the USA build (tables regenerated, not built).

**What's next**
- Two-player run with every switch, and a run that collects coins with coins hidden.
- 4:3 and 21:9 screenshots; anchor the rows to the HUD's edges if they drift.
- A personal best under the timer (the plan recommended later; not asked for yet).

## 2026-12-02 — Mouse in the game's menus, step (a): where the selected button is

**What I did**
- Started the mouse plan (docs/futureplans.md 7f) with its spike: find the on-screen rectangle of whichever button a game menu has selected. `runtime/src/product/nsmbw_menu_mouse.cpp`, test-only (`NSMBW_DEBUG_MENU_CURSOR=1` outlines each selected button and logs every change).
- No hook was needed. Every menu marks its selection with the shared yellow cursor, `dSelectCursor_c` (instance pointer 0x8042A5A8), and its `SetPane` (0x8010C900) copies the button pane's size, base position and global matrix into one of five cursor slots. Reading those slots each frame gives the rectangle for any menu. The offsets come from `SetPane`'s translated body (`build/nsmbw/functions/func_8010C900.cpp`): slots are 612 bytes apart; active flag +772, pane name +773, size +876, matrix scale +892, translation +900, base position +924/+925.
- *Global matrix*: a layout pane's position, scale and rotation combined with all its parents', so it says where the pane really is in the layout. The layout is 608 x 456 units, centre origin, y up, stretched over the whole game picture, so layout units -> window pixels is one scale and offset per axis.

**What broke**
- Nothing in the game. My test script first wrote a doubled line ending into the portable `Config.toml` (it did not parse); fixed in the script.

**What I learned**
- Menus use different cursor slots: file select slot 1, the title's player-count buttons and yes / no windows slot 0, the world-map menu slot 4. The driver has to watch all five.
- The slot goes inactive while a menu plays its button-change animation and comes back on the new button (`cursor slot 4 off` between each map-menu move). The step (c) driver must wait for it before sending another step.
- At 21:9 and 4:3 the buttons' layout widths change (the game's location-adjust squeeze), and the matrix already includes it: the outline still lands on the button.

**Evidence** (portable copy `build_nsmbw/portable_lives`, 640x480 window; map menu opened with +, moved down twice to Save, 2, then right / left)
- `shots/mm2/mm169b_s085_0.png`: outline on the map menu's Options button, exactly inside the game's corner cursor.
- `shots/mm16x9/mm16x9_s095_0.png`, `shots/mm21x9/mm21x9_s095_0.png`, `shots/mm4x3/mm4x3_s095_0.png`: outline on the Save button of the Save? window at each aspect ratio.
- Logs `portable_lives/nsmbw_mm16x9.log` etc.: the cursor follows `P_yesBase_00` -> `P_noBase_00` -> `P_yesBase_00` on right / left.
- Not tested: a fullscreen or resized window, the USA build, menus with several players' cursors.

**What's next**
- Step (b): list a menu's other buttons (not only the selected one) by walking the live layout's panes, so the mouse can tell which button it is over.

## 2026-12-02 — Mouse in the game's menus, step (b): every button of the menu, and which one the mouse is over

**What I did**
- `projects/nsmbw/native/nsmbw_select_cursor_pane.cpp`: a structural copy of `dSelectCursor_c::SetPane` (0x8010C900) with one `EDIT` line that remembers which pane each cursor slot was put on. The cursor itself keeps only copies of the pane's name, size and matrix, and the other buttons can only be found from the pane. It has a single caller, `dGameCom::SelectCursorSetup`, so every menu goes through it.
- `runtime/src/product/nsmbw_menu_mouse.cpp`: from that pane, walk up the parent pointers to the layout's root pane, then search the whole tree for the menu's other buttons, reading each one's live rectangle. *Pane tree*: every layout is a tree of panes; each pane has a parent pointer and a linked list of children. Pane field offsets come from NSMBW-Decomp's `lyt_pane.h` and match what `SetPane`'s translated body reads. For now a button is any shown pane named like the selected one with its digits changed (`P_SBBase_01` -> `P_SBBase_00`..`05`), plus a pair table for names that differ (`P_yesBase_00` / `P_noBase_00`).
- The debug overlay (`NSMBW_DEBUG_MENU_CURSOR=1`) now outlines every button in yellow, fills the one under the mouse, and logs `mouse over <pane>`. `NSMBW_DEBUG_MENU_MOUSE=<x>,<y>` fakes the mouse position (window pixels) for scripted runs.

**What broke**
- The hover dropped to "nothing" for a moment at every cursor move. `dSelectCursor_c::Cancel` empties the slot's copied name while the button-change animation plays, and my liveness check compared the pane's name against that copy. The check now keeps the last name for 0.75 s after the slot goes off. Leftover risk: for up to 0.75 s after a menu closes, its freed panes can still be read (logged `mouse over P_1_00` once as the title menu closed).
- My test script passed `-EnvVars @(...) + $Extra`, which PowerShell reads as separate arguments, so the fake mouse never reached the game in the first run.

**What I learned**
- The digit rule finds the world-map menu (`P_SBBase_01`..`05`, with 00 hidden and our Options clone 05 in the tree before 04) and the yes / no window, but over-matches elsewhere. File select returned `N_dateFile_00` and `_01` with the same rectangle, and the title's player-count screen returned `P_1_00` / `P_1_01` and so on in pairs. Each menu needs its own list of buttons: step (d)'s table.
- The unselected yes / no button is smaller than the selected one (the game grows the selected button), and the live rectangles follow that.

**Evidence** (portable copy, 640x480 window, map menu -> Save -> right / left)
- `portable_lives/nsmbw_mm16x9.log`: `slot 4 buttons: *P_SBBase_01 ... P_SBBase_02 ... P_SBBase_03 ... P_SBBase_05 ... P_SBBase_04` and `slot 0 buttons: *P_yesBase_00 (-4,-147)-(187,-88) P_noBase_00 (-176,-144)-(-7,-91)`, with the `*` following each move.
- `shots/mm16x9/mm16x9_s045_0.png`: all five map-menu buttons outlined on their edges. `shots/mm16x9/mm16x9_s095_0.png`: both yes / no buttons outlined, Don't Save filled under the fake mouse.
- `nsmbw_mm21x9.log`, `nsmbw_mm4x3.log`: `mouse over P_noBase_00` with the fake mouse on Don't Save at each ratio.

**What's next**
- Step (c): the input driver. When the mouse is over a button that isn't selected, send the d-pad step towards it and wait for the cursor to come back on. When it's over the selected one, a click sends 2 / A. Test it with the fake mouse.

## 2026-12-09 — RecompLauncher support

**What I did**
- Added `recomplauncher.json` at the repo root. RecompLauncher reads it from a release zip and can then set the game up for the player (Easy Setup), show our settings on the game's page, and back up saves. `package_nsmbw.ps1` copies it into every zip.
- `NSMBWCompiled.exe --prepare --game=<disc image>` (`RunPrepare`, `nsmbw_launcher_setup.cpp`): the setup window's disc extraction without any window. It prints `progress <0-1> <text>` lines, or `wrong-input game <reason>` for a disc we don't support. With no image, or the same one as before (`disc\source.txt`), it prints `Already built` and stops, because RecompLauncher runs it again after every release.
- `RECOMPLAUNCHER_DATA` (an environment variable RecompLauncher sets) replaces `%LOCALAPPDATA%\WiiCompiled` as the user-data folder, ahead of `portable.txt` (`ApplicationDataDirectory`, `runtime_config.h`). `nsmbw_data\` and `disc\` stay next to the exe.
- `RECOMPLAUNCHER=1` turns off the update check and the finishing of an interrupted update.
- The disc swap now removes `sys\` first and puts it back last, so an extraction cut off half-way can't pass for a complete disc.

**What broke**
- Nothing new. Found on the way: the game crashes at start from a folder with an accent in its path (docs/issues.md, open items). v0.3.1 does the same.

**What I learned**
- Moving the user-data folder means an existing player who updates inside RecompLauncher starts on an empty save. RecompLauncher's rules forbid copying the old files over, so README's FAQ says how to do it by hand.

**Evidence** (release build, copy outside the repo, the developer's own disc images)
- Schema check: no errors. `--prepare`: PAL and USA images work, also from a path with an accent; Mario Kart Wii, a missing file and no image are refused with a reason; a run killed while extracting, and one killed during the swap, both recovered on the next run; a second run says `Already built`.
- With RecompLauncher's two variables set, the game booted through to the opening movie, wrote only to `recompdata\` and `nsmbw_data\`, left the real `%LOCALAPPDATA%\WiiCompiled` untouched, and logged `check skipped` against a fake 9.9.9 release. Without them it stayed on `UserData\` and saw the fake release as before.
- Not tested: RecompLauncher itself, Proton, the settings and saves pages, the USA and compat DLLs (the ones on disk predate the `RECOMPLAUNCHER_DATA` change).

**What's next**
- Rebuild all four DLLs before the next release.
- A Linux build needs its own `--prepare` and its AppImage listed in `recomplauncher.json` before it is released.

**Merged onto main 2026-12-12**, after PRs #25-#33, apart from the HUD and menu-mouse work still in progress. The launcher's new argument parser (#28) refused unknown options, so `--prepare` and `--game` were added to it; `--prepare` with `--disc` or `--setup` exits 2. #28 also moved the setup window's image import into the user-data folder (`discs\images\`); `--prepare` keeps extracting into `disc\` next to the exe, because `recomplauncher.json` checks `{install}/disc/sys/boot.bin` and opens `{install}/disc`. The extraction root is now found with #28's `FindNsmbwDiscRoot`. Re-checked after the merge (P1 build of this branch, portable copy): `--prepare` with no disc and no image exits 1; a Mario Kart Wii `.rvz` gives `wrong-input game ... RMCE01`; `--prepare --disc x` exits 2; the PAL `.rvz` prints progress lines and `Ready to play`, then `Already built` with and without `--game`; killing it 0.4 s and 1.2 s into an extraction left `disc_extracting\` and no `sys\boot.bin`, and the next run finished cleanly. With `RECOMPLAUNCHER=1`, `RECOMPLAUNCHER_DATA` and a fake 9.9.9 release: `check skipped`, Config.toml, NAND and mods written only to that folder, the game reached the world map. Without them the same fake release was reported as an update. `va_codemod.py --check` and `--shared --check`: 0 files each. Not tested: RecompLauncher itself, an accented path, the USA and compat DLLs.


## 2026-12-12 — Merged PRs #25-#33 (HodgkinsStudios): other game versions, disc import, audio DMA, first-launch menu sound

Contributed by HodgkinsStudios in PRs ral1009/NSMBWiicompiled#25-#33. The code, the version maps and audits, and the play-testing claims below are theirs; this entry records what was reviewed and re-checked on the developer's PC before the merge (Claude, at the developer's request).

**What HodgkinsStudios did**
- #25: Linux launcher: disc images imported into their own folders, extraction reused for the same unchanged image, cancel, typed disc path, `game_library.h` (loader with a clearer missing-export error), absolute-only XDG paths, 21 launcher tests.
- #26: audio DMA re-reads its descriptor every block (issues.md 2026-12-12).
- #27: the first-launch options menu plays no guest sounds and does not pause the game's sound (issues.md).
- #28: USA rev 2 (E2) build; the same disc import for the Windows launcher, with Cancel; `--disc` / `--setup` launcher arguments; `nsmbw_disc_revision.h`; `build_nsmbw_linux.sh` (root, E2 only); translator `.S` data blobs that assemble on either OS (`#ifdef _WIN32` sections); a stricter `#embed` probe for Clang versions that sign bytes; `ctest` in the Linux CI job.
- #29-#33: Japan rev 2, PAL rev 2, Korea, Taiwan, Japan rev 1, each with a bounded `d_basesNP` BSS correction to the community address map, checked against the original relocations by per-version audit scripts; Japanese, Korean and Traditional Chinese language and font folders; RVZ input for the Linux build driver.
- They report 100% completion, minigames, multiplayer and saves on every version on their Windows and Linux PCs, using their integrated branch, not each PR as merged.

**Checked here before merging**
- Read every change outside the Python audit tools. Shared-code edits are no-ops for P1 and E1: the `NSMBW_VA_PAIR` sums in `nsmbw_p1_character.cpp` and the `- 0x4EF8` GX pointer collapse to the same addresses, and `gen_version_tables.py E1` run before and after the merge wrote identical address ranges and tokens (only `native_scan/` text differed, every differing address equal).
- Merged all nine into a separate worktree in order; no conflicts. `va_codemod.py --check` 0 files; `--shared --check` reports `riivolution.cpp`, which is already on main before these PRs.
- Translator tests 570/570. The PRs' Python tests pass on Windows except three that drive `build_from_disc_linux.py`, which stops on non-Linux hosts; those now skip there.
- Fresh P1 translation outputs (`generate-nsmbw-data-init` with the new `.S` writer, shards 40,975 functions), P1 build: no warnings in changed code. Self-test from a portable copy, 150 s: BOOT -> RESTART_CRSIN -> CRSIN -> title -> GAME_SETUP -> MOVIE -> WORLD_MAP -> CRSIN -> level -> WORLD_MAP, no crash; screenshots show the opening movie and the W1 map. Audio 666-667 blocks per 2 s (100% of real time), backlog under 0.1 s.
- `NSMBW_FIRST_LAUNCH_OPTIONS=1`: `[menu] opened: first launch`, closed with Escape, then the game played on to a level.
- Launcher: `--bogus` exits 2, `--disc` on a missing path exits 1; `--disc` with the PAL `.rvz` extracted and reached the title in 10 s, and later runs reused the same folder; a Mario Kart Wii `.rvz` was refused with `dvd_root` unchanged and its staging removed.
- E1 built from the merged tree too (fresh data init and shards from the regenerated E1 tables). `--disc` with the USA rev 1 `.rvz`: `disc: USA - revision 1`, then the same scene path to a level and back to the map, no crash.

**What I changed on top**
- `nsmbw_product.cpp`: E2's disc-ID revision byte was 1; now 2 (issues.md).
- `discs/images` built as `"discs" / "images"` in both launchers (the saved Windows path had a lone `/`).
- `.gitignore`: dropped the contributor's personal patterns (their zip names and test folders), kept the ones the build scripts produce.
- Folded `docs/E2_SUPPORT.md` and `docs/REGIONAL_SUPPORT.md` into `docs/BUILDING.md` ("Experimental versions"), per the one-plan-doc rule; README, CLAUDE.md, futureplans section 3 and the credits updated.

**What's not verified**
- None of E2, P2, J1, J2, K, W was built or run here: the developer has none of those discs. Linux was not run (no Linux machine). The Windows import's Cancel button was not pressed. Audio was not listened to.

**What I learned**
- A version table can be checked without a disc of that version: regenerate the known version's tables before and after and diff them. Only an unchanged E1 output shows the new macros did not move E1.
- The new per-version macros nest (`NSMBW_BY_J1(NSMBW_BY_W(NSMBW_BY_K(...)))`), one level per version. They work, but one table per value (P1, E1, E2, ...) would be easier to read and review as versions are added.

**What's next**
- Someone with each disc runs the merged tree before any version is packaged (futureplans section 3).
- (Done the same day: RecompLauncher's `--prepare` was merged into the new parser; see the 2026-12-09 entry.)

## 2026-12-12 — Mouse in the game's menus, step (c): the mouse moves the cursor and presses buttons

**What I did**
- `runtime/src/product/nsmbw_menu_mouse.cpp` now drives the game's menus from the mouse (opt-in with `NSMBW_MENU_MOUSE=1` at this point; on by default later the same day). The mouse never writes a menu's selection: it sends player 1 the presses a player would make, added to the bound controls in `NsmbwControlsReadWpad` (`nsmbw_controls.cpp`), the same place `NSMBW_TEST_INPUT` adds its presses. So each menu keeps its own sounds, animations and rules.
- Split across two threads. The render thread sees the mouse: positions from ImGui, clicks / right clicks / wheel from SDL events, which `nsmbw_options_menu.cpp` now forwards while F10 is closed. It turns them into events: "moved onto button X", "clicked X", "back", "wheel". The game thread, once per game frame, acts on them:
  - **Towards a target button:** one d-pad step, in the direction of the target's centre from the selected button's centre (the larger of the two distances picks the axis). Then wait for the cursor to come back on a button (it is off during the button-change animation, step (a)), and decide again.
  - **Click:** once the target is the selected button, press 2.
  - **Right click:** press 1. **Wheel:** up / down.
- The target is set only by moving or clicking the mouse and is dropped once reached. So a mouse left resting on a button does not drag the cursor back after the player moves it with keys or a controller.
- *Mutex*: the two threads share the event list. A `std::mutex` makes each side wait while the other is reading or writing it, so neither sees it half-changed.
- `NSMBW_DEBUG_MENU_MOUSE` is now a script: `x,y[@seconds after the first world map][!|?]` entries joined by `;`, where `!` clicks and `?` right-clicks.

**What broke**
- Nothing in the game. The scratchpad that held the test scripts had been cleared since step (b), so I wrote them again.
- (Restored 2026-12-12: this entry was lost when another session rewrote this file the same day.)

**Evidence** (portable copy, 16:9, 640x480 window; only the + that opens the world-map menu is scripted with `NSMBW_TEST_INPUT`)
- First run: `fake mouse (320,216) click` -> `step 0x1 from P_SBBase_01 towards P_SBBase_03 (1)` -> `(2)` -> `press 2 on P_SBBase_03`; the Save? window opened; `fake mouse (224,333) click` -> `step 0x8 from P_yesBase_00 towards P_noBase_00` -> `press 2 on P_noBase_00`; the game returned to the map. The later right click sent nothing, as designed, because no menu was open.
- Second run: hover only over Title Screen: four `step 0x1` lines, then `drop target P_SBBase_04: reached`, with no press. Then a right click: `press 0x200 (back)`, and the map menu closed.
- Not tested then: the real mouse (SDL event path), the wheel, 21:9 and 4:3 with the driver (its hit test was checked at all three in step (b)), the menus where the stand-in button rule over-matched (file select, the title's player count).

## 2026-12-12 — Mouse in the game's menus, step (d): a button list per menu

**What I did**
- Only two of the game's menus are decompiled (pause, yes / no), so the others' buttons were read from the running game. `NSMBW_DUMP_MENU_PANES=1` logs every shown pane of a layout (name, depth, rectangle) the first time the cursor is in it. Scripted presses then walked each menu to see which pane the cursor goes to on each button.
- `runtime/src/product/nsmbw_menu_mouse.cpp`: the step (b) stand-in rule (same name, other digits) is replaced by a table. A menu is recognised by the selected pane's name; only shown panes count. A menu not in the table gets no mouse driving and logs `no menu table entry for <pane>`.

| Menu | Buttons (left to right / top to bottom) |
|---|---|
| World-map menu | `P_SBBase_01` Star Coins, `02` Add/Drop, `03` Save, `05` Options, `04` Title Screen (00 hidden) |
| Pause window | `P_SBBase_00` Continue, `03` Options, `04` Restart, `02` Exit (same entry as the map menu) |
| Yes / no windows | `P_yesBase_00`, `P_noBase_00` |
| Title > player count | `P_1_00`, then `P_2_01`, `P_3_01`, `P_4_01` (the cursor uses the `_01` copies for 2-4) |
| World map > Items | `P_buttonBase_00`, `01`, `02`, `06`, `04`, `05`, `03` |
| File select | `N_dateFile_00` in each of three layouts |

- File select needed something new: each save file is its own layout, and all three panes are named `N_dateFile_00`. The other two files are found through the game objects that own the layouts. The object list is the same execute list `nsmbw_controls.cpp` walks; each object's profile number is at +8. The object holding the selected layout's root pointer is profile 724, with the pointer at +0x94. The same offset in the other profile-724 objects gives the other files' roots.

**What broke**
- First file-select test: hovering the left file logged "reached" at once, and clicking the right file pressed 2 on the centre file, starting the wrong save. The driver compared buttons by name, and the three files share one. It now compares the pane itself: the event carries the pane's address, checked against the pane `SetPane` recorded for the slot.
- Add/Drop Players doesn't use the shared cursor at all: it marks the player with its own arrow, and no cursor slot turns on. Menus like it need separate handling (a plan risk, now confirmed for this one).

**Evidence** (portable copy, 16:9, fake mouse)
- File select (`NSMBW_DEBUG_MENU_MOUSE_SCENE=10`): hover the left file -> `step 0x8`, reached, no press. Click the right file -> `step 0x4` x2, `press 2`, and the player-count screen opened.
- Player count: click "3" -> `step 0x1` (to `P_2_01`), `step 0x4` (to `P_3_01`), `press 2`, and the window slid away.
- Pause (in 1-1): hover Exit -> three `step 0x1` through Options and Restart, reached. Click Continue -> three `step 0x2`, `press 2`, and the cursor went off as the window closed.
- Items: hover the fifth item -> `step 0x4` x2 from where the cursor was, reached. Right click -> back, and the cursor went off.
- In the Items runs the cursor also moved right with no driver step logged. *Corrected later the same day:* this was the self-test's screen-right tap every 120 ticks on the map. It continues while parked (`NSMBW_AUTO_PRESS_STOP_SCENE` stops only its 2 / A presses) and is written straight into the remote data, so `NSMBW_LOG_CONTROLS` never shows it. It was not real input and not the game. `NSMBW_AUTO_PRESS_NO_MAP_TAPS=1` now turns the taps off.

**Not covered yet**
- Select World (−) showed no cursor (not reached, or its own highlight). Not checked: continue / game over, hint movies, Free Mode and Coin Battle course lists, character select, the title's "press 2", and 21:9 / 4:3 runs of the driver.
- The driver is still opt-in (`NSMBW_MENU_MOUSE=1`); turning it on for everyone is the developer's call.

## 2026-12-12 — Mouse in the game's menus: on by default

**What I did**
- The developer decided to turn the mouse driver on for everyone now. Menus not in the table are left alone, so the risk is limited to the six that were tested. `DriverEnabled()` in `nsmbw_menu_mouse.cpp` now returns on, with two exceptions. `NSMBW_MENU_MOUSE=0` turns it off. Self-test runs (`NSMBW_AUTO_PRESS_SELFTEST`) leave it off unless `NSMBW_MENU_MOUSE=1` or a fake-mouse script asks for it, so a real mouse resting over a test window can't add presses to a test.
- The log's first `[menu-mouse] mouse in the game's menus: on / off` line says which applies.
- README: a "Mouse in menus" feature line, and a known issue listing the menus that still need keys or a gamepad, plus the opt-out.
- The pointer stays visible while it moves: `settings_overlay.cpp` hides it only after a pause in mouse activity.

**Evidence** (portable copy, 20 s each)
- No variables: `nsmbw_mmdef.log` says `on`. Self-test: `nsmbw_mmself.log` says `off`. `NSMBW_MENU_MOUSE=0`: `nsmbw_mmoff.log` says `off`.
- The menus' behaviour was verified in the step (c) and (d) runs above (fake mouse, 16:9). Not yet tried with a real mouse.

**What's next**
- The developer tries it with a real mouse. Then the remaining menus: Add/Drop and character select (their own arrows), Select World, the course lists, continue / game over, hint movies, and "click anywhere" screens (step (e)).

## 2026-12-12 — Mouse in the game's menus: faster stepping

**What I did**
- The developer asked for the mouse to reach the right button with no delay. Two parts of the delay were removed:
  - **The driver's own waits** (`nsmbw_menu_mouse.cpp`). A step is now held for 1 frame (the old `Hold` actually held 3: the frame that started it plus its 2-frame counter), followed by one release frame so the next press counts as new. The next step is decided on the first frame the cursor is on a new button, not 2 frames later. A click presses at once instead of after 4 stable frames. A step the menu ignored is retried after 12 frames instead of 30.
  - **The menu's button-change animation.** Each step makes a menu wait for its layout's animation (`dYesNoWindow_c::executeState_ButtonChangeAnimeEndWait` waits for `!mLayout.isAnime(-1)`). `isAnime` is a leaf the translator inlined into 42 callers, so it can't be overridden. Instead, while a step is in flight, the running one-shot animations of the layouts involved get their frame counter moved to one frame before the last. The game's own `LytBase_c::AnimePlay` then plays the last frame (so the buttons get their final pose) and ends the animation on the next update. Looping animations are left alone. *Frame counter*: `m2d::FrameCtrl_c`, each animation's current frame, end frame and speed.
  - Offsets from the translated code: `LytBase_c` root pane +32 (`getRootPane` 0x80007220), animation groups +388 (40 bytes each, `AnimePlay` 0x800C9650), playing flags +392 and count +400 (`isAnime` 0x800C9700); `FrameCtrl_c` end +4, current +8, rate +16, flags +20 (`isStop` 0x80163930). A layout's `LytBase_c` is found by looking for its root pointer in the live game objects.
- `NSMBW_MENU_MOUSE_NO_SKIP=1` turns the animation skip off, for comparison.

**Evidence** (portable copy, 16:9, fake mouse; game-frame numbers now in the driver's log)
- Star Coins -> Title Screen in the world-map menu, 4 steps: 20 frames with the skip (steps at 1982, 1987, 1992, 1997, reached 2002), 32 frames without (1976 ... 2008). Two steps + press: 10 vs 16 frames. The yes / no window's one step + press: 5 vs 8 frames.
- `shots/mm16x9/mm16x9_s080_0.png`: after skipped steps, Options is selected (green, grown, corner cursor) and Title Screen is back to its normal orange.

**What I learned**
- About 5 frames per step is the floor for moving the cursor through the menu's own inputs. The menu sees the step, starts its animation, needs one update to play the last frame and one to end it, and then takes input again. Going below that means writing each menu's selection directly (per-menu reverse engineering, and the in-between buttons' sounds and animations would be skipped).

## 2026-12-12 — Mouse in the game's menus: jump straight to the button

**What I did**
- The developer asked for no delay at all. Moving through the menu's inputs costs about 5 frames per button (previous entry), so each menu now jumps. The driver still sends one d-pad press. That menu's own selection code, where it works out "current ± 1", takes the mouse's target instead, through `NsmbwMenuMouseTakeJump(menu)`. The menu then makes one change from the old button to the target, with its own sound, off / on animations, state change and rules. Only the buttons in between are skipped.
- The target is set by the driver on the frame of its press and dropped on the next frame if no menu took it, so it can't redirect a later key or controller press. A menu without a jump still steps.
- Where each menu decides the new index. The index fields were found with a new test dump, `NSMBW_DUMP_MENU_INDEX=1`: on each cursor move, it logs the small-integer words that changed in every menu-type game object. The deciding function for each was found with `NSMBW_WATCH_WRITE_CALLS` on that field.

| Menu | Index field | Function | Change |
|---|---|---|---|
| World-map menu | profile 693 +0x268 (`mNext`) | 0x8077B010, already our copy | `Step()` in `nsmbw_map_options.cpp` returns the target |
| Pause | `mNextButton` +644 | 0x800D0CF0, already native | target replaces ±1 in `nsmbw_pause_options.cpp`, before the Exit / ambush-course checks |
| File select | profile 725 +0x2A4 (0 left, 1 centre, 2 right) | 0x80783C10 | new copy `nsmbw_mouse_file_select.cpp`, EDIT at 0x80783D54 |
| Player count | profile 700 +0x26C (0..3) | 0x807AC7A0, already our copy | EDIT at 0x807AC860 in `nsmbw_p1_character.cpp` |
| Items | profile 695 +0x8A0 (0..6, screen order) | 0x807B0F00 | new copy `nsmbw_mouse_stock_item.cpp`, EDIT at 0x807B1034; only items with stock (count at +2228 + 4 * index, the game's own rule) |

- Yes / no has two buttons, so a step is already a jump.
- The jump's index is worked out on the render thread from the table: by name for the map menu, pause and player count (the map menu and pause share pane names and are told apart by cursor slot, 4 vs 0), and by position left to right for file select and Items.

**What broke**
- First build: a duplicate `func_807AC7A0`. `nsmbw_p1_character.cpp` already overrides the player-count function (every player picks a character), so the EDIT went there instead of into a second copy.
- An Items test seemed to show the menu walking the cursor back to the Star after a jump. It was the self-test's map tap (see the correction above). With `NSMBW_AUTO_PRESS_NO_MAP_TAPS=1` the cursor stays where the jump put it.

**Evidence** (portable copy, 16:9, fake mouse; `jump request` / `jump taken` / `reached` in the driver log)
- File select: left -> right file (2 away) in 5 frames, one change; click on the centre file: one change, then 2.
- Player count: 1 -> 4 (3 away) in 4 frames, was 12; click on 2: one change, then 2.
- World-map menu: Star Coins -> Title Screen (4 away) in 5 frames, one change. `shots/mm16x9/mm16x9_s075_0.png`: Title Screen highlighted, the others normal.
- Items: Star -> Mushroom (6 away) in 4 frames. `shots/mm16x9/mm16x9_s110_0.png`: Mushroom highlighted, Star back to normal.
- Pause (1-1): Continue -> Exit (3 away) in 4 frames; click on Continue: one change, then 2.
- Not tested: the USA build (tables regenerated, not built), 21:9 / 4:3, a real mouse, Items with an empty slot.

## 2026-12-17 — Level timer and death counter stack in the picture's top corners

**What I did**
- Developer report: the HUD overlay from 2026-12-02 was broken at 21:9 and when a switch was turned off and back on. Asked for it to be positioned from the screen's corners and to stack in the top-right and top-left corners.
- The level timer now stacks top-right, right-aligned to where the clock's number ends. It takes the clock's place only when the served layout left that place to it; otherwise it goes on the first row under the game's score and clock. The death counter moved to the top-left. With the lives row kept for it, it shows one entry per player there; otherwise it shows one total on the first row under the coins and Star Coins.
- Both draw on a canvas the shape of the running picture (`nsmbw_hud_slots::HudCanvas`) and measure x from its left or right edge. Rows are decided by the HUD layout actually served for the course (`NsmbwHudServedMask` from nsmbw_layout_patch.cpp; the mask bits now live in `nsmbw_hud_slots.h` for both sides), not by the current switches.
- Tests in a separate copy, `build_nsmbw\portable_hud` (another session tests in `portable_lives`).

**What broke** (root causes, issues.md 2026-12-17)
- The default canvas is always the centred 16:9 area, and our x positions were fixed numbers measured at 16:9, so at 21:9 the overlay stayed in the middle while the game's HUD follows the picture's edges.
- The rows followed the F10 switches immediately, but the HUD layout only changes at the next course load, so a mid-course change drew the timer over the score.

**Evidence** (`build_nsmbw\shots\`)
- 21:9, normal HUD (`uwA`): deaths under the Star Coins at the left edge, timer under the clock at the right edge.
- 21:9, Infinite lives + Unlimited time (`uwB`, mask 0x63): P1's badge and count in the lives row, timer in the clock's place, score moved left.
- 21:9, course started with Unlimited time and no timer (mask 0x02, score alone at the right edge), timer switched on in F10 mid-course (`uwToggle_before` / `uwToggle_after`): the timer appears on the row under the score.
- 16:9 (`ar169`): unchanged from before.

**What I learned**
- *Served state vs settings*: anything drawn next to a part of the game that only changes at a load (here the HUD layout) has to follow what was loaded, not the setting, or the two disagree until the next load.

**What's next**
- (Done the same day.) 4:3: the game's 4:3 mode draws its HUD larger, measured from the picture's top corners. Measured from `ar169` / `ar43` in the same 640x480 window, by scanning for the gold coin pixels and the white digits: the score, coin and Star Coin rows sit 1.133 / 1.133 / 1.131 times as far above the centre (in canvas units: 140.1 -> 158.7, 114.5 -> 129.7, 90.3 -> 102.1), the Star Coins are 80 px wide instead of 69, while the coin icon's left edge (x 37 / 38) and the end of the clock's digits (614 / 616) stay put. `nsmbw_hud_slots::Scale()` is 1.133 in 4:3 mode: rows, sizes and left insets are multiplied by it, the right inset is not. Where 1.133 comes from in the game's code is not known; it is a measured constant. Verified `ar43b` (normal HUD: timer under the clock, deaths under the Star Coins, digits the score's size) and `ar43c` (mask 0x63: P1's deaths in the lives row, timer in the clock's place, the score just left of it). Not tested: 4:3 mode in a 16:9 window (`NSMBW_KEEP_WINDOW=1` with a 1280x720 config still opened 640x480).
- Still not tested: two players, collecting coins with coins hidden, the USA build.

## 2026-12-17 — Mouse in the game's menus: Free Mode / Coin Battle, and a survey of the rest

**What I did**
- The developer asked for the remaining menus. They fall into two groups: menus that use the shared cursor (only table entries needed) and screens that draw their own highlight (each needs its own design). This entry covers the first group and the survey of the second.
- File select's **Free Mode** (`W_multiButton_00`) and **Coin Battle** (`W_multiCoin_00`) buttons are in the file-select manager's layout (profile 725), not in the files' layouts (profile 724). Menu entries can now name the game-object profiles whose layouts hold their buttons (`layoutProfiles`, `RootsOwnedBy`, which reads each object only up to the next object's start). The jump indices are 3 and 4 (the file-select EDIT now allows up to 4).
- Free Mode / Coin Battle's **multiplayer count** (`P_2_02`, `P_3_02`, `P_4_02`): steps only. It did not take the player-count jump, so its selection is another function, not found yet.
- The Free Mode **course list**: a 5 x 2 grid of course cards (`N_courseInfo_00`), each its own layout, owned by MULTI_COURSE_SELECT_CONTENTS objects (profile 739, root pointer at +0x90). Steps only.
- New test dump: `NSMBW_DUMP_PROFILE_LAYOUTS=<profiles>` logs a layout of those profiles each time its root turns visible. It's for screens without the shared cursor, whose objects exist from the scene's start. Profile numbers follow `d_profile.hpp`'s order (line - 3): WORLD_SELECT 689, WORLD_SELECT_GUIDE 690, COURSE_SELECT_MENU 693, NUMBER_OF_PEOPLE_CHANGE 694, STOCK_ITEM 695, SELECT_PLAYER 700, MULTI_COURSE_SELECT 701, DATE_FILE 724, FILE_SELECT 725, CONTINUE 726, MODEL_PLAY_MANAGER 729, CHARACTER_CHANGE_SELECT_BASE..INDICATOR 735-738, MULTI_COURSE_SELECT_CONTENTS 739, GAMEOVER 9.

**Evidence** (portable copy, 16:9, fake mouse)
- File select: centre file -> Coin Battle, Coin Battle -> left file, left file -> Free Mode, each one change (`jump taken: menu 3 index 4 / 0 / 3`); the click on Free Mode opened the multiplayer count.
- Multiplayer count: `P_2_02` -> `P_4_02` in two steps of 4 frames, and back.
- Course list (reached with a scripted player 2 joining): 1-1 -> 7-1 by right, right, down, right, and 7-1 -> 4-5 by up, right; about 7 frames a step, and some steps dropped by the menu and resent after 12 frames.

**What I learned (the screens without the shared cursor)**
- **Add/Drop Players, the Free Mode join screen and character select** are one card per player: a CHARACTER_CHANGE_SELECT_BASE layout each (profile 735, `N_CCButton_00` / `W_buttonEntry_00`), with an arrow (737), contents (736) and indicators (738), under NUMBER_OF_PEOPLE_CHANGE (694). Mouse plan: player 1's card only; click = 2 (OK / join), wheel or left / right of the card = change character, right click = 1.
- **Select World** is a 3D ring of islands; its 2D layout (profile 690) has only the guide text and prompts. Mouse plan: no button rectangles; clicking left or right of the front island turns the ring, clicking the front island picks it, and the wheel turns it.
- Not reached yet: the hint-movie list (MODEL_PLAY_*), continue / game over.

**What's next**
- The card screens, then Select World, then the hint list and continue / game over. A jump for the course list (each step costs 7-19 frames).

## 2026-12-17 — Mouse in the game's menus: card screens and Select World

**What I did**
- **Removed 2026-12-18:** the developer found the card-screen handling below "completely broken" and asked for it to be taken out. `PlayerOneCard`, `FeedCardScreen` and the profile-735 constant are gone from `nsmbw_menu_mouse.cpp`; with no shared cursor, only Select World is handled now. What was broken wasn't specified and wasn't investigated. The tests below passed with the fake mouse only, and that wasn't enough to show it works for a real player. Add/Drop Players and character select need keys or a gamepad again.
- **Card screens** (Add/Drop Players, the Free Mode / Coin Battle join screen, story mode's character select): one card per player, each a CHARACTER_CHANGE_SELECT_BASE layout (profile 735) shown only while the screen is open, with the card pane `N_CCButton_00`. There is no shared cursor, so the mouse sends player 1's own presses for player 1's card (the leftmost):
  - **Click on the card:** 2 (OK / join).
  - **Click just left or right of it, where the arrows are:** left / right, which changes the character.
  - **Wheel:** up = left, down = right.
  - **Right click:** 1.
- After player 1 confirms, its card layout is hidden (the character stands there with Drop under it) and a second 2 closes the screen. So player 1's place is remembered while any card is still shown, and a click there sends that 2.
- **Select World**: a 3D ring of islands with no buttons; its 2D layer (WORLD_SELECT_GUIDE, profile 690) has only the title, prompts and world number. While that layer shows:
  - **Click on the front island** ((-100,-190)-(100,20) in layout units, measured from a 16:9 screenshot): 2.
  - **Click left or right of it:** left / right, which turns the ring.
  - **Click on the Back prompt, or right click:** 1.
  - **Wheel:** turns the ring.
- These go through the driver's press queue (`EventKind::Press`), like back and wheel. `NSMBW_DEBUG_MENU_MOUSE` entries can now end in `u` / `d` (wheel up / down).

**Evidence** (portable copy, 16:9, fake mouse)
- Add/Drop: opened by clicking it in the map menu (one jump, then 2). A click right of player 1's card, wheel down / up and a card click changed the character and confirmed (`card screen: player 1's card (-212,-144)-(-117,92), press 0x4 / 0x8 / 0x100`). A second click on the same place closed the screen, and the map showed Luigi as player 1 (`shots/mm16x9/mm16x9_s110_0.png` of that run).
- Story character select (file -> "1" by mouse): the card was found at the centre, (-48,-144)-(48,92); two wheel-downs changed the character (screenshot: Yellow Toad, arrows both sides).
- Select World: right, right, wheel up (left), then a click on the front island; a new world-map scene was created and World 2 loaded (World 1 + 2 - 1).
- Not tested: the Free Mode join screen with the mouse (same layout), 21:9 / 4:3 for Select World's fixed front-island area, real mouse.

**What's next**
- The hint-movie list and continue / game over (not reached in tests yet); jumps for the course list and the multiplayer count.

## 2026-12-18 — Mouse buttons as bindable controls

**What I did**
- The developer asked for mouse buttons to be mappable. In `runtime/src/product/nsmbw_controls.cpp` they are five new keyboard-side control names: `mouse_left`, `mouse_right`, `mouse_middle`, `mouse_x1`, `mouse_x2` (the side buttons). They work in any key slot, alone or in a combination with keys, and belong to whoever plays on the keyboard.
- **State:** a button counts as held from SDL's button-down event to its button-up event. `HandleEvents` records them on the window's thread; `ReadWpad` reads them on the game thread through a `std::atomic`. *Atomic*: a variable two threads can read and write without a lock, each seeing a whole value. Losing window focus clears them, since the release would never arrive.
- **Rebinding:** a key slot's capture (Options > Controls) also accepts a mouse click. The click on the slot that starts the capture belongs to an earlier batch of events, so it isn't captured itself.
- **Labels:** the controls screen draws them as LMB, RMB, MMB, M4, M5 (no icons: Kenney's pack, which our glyphs come from, isn't on this PC).
- **Mouse in menus:** a mouse button bound to an action in the current context (course / map / menu) is ignored by the menu-mouse driver (`NsmbwControlsMouseButtonBound`), so one click doesn't both press the action and click a menu button.

**What broke**
- First build: my new export sat outside the `nsmbw_controls` namespace, so its names were undeclared (a compiler error); fixed with `using namespace nsmbw_controls;`, as the other exports there do.
- Not a code problem: two sessions built `build_nsmbw` at once (~80 clang processes); the developer asked to close them. Builds are now one session at a time, capped with `-- -j 8`.

**Evidence** (portable copy `portable_lives`)
- With `map.enter.key = z,mouse_middle` in its `nsmbw_controls.ini`, a middle click posted to the game window (`WM_MBUTTONDOWN` / `UP`, which works without focus) while parked on the world map: `p1 scene=3 context=map ... actions=0x0100`, then the course intro and the course were created. No self-test press happened in between. The file was restored afterwards.
- 2026-12-19: the developer bound a mouse button in Options > Controls and confirmed it works ("It works"). Still not checked individually: the menu driver skipping a bound button, the side buttons.


## 2026-12-18 — HUD switches apply live, mid-course

**What I did**
- Developer question: why does a HUD switch need the course restarted? Because the switches worked by serving a modified copy of the HUD layout file (`Layout/gameScene/gameScene.arc`), and the game reads that file once, when the course starts. Asked to make it live.
- `runtime/src/product/nsmbw_hud_live.cpp` replaces the file copies. Every frame, on the game thread (called from `nsmbw_practice.cpp`'s tick), it finds the game's course HUD in memory and sets the parts directly: each pane's visible flag (bit 0 of the byte at +0xBB) and its position (+0x2C / +0x30), the same hides and moves as before.
  - *Finding it*: the HUD is a game object of profile 708 (GAMEDISPLAY). The code walks the game's list of live objects (0x80377D34) for it, then finds the pointer in it to the layout's root pane (a pane named "RootPane" with no parent, whose tree contains `N_areaZanki_00`). Seen in the run: object 0x81547520, root pane 0x8161A110 at +0x90. Walking the live list each frame is what keeps it from writing into a HUD that was freed when its course ended.
  - It writes each moved pane as the layout's own position plus our offset, read when the HUD is first found, and only re-shows a part it hid itself, so anything the game shows or hides on its own is left alone.
- The timer and death counter read the mask applied that frame (`NsmbwHudAppliedMask`), so they always match the HUD on screen.
- The HUD part of `nsmbw_layout_patch.cpp` is removed (the file is back to its pre-HUD contents), and so are the "Applies from the next course" notes in F10.

**What broke**
- Cutting the old code out of `nsmbw_layout_patch.cpp`, my edit also removed the three pause / map / selector functions at the end of the file. The diff against the pre-HUD version showed it, and they were restored before any build.
- My builds and the mouse session's ran in `build_nsmbw` at the same time and broke each other (clang exiting with "No error"). The developer had them stopped. We now build one at a time with `-j 8` and message each other when a build has exited.

**Evidence** (`build_nsmbw\portable_hud`, 1-1, 16:9; F10 driven by `NSMBW_OPTIONS_MENU_TEST`)
- `liveTime_before` / `_after`: Unlimited time switched on mid-course (mask 0x00 -> 0x22 in the log): the clock went, the score moved left, the timer moved up into the clock's place.
- `liveCoins_after`: Show coins switched off mid-course (0x22 -> 0x26): the coin count went, the Star Coins moved up.
- `liveCoinPick_run_2` / `_after`: with coins hidden, Mario collected 3 coins (count 61 afterwards, was 58; score +300) and the count stayed hidden; Show coins switched back on mid-course (0x26 -> 0x22): the count came back and the Star Coins moved down.

**What I learned**
- *Live objects vs files*: a layout file is only a recipe; once loaded, the game builds a tree of pane objects in memory, and changing those objects changes the screen on the next frame.

**What's next**
- The title screen also has a GAMEDISPLAY object, and the switches are applied to it too: harmless on the title (its HUD isn't shown), but the title's idle demo would show the switched HUD. Not checked.
- Still not tested: two players, Infinite lives switched mid-course with the death counter, 21:9 and 4:3 with live changes.

## 2026-12-19 — Multiplayer: map followers, Free Mode / Coin Battle character select, course-in voices

**What I did**
- Developer report, three items: no character voices entering a level when player 1 isn't Mario; Add/Drop Players doesn't update the character models on the world map; choosing player 1's character in Free Mode / Coin Battle is broken. All tested in a portable copy (`build_nsmbw\portable_mp`) with scripted presses (`NSMBW_TEST_INPUT` for players 1 and 2, the fake mouse for the file-select buttons).
- **Map followers** (`projects/nsmbw/native/nsmbw_p1_character.cpp`): the table 0x8093CDF0 is now rewritten with the same Mario <-> player-1 swap as the three start tables.
- **Free Mode / Coin Battle**: the EDIT in the Add/Drop setup copy (0x807A0DB0) that opens player 1's slot as not joined now applies in game setup too, not only on the map.
- **Voices**: not reproduced in this first pass (the game-side request looked right); found and fixed later the same day, see the end of this entry.
- Temporary diagnostics (a logging copy of `SndObjctPly` 0x8019AAB0, per-frame logs of the map's sound objects and followers) were removed again before the final build; the shard manifest was regenerated after removing the override file.

**What broke / what was found**
- *Followers are per character.* The map spawns three followers (WM_SUBPLAYER, params 1-3, 0x80902BD0). Each picks its model from 0x8093CDF0 = {0,1,3,2} by its parameter, so they are Luigi, Yellow Toad and Blue Toad, and the ones whose character is in play are shown. Log: `subs p1 m1, p2 m3, p3 m2`. Mario has none, because in the original game he is always player 1. With player 1 as Yellow Toad and player 2 as Mario, the map showed Yellow Toad alone (`mpm9_t93`). Changes among Luigi and the Toads already worked without any reload (player 2 Blue Toad -> Luigi, `mpm8_t90`), and dropping a player removed its follower (`mpm4_t76`).
- *Free Mode / Coin Battle.* The setup copy runs an inlined reset (0x800BB180) when `mGameFlag` bit 0x10 is set: player types back to {0,1,3,2}, player 1 joined. That undid game setup's "player 1 not joined" for the selector, so player 1's slot opened joined, a Mario figure was placed there, and it stayed behind the character player 1 then chose (`fm5_t62`: Luigi with Mario behind him). The pick itself did reach the level.
- *Voices.* The map plays player voices through `dWmSeManager_c` (0x801050E0), which keeps one `SndObjctPly` per character (logged characters 0 1 2 3) and picks one by the model's character byte (+337 of the model, set from the model type; player 1's map model was already fixed on 2026-11-15). Logged through the temporary copy: with player 1 as Luigi alone, and as Yellow Toad with player 2, the course-in voice (VOICE_CS_COURSE_IN 5 / _MULTI 6) was requested on that character's object and its sound stayed attached ~50-67 frames, like Mario's. So the logic plays it; nothing found that silences it. The one missing voice was the missing Mario follower's.
- Also seen: on the map's Add/Drop, player 1's open card counts as not joined, so player 2 could confirm Mario while player 1 was still Mario; player 1's Mario confirm was then refused until it moved (`mpm6_t83`). That is the rule the game uses between players 2-4, left as is.

**Evidence**
- Followers: same script before/after; after, `subs p1 m1, p2 m0, p3 m2` and Mario walks behind Yellow Toad (`mpm10_t90`, rerun on the clean build `fin1_t90`); entering 1-1 then played both course-in voices (Yellow Toad's and Mario's).
- Free Mode: screen slot states at open `0 0 0 0` (were `3 0 0 0`), Luigi alone on the 2 Players screen (`fm8_t31`, clean build `fin2_t31`), 1-1 played as Luigi + Yellow Toad (`fm7_t42`). Coin Battle: the same screen, then the arena as Luigi + Yellow Toad (`cb3_t36`).
- Not checked: voices by ear (no audio capture in the runtime), 3-4 players, USA.

**What I learned**
- *Per-character vs per-player objects:* the map's followers and its voice objects exist once per character, not per player slot, so any table that maps "the other players" to characters must leave out player 1's character, whoever that is.

**What's next**
- The developer to check voices by ear (single player as Luigi; two players with someone as Mario) and say whether the report was a different case.

**Later the same day (voices, single player)**
- The developer said the silent voice was alone as Luigi / a Toad. A temporary per-voice log in the mixer (`ax_mix.cpp`: each voice's sample peak over its first 60 frames) showed the difference: with Mario the course-in voice was mixed (peak 26475); with Luigi no voice was mixed at all, although the game had started the sound.
- Cause, from the sound archive (parsed `wii_mj2d_sound.brsar`'s sound table): `SE_VOC_{LU,KO,KO2}_CS_COURSE_IN` and `_HARD` have volume 0, Mario's 124; the `_MULTI` versions are audible for everyone. *Volume 0 in the archive* means the sound "plays" with no output, which is why the game's own logic looked right.
- Fix: `projects/nsmbw/native/nsmbw_map_voice.cpp` (structural copy of 0x801050E0) plays _MULTI for non-Mario characters. Mixer after: Luigi peak 13355, Blue Toad peak 11242. Diagnostics removed again.
- Same data problem: `PLAYER_DECIDE`, the Start Game voice our 0x807A1B60 copy plays for player 1's character, is volume 0 for Luigi and the Toads. It now plays their `CS_DECIDE_JOIN` (Luigi 882, Blue Toad 953, Yellow Toad 1023; volume 124 / 127 / 127, same sound file), which is volume 0 only for Mario - the same line recorded once per character. Mixer: Yellow Toad's 1023 mixed at peak 30735 (Mario's 803: 22428), and the map loaded after it. Scripting note: in game setup the self-test stops at file select, then the 2nd scripted press picks the file, the 3rd picks "1", and player 1's card opens ~20 frames later.
- Not changed: `GAME_OVER` (Luigi, Toads) and `CLEAR_HELPED` (Toads), also volume 0.

## 2026-12-19 — Mouse in the game's menus: course list jumps and page arrows

**What I did**
- Developer report: on the Free Mode / Coin Battle course list the cursor didn't keep up with the mouse, and the left / right page arrows weren't clickable.
- **Jump straight to a card.** The course list's key wait (`dMultiCourseSelect_c`, 0x8079AF70) and its key-repeat state (0x8079B1C0) are structural copies with one EDIT each (`projects/nsmbw/native/nsmbw_mouse_course_list.cpp`, `..._repeat.cpp`). Both call 0x807994A0, which turns the pressed direction into the next card index (+0x4F4: 0-4 top row, 5-9 bottom; the page is +1280; the previous index goes to +0x4F8). The EDIT replaces that result with the mouse's target (jump id 6), only when the game's own pick kept the page and only for a card the game itself would select.
- **Which card the mouse is on.** The index comes from the card's place in the 5 x 2 grid, with the column spacing measured from the cards (the game's 4:3 mode scales layouts). The next page's ten cards are laid out off-screen to the right and are never a target.
- **Page arrows.** They are `P_arrowL_00` / `P_arrowR_00` beside the world title, in the MULTI_COURSE_SELECT layout (profile 701). With keys the page turns when the cursor is on a row's last card and the player presses on (`NextPageBeforeButtonReturn` -> `NextPageScroll`). So a click on an arrow jumps to that row's end card, then presses that way.
- The animation fast-forward's layout lookup (`LytBaseFor`) now caches every layout instead of one; stepping across cards used to rescan every game object for each card, every frame.

**What broke / what was found**
- *Cards without a course.* A page with fewer courses (World 3's bottom row) keeps the missing cards' `N_courseInfo_00` panes shown, so the mouse targeted them. The game refused the jump, and the driver stepped right off the row's end, which turned the page. The driver now uses the game's own test (0x807994A0: one of the card's panes at +584 / +588 shown) for hover targets and for the right arrow's row end.
- *Lost page-turn press.* The press that turns the page, sent 7 frames after the jump to the row's end, was dropped every time: the menu is in its key-repeat state then. The driver now resends it (up to 4 times) while the page hasn't changed and the cursor is still on that card.

**Evidence** (16:9, portable copy, scripted fake mouse, `NSMBW_LOG_MENU_MOUSE`)
- Corner to corner (card 0 -> 9): 4 frames with the jump; 88 frames stepping before.
- Arrow clicks right, right, left, left: pages 0 -> 1 -> 2 -> 1 -> 0, four `keyWait -> NextPageBeforeButtonReturn` transitions; each turn needed one resend (`page not turned yet: press ... again`). Hovering cards afterwards jumped (cards 8 and 7 on page 0).
- Hover on World 3's missing bottom-right card: no target, no steps.
- Not checked: 4:3 and 21:9, Coin Battle's list (same class), with a real mouse.

**What I learned**
- *Double-buffered pages:* the list holds 20 card layouts, the page shown and the next one parked off-screen, and swaps them on a turn, so "every shown button" includes ten the player can't see.

**What's next**
- The developer tries it with a real mouse.

## 2026-12-19 — Death counter: a skull icon at the coin icon's size and x

**What I did**
- Developer report, with a 21:9 screenshot: the death counter looked out of place. Its icon was a small coloured player badge with a red miss mark, smaller than the HUD's icons and left of the coin icon. Asked for a skull, the other icons' size, at their x.
- `nsmbw_death_counter.cpp` now draws a skull made from shapes (`Skull`): white cranium and jaw over a dark copy grown by the outline width, with dark eyes, nose and tooth gaps. The dark is the HUD art's outline colour. It replaces both the badge and the miss mark. With two or more players, each player's skull gets a small number tag in that player's colour.
- Size and place come from the coin icon, measured in the developer's screenshot. The picture was 857 px tall (2.506 px per canvas unit). The coin is 17.6 x 20.7 units, centred 43.9 units from the left edge. So the skull is 20 units tall (`kSkullSize`), centred 6 units right of the lives icon's inset (`kCoinIconDx`, `nsmbw_hud_slots.h`). Both are scaled by the 4:3 factor like everything else.

**Evidence**
- `build_nsmbw\shots\skullA_t50.png`: 21:9 in `portable_hud`, Infinite lives + death counter, 1-1. The skull is the coin's height and in the same column, with the count beside it.
- Not checked: the total (lives shown) layout at 16:9. Its run reached the course, but the game window was behind another window when the screenshot was taken. Also not checked: two players' tags and 4:3.

**What's next**
- The developer checks it in play.

## 2026-12-19 — Mouse in the game's menus: the hint movie list

**What I did**
- Developer asked for the hint-movie list (opened by the hint block in World 1's small course, left of the start). It uses the shared cursor (slot 0) on `P_model1_00`, one in each of ten entry layouts (MODEL_PLAY_DATE, profile 731; five entries a page, stacked vertically). It is now a sibling-layout entry in `Menus()` (`runtime/src/product/nsmbw_menu_mouse.cpp`): hover steps the cursor there, click presses, right click goes back, the wheel moves up / down. The list confirms with A, not 2; `nsmbw_controls.cpp` already swaps the two while it is open, and the mouse's presses pass through that swap.
- Page arrows: `P_arrowL_00` / `P_arrowR_00` in MODEL_PLAY_ARROW's layout (profile 732). Here left / right turn the page from any entry (`dModelPlayManager_c::StateID_KeyWait -> LeftRightMoveEndWait`), so a click on an arrow just presses that way. The course list's arrow finder became `PageArrowAt(profile, point)` for both.

**Evidence** (portable_test save, scripted route: eight map taps left, 2, walk right with jumps to the block; fake mouse timed from the map)
- Hover entry 4, then 1, then 5 after a page turn, then 2: each logged `reached P_model1_00`, with one `ButtonAnimeEndWait` per entry moved. Right and left arrow clicks: one `LeftRightMoveEndWait` each. Wheel down: one entry.
- Steps only: about 17 frames per entry, and every other step press arrives while the menu is still animating and is dropped (sent 3 frames after the previous one, harmless). Not checked: 4:3 / 21:9, a real mouse, playing a movie by click.

**What's next**
- A jump for this list (as the course list's) if stepping feels slow; its index field isn't found yet.

## 2026-12-19 — Death counter: the skull is now an emoji (Microsoft Fluent, MIT)

**What I did**
- The developer found the shape-drawn skull (entry above) ugly and asked for a real emoji. I gathered nine freely licensed skull emoji on a comparison page: Microsoft Fluent Emoji 3D / Color / Flat (MIT), Twemoji (CC-BY 4.0) and OpenMoji (CC BY-SA 4.0), each also as skull and crossbones. Each sat in a mock HUD row, plain and with an outline. Google's Noto files could not be fetched. The developer picked **Fluent 3D, with outline**.
- The emoji is `projects/nsmbw/assets/hud/skull_3d.png`, scaled from 256 to 128 px with System.Drawing's high-quality bicubic. Its license is beside it. `projects/nsmbw/tools/gen_hud_icons.py` writes it as a byte array into `runtime/src/product/nsmbw_hud_icons.inc`.
- `nsmbw_death_counter.cpp`'s `Skull` uploads it once with `aurora_imgui_add_texture_png`. The emoji has no outline, but the game's HUD icons do, so the image is drawn first eight times in the outline colour, offset in eight directions by 12% of its half size. Then it is drawn on top normally. *Tint*: ImGui multiplies each texel by the colour given, so a dark tint turns the white skull into a dark silhouette with the same edges. Size and position are unchanged.
- License: MIT needs the copyright and license text kept with copies. `THIRD-PARTY-NOTICES.md` has an entry, and `package_nsmbw.ps1` copies the text into the zip as `licenses\FluentEmoji-LICENSE.txt`.

**Evidence** (`build_nsmbw\shots\`, `portable_hud`, 1-1)
- `emojiA.png` / `emojiA_zoom.png`: 21:9 with Infinite lives and the death counter. The outlined emoji skull is in the lives row, in the coin's column and at the coin's height, with its count beside it.
- `emojiB.png`: 16:9 without Infinite lives. The skull is on the row under the Star Coins, in the same column.
- These shots used `PrintWindow` with `PW_RENDERFULLCONTENT`, which captures the game's window even when another window covers it. `shot.ps1` copies the screen, so it captured whatever was in front twice today.

**What's next**
- Not checked: two players' number tags on the emoji, 4:3, a high render scale (the 128 px image is drawn at about 50 px at 1080p).

## 2026-12-19 — Our menu and HUD overlay art follows the HD textures switch live

**What I did**
- Developer question: does any of our UI work or look different with HD textures off? Work: no. Everything is laid out in the game texture's own coordinates, and an HD version has the same layout at a higher resolution. Look: yes. The options menu (window and button frames, cursor, both fonts), the level timer's clock icon and the HUD-style digits are disc textures. They use the HD pack's version when the switch is on and the pack has one. The death counter's skull is our own image and doesn't change.
- Found while answering: a mid-game switch didn't reach that art, because `Tinted` cached its first choice for the session (issues.md 2026-12-19). The cache key now includes the switch. A lookup made while the switch is off would find nothing and be kept, so the pack lookup now happens only while it's on.
- `NSMBW_LOG_MENU_ART=1` logs each art texture built, with its size and whether it came from the HD pack or the disc.

**Evidence**
- `portable_hud` (the HD pack linked into `nsmbw_data\texture_replacements\SMN`), 1-1 at 16:9. F10 opened on Graphics > HD textures by the test variables, and the switch selected once. The config then read `texture_replacements = false`. Log `nsmbw_hdlive2.err.log`: before the switch, `built 136x136 from the HD pack` (clock) and `256x4096` (Mario font). The open menu rebuilt its art `from the disc` straight after the switch. After closing, `built 34x34 from the disc` and `64x1024 from the disc`.
- Screenshots at the test's 640x480 window look the same before and after: at that size the difference is too small to show. The log is the evidence.

## 2026-12-19 — Mouse in the game's menus: the hint movie list jumps

**What I did**
- Developer asked for a jump in the hint-movie list too. Its key wait is 0x807965F0 (`dModelPlayManager_c`, found as the only code that switches to the "cursor moving" state the controls already knew; 0x807968C0 has the same code). Up / down go through 0x80795FC0 with the current entry (+2704, 0-4; page +2696, page count +2736), which moves down only to an entry whose word at +468 + 32 * (page * 5 + entry) is set. Both are now structural copies with one EDIT (`projects/nsmbw/native/nsmbw_mouse_hint_list.cpp`, `..._repeat.cpp`) that replaces the result with the mouse's target (jump id 7) under that same rule.
- The driver takes the entry's index from its row on the page shown.

**What broke / what was found**
- The first build never jumped: hovering entry 4 or 5 sent nothing. The button log showed why: once a page settles, the list parks the other page's five entries exactly on top of the shown ones, still flagged visible but fully transparent. So "rows above" counted double (index 6 and 8, out of range), and the hover could pick the hidden copy. `MenuButtons` now skips any button whose computed alpha (nw4r `Pane` +0xB9, mGlbAlpha) is 0, for every menu, and rows are counted once each.

**Evidence** (portable_test, same scripted route as the previous entry)
- Entry 1 -> 4, 4 -> 1, 1 -> 5 (after a page turn), 5 -> 2: one `jump taken: menu 7` each, reached 3 frames after the press (stepping took about 17 frames per entry). Right and left arrow clicks still turn the page.
- Regression: the course-list test (file select, player count, course list jumps and arrows) behaves as before the alpha rule.
- Not checked: 4:3 / 21:9, a real mouse.

## 2026-12-19 — Custom button icons: players' own glyph packs

**What I did**
- Developer asked for custom controller glyphs (plan: docs/futureplans.md 7g). A pack is a folder `<user data>\glyphs\<folder>\` of `<control>.png` files named like the built-in sets (`south.png`, `left_shoulder.png`, `space.png`), with an optional `glyphs.ini` (`name`, `base`, `for`, `for_name`).
- `runtime/src/product/nsmbw_custom_glyphs.cpp` (new) reads the packs once at start. It checks each PNG's header (signature, IHDR size up to 1024x1024, file up to 1 MiB) and logs `[glyphs]` lines for each pack and each skipped file.
- `nsmbw_button_glyphs.cpp.in`: the closed `GlyphSet` choice became a list of styles built at start (Wii, the four built-in sets, then each pack). `FindGlyph` looks in the pack first, then in its `base` set, so a pack can be a single file. The F10 "Button prompts" row lists packs by name; the setting is saved as `button_icons = "custom:<folder>"`. Under Auto, a pack whose `for` names the pad's SDL type (or `for_name` part of its name, or `keyboard`) is used for that device.
- `projects/nsmbw/tools/make_test_glyph_pack.py` writes two test packs; README and PLAYING.txt describe the format.

**What broke / what was found**
- Regenerating the glyph file from its template deleted the options menu's style-picker functions: they had been added to the generated `.cpp` in `31d39f4`, not to the template (docs/issues.md). The template was rebuilt from the `.cpp` and checked to reproduce it before anything else changed.
- One trap shaped the design: aurora caches decoded patch images by the PNG buffer's *address* (`s_patchImages`, never cleared), and so does the ImGui cache here (`TextureFor`). A freed buffer whose address is reused would show the old picture. So packs are loaded once and never freed, and there is no reload while running.
- A pack PNG that aurora can't decode would clear its cell (the Wii icon disappears) instead of falling back, which is why the loader checks headers first.

**Evidence** (`build_nsmbw\portable_glyphs`, a copy of portable_hud with the new DLL)
- Refactor: `NSMBW_GLYPH_TEST=xbox` and `=keyboard` give the same `button glyphs ->` signatures with the old and new DLL (diff empty), menu and map contexts.
- Loader log: `testpad/left_trigger.png skipped: not a PNG file`, `right_trigger.png skipped: 2000x16`, `not_a_control.png ... unused`, two packs loaded.
- `NSMBW_GLYPH_TEST=custom:testpad`: title shows "Press [red E] to Start" (the 512x512 `east.png`, scaled into the 32x32 font cell). The same pack set through Config.toml gives the same signature.
- Auto with no pad: `custom:testkeys@menu:arrows:space:...` (the keyboard pack via `for = keyboard`).
- F10 Input tab: "Button prompts: Test pad", Select = pack's E, Back = pack's S, LB/RB from the Xbox base set.
- One run with the config change exited at once after printing only `[launcher]`; it was started right after the previous instance was killed, and an identical rerun worked. Not explained.

**What I learned**
- Glyph lookup was already by name and both draw paths already took PNG bytes of any size; only the table of sets was fixed at build time. (A "style" here is one complete set of button pictures; a "base" is the built-in set a pack borrows its missing pictures from.)

**What's next**
- Not checked: a real GameCube pad with `for = gamecube`, a keyboard pack on screen, the shake bubble with a pack, a pack name with characters the menu's font lacks.

## 2026-12-19 — Every game version checked before 0.4.0

**What I did**
- Developer asked for every region version to be checked before the release. Only PAL rev 1 (P1) and USA rev 1 (E1) can be built and run here; the experimental E2, P2, J1, J2, K and W need their discs.
- *Address check without discs* (scratch script, not in the repo): every P1 address in `runtime/` and `projects/nsmbw/native/` (2,184 uses in 151 files: override addresses, `NSMBW_FUNC`, `NSMBW_VA`, `NSMBW_VA_PAIR`, `NSMBW_SDA13/2`) converted through the address map with each version's `d_basesNP` BSS correction, the same check `gen_version_tables.py` and `nsmbw_va.h` make at build time. E1, E2 and P2: all convert. J1 and J2: one, the `IPCCltInit` override's small-data offset in `os_interrupt.cpp`, which is already compiled out for J1/J2/K/W. K and W were not checked: their maps are built from their discs (`k_address_map.py`, `w_address_map.py`).
- The version-mapping unit tests (`test_version_mapping`, `test_p2_mapping`, `test_j1_mapping`, `test_j2_mapping`, `test_k_audit`, `test_w_audit`, `test_audit_e2_code`, `test_audit_reference_revisions`) all pass. They need the tools folder on Python's path, so run them from `projects/nsmbw/tools` without `-I`.
- E1 rebuilt from scratch: `map_function_map.py E1 --prove` (36 functions differ and 2 are unmapped, the same as before; 3 new entries came from PAL seeds added since 2026-11-14, among them 0x802D3590), `gen_version_tables.py E1`, a full translation of the DOL and four RELs, and a build.

**What broke**
- The first E1 run crashed when it reached the world map: `missing_target 0x80105ab0` (issues.md 2026-12-19). The new map-voice override calls 0x80105BC0, and once the function that calls it is overridden, the translator never reaches it. PAL only worked because its `build/nsmbw` translation dates from 2026-11-06. Seeded in `function_map.txt`.
- To catch the rest of this class, every `InvokeDirectCpu` / `InvokeIndirectCpu` target in `projects/nsmbw/native` was checked against the translated function files of each version: 103 targets, none missing for P1 or E1 after the seed.

**Evidence**
- E1 (`build_nsmbw-E1`, portable): title -> world map -> 1-1 -> world map, no crash; `[hud] course HUD found` in 1-1; screenshots show the map (Spanish, 180 FPS). The two screenshots taken during the run both landed on the map, so the level itself is seen only in the log.
- P1 (`build_nsmbw`): 1-1 with the death counter, timer and moved score (`p1smoke_t50`).

**What I learned**
- *A stale translation can hide a missing seed*: `build/` keeps functions from older translations, so a fresh translation (another version, or the Linux build-from-disc) is the real test that an override's callees are still translated.

**What's next**
- (Done the same day.) All four release DLLs rebuilt and packaged: `dist\NSMBWCompiled-v0.4.0-e2d31a3.zip` (34 files, 292 MB). Every exe reports file/product version 0.4.0, and the launcher logs `[updater] running 0.4.0, latest release 0.3.1: up to date`. Tested from two copies of the zip outside the repo, each with its own `portable.txt`: the scripted setup (`NSMBW_SETUP_IMAGE`) extracted the real PAL and USA `.rvz` with DolphinTool into the copy's `UserData\discs\images\`; the self-test then went from a new save (file select, opening movie) to the world map, 1-1 (course HUD found) and back, and wrote `wiimj2d.sav` under the right title (`534d4e50` / `534d4e45`). A second run of each with `MKW_FORCE_UNSUPPORTED_CPU=1` loaded `NSMBWCompiled-P1-compat.dll` / `-E1-compat.dll` (seen in the process's module list) and went title -> map -> 1-1 -> map too. Evidence is logs only; no screenshots of these runs. Not run: a real pre-AVX2 CPU, the update download / install against a real GitHub release. A fresh PAL translation was not run.
- The target check could become a repo tool, so the next override that calls an otherwise unreached function fails before a build instead of in game.

## 2026-12-20 — Death counter: entries packed together, tags in each character's colour

**What I did**
- The developer sent a 2-player screenshot (Yellow Toad as player 1, Luigi as player 2) asking why the two death counters had a gap between them and asking for the tags to match the characters.
- Gap: with Infinite lives + Death counter, the counter takes the hidden lives row, and each player's entry was drawn at that row's own slot positions (`nsmbw_hud_slots.h` `kLivesIconInset`: 38 / 111 / 186 / 263 units from the left edge). Those are 73 units apart because the game's entries there are a head, an "x" and two digits. A skull plus "0" is about 30 units, so ~40 units were empty. Now the first skull keeps the first slot's position and each next skull starts 12 units after the previous number ends (`Canvas::Text` returns the drawn width in layout units).
- Colour: the tag colour table was indexed by player number (1 red, 2 green, 3 yellow, 4 blue), so player 1 was red whatever the character. It is now indexed by the player's character, `daPyMng_c::mPlayerType[player]` (0x80355160). In the game's numbering 2 is Blue Toad and 3 is Yellow Toad, the opposite of NSMBW-Decomp's enum names (evidence in `nsmbw_p1_character.cpp`), so the table order is red, green, blue, yellow.

**What broke**
- The first link failed with "Permission denied" because the game was running from `build_nsmbw`; relinked after the developer closed it.

**What I learned**
- A position borrowed from the game's layout carries the spacing of what the game draws there; our entries are narrower, so they need their own layout.

**Evidence** (`build_nsmbw\shots\dc2p_0.png`, `dc2p_zoom.png`; `portable_hud` with Infinite lives on; `NSMBW_DEBUG_P1_CHARACTER=3` and a `p2:` input script for two players; log line `P1 character 0 -> 3 on the world map: set`)
- 1-1 with Yellow Toad and Luigi: player 1's tag is yellow, player 2's is green, and the second skull sits just after the first "0".

**What's next**
- Two-digit and three-digit counts checked with a new test switch, `NSMBW_DEBUG_DEATH_COUNTS=<p1>,<p2>,...` (shows those counts in place of the real ones): `shots\death_counter_layouts.png` (0/0 and 12/3) and `death_counter_layouts_3digit.png` (12/3 and 123/45). A second layout that reserved two digits' width per entry was built behind a temporary switch for comparison. It kept player 2 still from 0 to 99 but left a one-digit gap after a 0, and it moves at 100 like the packed one. The developer chose packed; the temporary switch was removed.
- Not checked: 3-4 players.

## 2026-12-20 — Death counter: "This level" / "All levels", skull placed from the game's coin icon

**What I did**
- F10 > Gameplay > Death counter is now a picker: Off / This level / All levels (developer request). This level is the old behaviour (resets on entering a different course). All levels counts every death in normal play since the game started, per player and in total; it is kept in memory only, so it resets when the game closes. Config.toml keeps `death_counter` (on/off) and adds `[gameplay] death_counter_all_levels`. Menu text in all five languages; `check_menu_text_glyphs.py` reports only the existing "Écran titre" line.
- The developer's 16:9 screenshot showed the skull ~9 units right of the coin below it. Its x was a fixed inset measured at 21:9 on 2026-12-19. A temporary log of the HUD panes' global matrices (`mGlbMtx`, pane +0x84: the pane's final position after all its parents) showed the layout is 608 units across the picture at every aspect and the left group is squeezed horizontally for wider pictures: `P_coin_00` global x -268.46 at 16:9, -270.26 at 21:9 (35.5 / 44.3 canvas units from the left edge, matching both screenshots). The skull now takes its x from that matrix every frame (`NsmbwHudCoinIconX` in `nsmbw_hud_live.cpp`, `CoinIconX` in `nsmbw_level_timer.cpp`).
- Tried first: computing the icon's x from its parent's matrix and the panes' local positions, so it would work if the game stopped updating a hidden pane's matrix. It came out ~3 units off at 16:9: `N_coin_00`'s global x scale is 0.548 = its own 0.750 x a 0.731 that is in neither its parent's matrix nor its `mScale`. Kept only as a fallback; with coins hidden the icon's own matrix still had its value, so the fallback was not needed in the test.

**Evidence** (`build_nsmbw\shots\`, `portable_hud`, 1-1 unless noted)
- `skull_align.png` (16:9) and `skull_align219.png` (21:9): skull centred over the coin. `nocoin169_zoom.png`: coins hidden, skull over the Star Coin column. Log: `coin icon x -268.46 (its matrix)` / `-270.26 (its matrix)`.
- All levels: `dcAll_0.png` shows 1 after a death in 1-2 (`[deaths] player 0 died in course 1-2`). That run re-entered the same course, so it does not show the two modes differing; a count carried into a different course is not tested.

**What's next**
- Test All levels across two courses. The game's 4:3 mode still uses the old inset.
- Done the same day: the world map rows (entry below).

## 2026-12-20 — Level records on the world map; our HUD additions follow the scene wipe

**What I did**
- Per-course records (`runtime/src/product/nsmbw_course_records.cpp`, developer request): deaths and best time for each course, per save file, kept between sessions in the user-data folder as `course_records-<region>.txt` (`<file> <world> <course> <deaths> <best frames>`; one file per region because the save itself is per region). A death is recorded from `NsmbwDeathCounterRecord`; a best time from the level timer's goal-pole hook (`nsmbw_practice.cpp`), except for a run that began at a checkpoint flag (`dInfo_c::mCyuukan` at the course start: active index != -1 and its world/course are this course's), which is not a full run. The save file is `dSaveMng_c`'s current slot (s8 at `m_instance + 38`).
- World map rows (F10 > Gameplay > "Map: level deaths" / "Map: best time", both off by default, Config.toml `map_course_deaths` / `map_best_time`): for the course under the player, a skull + deaths row and a clock + best time row, inside the game's own lives box (developer: "same box, just extend the box"). The course comes from `dCourseSelectGuide_c` (`m_instance` 0x80429EDC; `mWorldNo` +1032, `mCourseNo` +1036, `mCourseType` +1040 - offsets from the translated `WorldCourseNumberWrite`, 0x800125C0, which compares `lwz [r3 + 1036]`); Toad houses, junctions, cannons, the start node and Peach's castle get no rows. The box is the layout's `P_zankiBase<n>P_00` (fill) and `W_zankiBase<n>P_00` (frame) for the player count, found by a pane dump (`NSMBW_DUMP_MAP_GUIDE=1`); every frame they are written at their layout size plus 34 layout units per row (the game's own player-row step) and moved down by half of that, so the top stays, and widened to the "World 1-1" box's width (`W_world_00`; developer: "make it match width with the 1-1 pane"). The best time is drawn smaller if it does not fit. Sizes were matched by screenshot: text 25 canvas units (the "99" ~13 px, ours ~11 px in a 360 px picture), icons 21.
- Scene wipes (developer report: "the added elements don't come in at the same time as the vanilla elements"): everything we draw over the HUD is ImGui on top of the game, so the game's fader (`mFader_c::mFader`, 0x8042A720) never covered it. `nsmbw_hud_slots::FaderVisibility` reads the fader's status (`mFaderBase_c::mStatus` +4) and `AlphaScope` multiplies the alpha of what the death counter, the level timer and the map rows draw. The wipes do not use `mFaderBase_c::mCurrFrame` (it stayed 0 through whole wipes, `NSMBW_LOG_FADER=1`), so the time since the status changed is counted in VI ticks against `mFrameCount` (30): fade in over 60-90% of a fade-in, out over the last quarter of a fade-out. The map box stays tall through a fade-out.

**What broke**
- First map rows were a second box under the lives box; the developer asked for the same box, extended. Next, the box was widened to fit the text and came out wider than the World box above it.
- The first fader version hid our elements at the start of a fade-out: the circle starts larger than the picture and closes on the player, so the top-left corner is covered only at the end, and the map rows went ~20 frames early (`trout_sheet.png`).

**What I learned**
- *Global matrix* (`mGlbMtx`, pane +0x84): the pane's final position and scale after all its parents, in layout units; reading it is how an overlay can follow the game's HUD animations.
- An overlay drawn after the game is never under the game's own fader; anything that should leave with the scene has to be faded by hand.

**Evidence** (`build_nsmbw\shots\`, `portable_hud`, 16:9)
- `maprows4_zoom.png`: lives box extended to the World box's width with skull 5 and clock 0:37.53 from a test records file. A real death: log `[records] file 2 course 1-1: deaths 1`, file line `1 0 0 1 0`.
- `trmap_sheet.png` (map fade-in: rows and taller box come in with the lives box), `trout_sheet.png` (map to course: rows fade as the wipe arrives, box stays until black), `trlvl_sheet.png` (course start: skull comes in with the coins).

**What's next**
- Not tested: a best time being recorded at a goal pole (the hook and file write are the same path as the death's, but no run reached a goal); 2-4 players' boxes; 21:9 and the game's 4:3 mode on the map. Castles / towers / airships have no goal pole, so no best time.
- Erasing or copying a file in the game's file select does not touch the records.

## 2026-12-21 — Best time in castles, towers and airships: stops when the boss is beaten

**What I did**
- These courses have no goal pole, so the level timer never stopped and no best time was recorded (developer: "add it for when the player beats the boss"). `projects/nsmbw/native/nsmbw_boss_clear.cpp` is a structural copy of `daPlBase_c::initializeState_AnimePlay` (0x8004AA60) with one EDIT: when the state's animation argument (+5280) is a boss-clear animation (`DEMO_ANIME_BOSS_GLAD` 2, `BOSS_KEY_GET` 4, `BOSS_GLAD_2` 5 for the final boss; NSMBW-Decomp `executeState_AnimePlay`'s table), it calls `NsmbwPracticeFinish`, which the goal-pole hook now shares: stop the timer, record the best time unless the run began at a checkpoint.
- Test: `NSMBW_DEBUG_WARP=1-22:0:0` + `NSMBW_DEBUG_GOTO=2:1@120` puts the run in 1-Tower's boss room (area 2, entrance 1, read from `course2.bin`'s entrance block with a small U8 reader). Log: `player demo animation 1 (not a finish)`, `boss clear: 2041 frames (34.017 s)`, `[records] file 2 course 1-22: goal 2041 frames, new best`, then animation 3. The developer watched the run and confirmed Larry was beaten at that point.

**What broke**
- I misread that log as a false trigger (assuming the scripted run could not beat the boss) and started replacing the hook with a watch on `daPyDemoMng_c` +0x90, the field `setBossDownPlayerNo` (0x8005CB60) writes on a boss's defeat; the developer corrected me and the watch was dropped before it was tested. (That function itself cannot be overridden: it is a two-store leaf inlined into every caller.)

**What I learned**
- *State init functions* (`initializeState_*`) are reached only through the state machine's state ID, so a structural copy there is always called - unlike small leaves, which the translator inlines.

**What's next**
- Not checked: a castle, an airship, Bowser's castle (animation 5), a tower in multiplayer.

## 2026-12-22 — 0.4.0 reports: unsupported discs accepted (fixed), one USA crash (open)

**What I did**
- GitHub issue 36 ("missing file"): the screenshot names `NSMBWCompiled-E2.dll`, the USA revision 2 build, which the release doesn't include. The published zip is complete (its SHA-256 matches the local package). Setup accepted the disc because the shared version list now also holds the experimental versions. It now accepts those only when their DLL is in the folder (issues.md 2026-12-22).
- GitHub issue 37 (USA, crash after 267 s): read only. The world map was loading and a colour animation it asked for was not found (null resource); the game then called a function on the missing object. Which map object is unknown: the report's stack is cut off (issues.md, open items).

**What broke**
- Nothing in the fix. The 0.4.0 package tests used only the two supported discs, so an unsupported disc was never tried.

**What I learned**
- "The launcher knows this version" and "this download can play it" are different questions; one list was answering both.
- In 0.4.0 the missing-DLL error comes before the update prompt, so a player stuck on it is never offered the fix by the updater. They have to download it by hand.

**Evidence**
- 18 launcher runs in portable folders with made-up disc headers and a stub game DLL, 9 s in total; results in the issues.md entry.

**What's next**
- Release the fix (0.4.1). Not tested: a real revision 2 disc, the setup window on screen.
- Issue 37 needs the full `NSMBWCompiled.log` and what the player was doing.

## 2026-12-24 — PRs 40 and 41 combined, fixed and compared with main (branch `pr40-41-fixed`, not merged)

**What I did**
- Fixed CI (YamlDotNet), merged PR 41 (fewer shaders) and PR 40 (less memory), and removed the two parts of PR 40 that were unsafe. Details in `docs/issues.md`.
- Compared a PAL dev build with main (`ca7d037`) in portable copies, RTX 4060, 4x resolution, 180 fps:

| | main | branch |
|---|---|---|
| First launch, peak private memory | 3,554 MiB | 762 MiB |
| First launch, shader compile | 23.5 s | 5.0 s |
| Later launches, in a level | 1,018-1,101 MiB | 659-692 MiB |
| 8-3, average fps (one run each) | 148 | 164 |
| 1-1, GPU ms per second (two runs each) | 328, 289 | 303, 302 |

- Same picture on both in the shots compared: 1-4 and its underwater room, 8-3, 1-Tower's boss room, the World 1 map. No errors with two players at 21:9, the HD pack, or Vulkan. Peak use of the smaller frame buffers was 35% (vertices).

**What broke**
- Nothing in the game. Closing the window about a second after it opens is ignored, but main does that too.

**What I learned**
- The GPU ran at a higher clock (about 2,830 against 2,420-2,630 MHz) in the branch's 1-1 runs, so equal milliseconds hide roughly 10% more GPU work. That is the cost of PR 41's shared vertex code.
- 64 MB of MEM2 works on PAL. The check that made us revert it before (`func_80227DB0`) appears to be the debug serial port's.

**What's next**
- Frame rate on the Iris Xe laptop, where 10% more GPU work and `-Os` matter most. Not tested either: the USA and compat builds, a release build, 3-4 players, a long session.

## 2026-12-30 — 0.4.0 reports read: a mod crash, a damaged-register crash, three pull requests

**What I did**
- GitHub issue 42 (and probably 37, same PC): the full log shows the mod New Horizons, which replaces layouts and changes game code. The course-clear layout it wanted, `corseClear_EngUS_00`, was not found, and the game used the missing layout (issues.md, open items).
- GitHub issue 47: the title crashes at every start for one player. Two of the game's registers were half overwritten in host memory. Cause unknown.
- GitHub issue 46 is issue 36 again (USA revision 2); fixed for 0.4.1.
- Read pull request 39. (40 and 41 were already built, fixed and tested, see 2026-12-24.)

**What broke**
- The 2026-12-22 reading of issue 37 could not see the mod: RecompLauncher's report holds only the end of the log, and the mod is named at the start.

**What I learned**
- A register that is half right is a clue: game code writes whole registers, so a half-changed one means something outside the game's code wrote over it.

**Evidence**
- 0.4.0 PAL release in two clean portable copies, 60 s each, snow and grass titles: three title loads each, no crash.

**What's next**
- Release the disc fix. Warn about mods whose code patches are skipped. Name active mods and skipped code patches at the end of a crash log.
- Issue 47 needs a second log from the player. (Solved later the same day, see below.)

## 2026-12-30 — 0.4.1: less memory, a window that explains crashes, Dolphin icon packs

**What I did**
- Merged three pull requests by Tacitts: 39 (only accept discs this download can play), 40 (less memory) and 41 (fewer shaders), the last two with the 2026-12-24 fixes.
- A crash now opens a window saying what went wrong, where, which mods are on and what to try. The log ends with the same facts, because RecompLauncher's reports keep only the end.
- A warning before starting with a mod that changes game code, which this port leaves out (the game's code is translated ahead of time, so a patch to the original code has nothing to act on).
- Dolphin texture packs with button icons work from the `glyphs` folder.

**What broke**
- Found by testing, fixed before release: an uncaught exception reached the native-fault handler first and lost its message, and the start-up watchdog wrote after the summary while the window was open.

**What I learned**
- One run per side proves little. On 2026-12-24 one run each on 8-3 gave 148 against 164 fps in favour of the new renderer. Three runs each now overlap completely.
- PR 41's cost is on the GPU. One shader now reads every vertex format at run time (a loop per attribute) where each format had its own shader. Making fog part of the shader again gave nothing measurable, so it was not kept.

**Evidence** (release builds, RTX 4060, 4x resolution, 180 fps; 0.4.0 is the published zip)

| | 0.4.0 | 0.4.1 |
|---|---|---|
| First launch, peak private memory, PAL / USA | 3,549 / 3,547 MB | 1,005 / 749 MB |
| First launch, shader compile, PAL / USA | 21.7 / 22.2 s | 4.8 / 4.8 s |
| Later launch, peak, PAL / USA | 1,025 / 1,161 MB | 656 / 677 MB |
| 8-3, average fps, three runs | 170, 158, 150 | 151, 155, 167 |
| 8-3, GPU ms per second, three runs | 500, 512, 509 | 554, 546, 521 |

- All four DLLs (PAL / USA, fast / compat) go from title to map to 1-1 and back with the right picture. Crash, disc and icon tests are in docs/issues.md 2026-12-30.
- The zip (`9c9b646`), unpacked outside the repo: 6 minutes of title and demo levels on PAL and on USA, two players in 1-1 (PAL), four players in a Coin Battle course (USA). No crash.

**What's next**
- The Iris Xe laptop before publishing: about 6% more GPU work matters most there.
- Not tested: a real play session, a CPU without AVX2, starting from RecompLauncher.

## 2026-12-30 (later) — 0.4.1: issue 47 solved, texture modes, anti-aliasing, pointer hidden while playing

**What I did**
- Issue 47 (crash at every start for one player): the player's game file has a wrong bit. The two damaged registers are one 4-byte write landing 2 bytes too far, and one flipped bit in one instruction of the published DLL gives the same crash with the same values. The package now carries checksums, and the crash window names a damaged file.
- Issue 45: F10 > Graphics > Game textures: Original / Smooth / Upscaled. Upscaled enlarges each texture once, on the GPU, when it loads.
- Issue 44: F10 > Graphics > Anti-aliasing (MSAA: the GPU takes 4 samples per pixel at polygon edges and averages them).
- Issue 43: the mouse pointer is hidden during a course.

**What broke**
- Before release, by reading the code: the first upscaler would have enlarged textures that change all the time on every draw. Those are now skipped.
- First screenshots suggested the upscaler did nothing for blocks. The preview had been shrunk without smoothing; the full-size frame showed it working. Hence `NSMBW_DUMP_FRAMES`, which saves the real picture.

**What I learned**
- The blocky look has two causes. Some textures ask for "nearest" sampling, which Smooth fixes. The rest are just small, and only a filter that follows edges (or an HD pack) helps.

**Evidence** (PAL release, RTX 4060, 8-3, 4x resolution, 180 fps set, two alternating runs each; compare only within this table)

| | Average fps | Peak memory |
|---|---|---|
| Original | 128, 137 | 738, 651 MB |
| Upscaled | 133, 133 | 984, 888 MB |
| 4x anti-aliasing | 94, 113 | 887, 800 MB |
| Both | 104, 106 | 1,095, 1,047 MB |

- At 60 fps all modes hold 60 at 2x resolution, and so does the opening movie with Upscaled.
- The packaged zip (`3791121`), unpacked outside the repo: USA, PAL compat and USA compat with both settings on, and PAL with the HD pack (Upscaled on and off), each go from title to map to 1-1 with the right picture. Switching to Upscaled in F10 during 1-1 works without a restart.

**What's next**
- Issue 37 and 42 stay open: both logs we have are with the mod New Horizons on, which changes game code. No guard was added, because the game uses the missing part again right after, so a guard would only move the crash.
- The Iris Xe laptop before publishing.
