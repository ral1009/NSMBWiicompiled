# Issues log

One entry per bug that changed observable behaviour, in the order it was fixed. Compiled on 2026-09-21 from every session transcript, the git history and the override-file headers; kept current from then on (see CLAUDE.md, "Documentation policy").

**Scope** is the field that matters. It is what lets a "reusable runtime bug" be split from "this game's own weirdness" later without re-investigating:

- **General** — a defect in the shared translator / runtime / aurora that any non-MKW title would hit. The fix (or its pattern) is reusable as-is.
- **NSMBW-specific** — an NSMBW address binding, memory-map constant, or game-side behaviour. The *class* is often general (noted where so) but the fix itself is not portable.
- **Unconfirmed** — the cause was not proven, or the fix is a stub/guess that has not been validated against real behaviour.

Fields: **Symptom** (what was observed) / **Root cause** (what was actually wrong, with the evidence) / **Fix** (what changed, where) / **Scope**.

The recurring classes, for reference (details in CLAUDE.md):
1. **MKW-address binding** — a runtime HLE is registered at Mario Kart Wii's address, so for NSMBW it never fires and the SDK function runs as translated code.
2. **Inlined leaf** — the translator inlines a small leaf into its callers, bypassing an override at that leaf's address.
3. **Dropped bookkeeping** — an override replaces an SDK body without the stores to `__gx`/`__OSData` that other still-translated SDK code reads.
4. **Raw MMIO** — translated guest code reads/writes a hardware register through the unchecked flat-memory path and faults or spins.
5. **Never-completing wait** — the guest waits for a flag that an IOS thread / DSP / hardware interrupt would set on a console and nothing sets here.

---

## 2026-08-30 — translator bring-up (Phases 2–5)

### Translator refuses to start without SDA bases
- **Symptom:** `translate-recursive` threw from `RequireSdaBases()` before touching any code; the README said the bases were only needed with `RuntimeConfig.h`.
- **Root cause:** the manifest loader demands `_SDA_BASE_`/`_SDA2_BASE_` unconditionally.
- **Fix:** read the `lis`/`ori` pair in `__init_registers` (0x80004234) and put `0x8042F980` / `0x80433360` in `projects/nsmbw/nsmbw.yml`.
- **Scope:** General (documentation gap in upstream README; the requirement itself is correct).

### `syms.txt` format mismatch
- **Symptom:** NSMBW-Decomp's `syms.txt` (`name=0xADDR`) rejected as a function map.
- **Root cause:** the translator wants `hexaddr name`, no `0x` prefix.
- **Fix:** conversion script → `projects/nsmbw/function_map.txt`.
- **Scope:** NSMBW-specific (tooling).

### `bl 0x60` — translator crashed decoding low memory
- **Symptom:** discovery queued "function at 0x00000060" at depth 4 and crashed reading it.
- **Root cause:** a real, absolute `bl 0x60` (opcode 18, AA=1) from 0x801AB150 into the IPL/OS-provided low-memory block, which no dumped file contains. Two problems stacked: the translator checked native-override exclusions only *after* attempting to decode the target, and nothing existed at 0x60 to decode.
- **Fix:** `baseTranslationExclusions` check moved ahead of decode in the discovery loop (`translator/src/Translator.Cli/Program.cs`); `NsmbwBootStub_00000060` in `projects/nsmbw/native/nsmbw_boot_stubs.cpp` logs and returns.
- **Scope:** General (translator) for the ordering fix. **Unconfirmed** for the stub — nobody has verified what the real 0x60 routine does; no symptom has been traced to it since.

### One manifest per REL
- **Symptom:** the manifest schema takes a DOL plus at most one REL (`ProjectInputs(Dol, Rel?)`).
- **Root cause:** upstream only ever needed MKW's single REL.
- **Fix:** four manifests (`nsmbw-<rel>.yml`), each seeded from the REL header's `_prolog`.
- **Scope:** NSMBW-specific (tooling).

### REL function seeding: thin coverage, then a consistent 240-byte offset
- **Symptom:** `d_en_bossNP` translated only 6 functions (its `.plf` exposes 5 named symbols); after seeding from the REL's own relocation table (~1,967 candidates), the seeds were later found to be shifted by ~240 bytes, so each decoded a function *near* the intended one.
- **Root cause:** the seeding script computed `load + addend` and omitted `Sections[target].FileOffset`. The validation (checking for `stwu r1,-N(r1)` prologues) sliced into the extracted `.text` array, which includes that offset, so it silently checked the right bytes while writing the wrong addresses.
- **Fix:** regenerated the map with the section offset, re-ran translation for all four RELs.
- **Scope:** NSMBW-specific (own tooling bug). Lesson: validate against the same address the consumer will use.

### Upstream compile errors when building outside MKW's configuration
- **Symptom:** `gx_texture.cpp` referenced a non-existent `g_TlutObjMeta` map; `nand_path.h` lacked an include; `music_attenuation.cpp` needs the optional C++/WinRT SDK.
- **Root cause:** copy-paste bug (should be `GetTlutObjMeta(oa)`, as nine lines above); missing include; optional dependency.
- **Fix:** first two fixed in place; the third is stubbed for NSMBW in `nsmbw_runtime_shims.cpp` ("feature not running").
- **Scope:** General (upstream bugs).

### NSMBW product build graph
- **Symptom:** MKW's CMake is a single-product build; NSMBW's five-module output did not fit. Then, in order: missing `-march` flag on the new targets, duplicate/missing native-override symbols, missing DLL-copy step, and `Memory::Init()` never called before guest memory was touched.
- **Root cause:** `runtime/src/main.cpp` hardcodes MKW's entry address and cannot be linked, so NSMBW needs its own `main()` and the generic symbols `main.cpp` happened to provide.
- **Fix:** `emit-nsmbw-build-shards` / `generate-nsmbw-data-init` commands, `NsmbwProduct.cmake` (off by default, `MKW_BUILD_NSMBW`), `runtime/src/product/nsmbw_product.cpp`, `projects/nsmbw/native/nsmbw_runtime_shims.cpp`.
- **Scope:** NSMBW-specific (product plumbing).

### State-free ABI mismatch across merged modules dropped whole callers
- **Symptom:** "43 excluded callers" per shard emit; later `conflicting types for 'func_801C9BA0_statefree_v1'` at compile time; `missing_target` on a dropped function.
- **Root cause:** each REL's `translate-recursive` decides independently whether a shared target can use the narrowed "state-free" calling convention, and the five runs disagree. The emitter treated a caller whose forward declaration mismatched (or whose callee had no surviving definition) by dropping the caller entirely. A first patch (2026-09-06) rewrote only the call site but left the orphaned `extern "C"` declaration, which collided when shard packing bundled it with a correct declaration.
- **Fix:** `NsmbwMultiModuleShardEmitter.cs` `DowngradeStateFreeCallSiteToSafePath`: rewrite only the mismatched call site(s) to `InvokeDirectCpu` and remove the stale `_statefree`/`_statefree_vN` declarations. Recovered exactly the 43 functions (40,919 → 40,962).
- **Scope:** General (translator, multi-module merge).

### Cross-module relocations resolved against the wrong module
- **Symptom:** suspected garbage in `d_en_bossNP`'s `.ctors`.
- **Root cause:** `RelFile.ApplyRelocations` special-cased only `ModuleId == 0` (DOL); a relocation into a *different* REL fell through to the self-module branch and used the wrong `baseAddress`/`Sections`. (It turned out not to be the trigger for the `.ctors` symptom — see next entry — but it is a real bug.)
- **Fix:** `RelFile.ModuleId` + a module registry threaded into `ApplyRelocations`.
- **Scope:** General (translator).

### REL load ranges overlapped in guest memory
- **Symptom:** `d_en_bossNP`'s constructor table read back as `0x00040104`-style garbage; running its `_prolog` crashed. Read back correctly right after its own `memcpy`, wrong by the time constructors ran.
- **Root cause:** `RelFile.cs` sized each REL's resident footprint from the raw on-disc file length, which includes the relocation/import tables that `OSLink` discards (`do_link()` shrinks the block to `fixSize + bssSize`). `d_en_bossNP` was sized 624,156 instead of 463,140 bytes, so its range ran into `d_enemiesNP`'s and the later copy overwrote it.
- **Fix:** resident size = max section extent (aligned) + BSS. All four modules now non-overlapping with plausible allocator gaps.
- **Scope:** General (translator).

## 2026-08-31 — Phase 6 runtime bring-up begins

### Vtable-only function never translated (`0x802E4860`)
- **Symptom:** `missing_target 0x802E4860` via `InvokeIndirectCpu` from `func_802DE84C` (sound-archive reader refill callback).
- **Root cause:** `translate-recursive` follows only direct `bl`; this function has no ELF symbol either (26 KB gap in `wiimj2d.elf`'s symtab).
- **Fix:** new CLI command `extract-data-function-pointers` scans data sections for aligned words that fall in executable ranges and decode as function starts (6,045 candidates; 19,246 rejected by the existing `LooksLikeFunctionStart` safety net). Extended to REL data on 2026-09-20 (see below).
- **Scope:** General (translator).

### Raw MMIO access from translated code faults
- **Symptom:** hardware access violations at `0xCC003004` (PI_INTMR), `0xCC00401C` (MI), `0xCD000000` (IPC), `0xCC00500A` (DSP_CSR), `0xCD006800` (EXI), `0xCD006C00` (AI), `0xCD006024` (DI_CONFIG).
- **Root cause:** guest-visible MMIO pages are `PAGE_NOACCESS` by design; translated *stores* route through a checked policy path but *loads* use the unchecked `FlatRead*` for speed, and a value cannot be recovered from a caught fault (no way to know which x86 register an inlined memcpy targeted).
- **Fix:** flat register-block backing on the checked path for PI/MI/IPC/DSP/EXI/AI/DI (`runtime/src/hle/{pi,mi,dsp,exi,ai,di}.cpp`); guest functions that legitimately *read* MMIO get byte-for-byte native ports with only the register accesses swapped to `Memory::Read/Write`: `__OSMaskInterrupts` (0x801B13F0), `EXIInit` (0x801B9CE0), `EXISelect` (0x801B9700), `EXIDeselect` (0x801B9830), the EXI immediate-transfer start/wait pair (0x801B8C60 / 0x801B9090), the `DI_CONFIG` probe leaf (0x801AB2F0, also inlined into both callers so it needs a function-level override). All under `projects/nsmbw/native/nsmbw_exi_*.cpp`, `nsmbw_os_interrupt_mask.cpp`, `nsmbw_di_config_probe.cpp`.
- **Scope:** General (register backing, class 4). NSMBW-specific for the per-function ports (MKW's `vi.cpp` does the same thing at MKW addresses).

### `EXIProbe` full-protocol port hangs
- **Symptom:** porting the 1,900-line chip-select / command / ID-readback chain produced a genuine hang ("Not Responding"), not a crash.
- **Root cause:** the exit conditions of the device-identification protocol could not be verified without unbounded reverse engineering.
- **Fix:** override at the documented `BOOL EXIProbe(chan)` boundary (0x801BA0C0) returning "not found" — the function's own early exit for r4==0, and the correct answer for an empty bus (no memory card / BBA / AD16). Keeps the (chan 0, dev 2) result cache. `nsmbw_exi_probe.cpp`.
- **Scope:** NSMBW-specific. Justified rather than guessed, but unverified against a game path that expects a device.

### EXI `TSTART` never clears (immediate mode, then DMA mode)
- **Symptom:** `func_801B16D0` / `EXIImmWait` spun forever polling CR.TSTART; later the same spin from `func_801B3F60` (SRAM/RTC read on chan 0 dev 1).
- **Root cause:** `exi.cpp`'s register backing stored the CR write but nothing completed the transfer. The first fix cleared TSTART synchronously only when `DMA==0` ("nothing exercises that path yet"); `EXIDma` (0x801B8F90) writes `TSTART|DMA` and was left unhandled.
- **Fix:** both modes complete synchronously on the CR write; a DMA read zero-fills `length` bytes at `mar` (blank SRAM, which the SDK's checksum fallback handles). `runtime/src/hle/exi.cpp`.
- **Scope:** General (class 5).

### DSP bring-up: CSR reset bit and 32-bit register access
- **Symptom:** `func_801AC2C0` (DSP init) spun in `while (DSP_CSR & 1)`; then a 32-bit `stw` to `AR_DMA_MMADDR_H/L` faulted.
- **Root cause:** `dsp.cpp` was a passive store: bit 0 of CSR (a reset pulse the hardware clears) never cleared. Separately only 16-bit accessors were registered while the SDK writes adjacent 16-bit registers as one word.
- **Fix:** CSR bit-0 self-clears; `DSP_HLE_TryRead32/TryWrite32` added. `runtime/src/hle/dsp.cpp`.
- **Scope:** General.

### `DCZeroRange(0xFFFFFFE0)` — uninitialised low-memory field
- **Symptom:** access violation at `0xFFFFFFE0` after DSP init; chased through a dozen frames (sound-archive reader, OSReport banner) before the source was found.
- **Root cause:** `func_801AA940` (OSInit) reads `USABLE_MEM2_START` at `0x80003124`; the seed table set its neighbours (`0x80003120`, `0x80003128`) but not it, so the arena-lo global stayed at the never-written default `0xFFFFFFFF`, and `& ~31` gave the crash address. On a console the IPL fills the `0x80003100` block before the entry point.
- **Fix:** `{0x80003124, kMem2CachedBase}` in `SeedLowMemDefaults()` (`nsmbw_product.cpp`); also `OSBootInfo.consoleType` (0x8000002C). Note: forcing `PHYSICAL_MEM2_SIZE` to the retail 64 MB was tried and reverted — the `0x10000000` "anomaly" bit the 128 MB size produces is what lets `func_80227DB0` continue, so it is not an error flag.
- **Scope:** General in principle (every title needs the IPL block); the table itself lives in NSMBW product code.

### `__OSInitSTM` sleeps forever on an IOS open
- **Symptom:** boot hung with the main thread asleep after `Invoking entry point`.
- **Root cause:** NSMBW's `__OSInitSTM` (0x801B6960) opens `/dev/stm/immediate` and `/dev/stm/eventhook` through a generic "post to work queue at 0x803DA180, `OSSleepThread`" helper; the IOS thread that would drain it and `OSWakeupThread` does not exist here (class 5). MKW's HLE for the same SDK function is at MKW's address.
- **Fix:** `nsmbw_os_init_stm.cpp` mirrors MKW's `__OSInitSTM_HLE`: fake non-zero handles, set the init flag, never create the watcher thread.
- **Scope:** NSMBW-specific (class 1).

### Missing IOS HLE cases: `/dev/di` open, ES ioctls
- **Symptom:** hangs/failures in the same open-and-wait family after the STM fix.
- **Root cause:** `nand_isfs.cpp` had no `/dev/di` fd and no `ES_IOCTL_DIGETTICKETVIEW` (0x1B) / `ES_IOCTL_GETCONSUMPTION` (0x16) cases.
- **Fix:** `DI_DEV_FD` handle; zero-filled ticket view; zero parental-control entries. `runtime/src/hle/storage/nand_isfs.cpp`.
- **Scope:** General (HLE gaps MKW never exercised).

### SCInit poll-flag stall (`0x8042AD30` stuck at 1)
- **Symptom:** RIP oscillating in a two-instruction loop after SCInit; `kThreadListHead/Tail/RunningContext` never changed.
- **Root cause:** `SCInit → func_801DBB40 → 0x801D9890` enqueues the system-config read into an EGG task registry (32-entry array at 0x803DA2C0) that a worker thread would drain; nothing drains it. An early hand-edit forcing the flag in `func_801DB980` to 3 was lost with shard regeneration and superseded.
- **Fix:** `nsmbw_sc_deferred_write_sync.cpp` overrides 0x801D9890 and invokes the request's own completion callback (`func_801DBC60`) immediately with success; `func_801DBEB0` still owns the flag write. Plus the IOS IPC bindings below, which let the underlying `IOS_Open` of `/dev/fs` complete.
- **Scope:** NSMBW-specific (class 5).

### Disk-ID check and a second async op never complete (`func_801D0E30`)
- **Symptom:** spin on `-0x6048(r13)` after the SC fix; then on `-0x6044(r13)`.
- **Root cause:** `0x801D2D60` kicks off a check whose completion flag is set by a callback path never reached; `0x801D07E0` starts an operation via `func_801D3530` with callback `func_801D0D60` that nothing completes.
- **Fix:** `nsmbw_disk_id_check_sync.cpp`: set the flag / invoke the callback immediately with result 1.
- **Scope:** NSMBW-specific. **Unconfirmed** that skipping `0x801D2D60`'s table-entry validation is harmless (no symptom traced to it yet).

### VI register writes fault
- **Symptom:** faults on `VI_DCR` then `HTR0` and the rest of the sequence as boot drove `VI_HW_REGS` directly.
- **Root cause:** `vi.cpp` only special-cased a few registers.
- **Fix:** flat 64-register `VI_HW_REGS` block, `VICLK`/`DTVSTATUS` kept as live reads. `runtime/src/hle/vi.cpp`.
- **Scope:** General.

### Tick-wait spins never yield (`func_801AF710`, `func_801AF900`)
- **Symptom:** `bl 0x801BE010` twice, spin until the delta ≥ 1 — forever. Calling `VI_HLE_PollRetrace` from inside the loop made it worse (287 M calls in 15 s, counter unchanged).
- **Root cause:** the retrace counter at `r13-0x4E34` only advances from SelectThread's idle loop; a tight spin never reaches it.
- **Fix:** override the one-line accessor 0x801BE010 to pump one `VI_HLE_PollRetrace()` per read (`nsmbw_tick_read_pump.cpp`). Fixed all three wait sites at once.
- **Scope:** NSMBW-specific (address); the pattern is general.

### `func_801A9CE0` mistranslated as an infinite self-branch
- **Symptom:** deterministic native SIGSEGV in the next function (`func_801A9D00`, `mtspr 952`) with `rcx=0xFFFFFFFF` as the `CpuContext*`; localised with lldb.
- **Root cause:** the translator emitted `loc_801A9CE4: { r3 = 0; goto loc_801A9CE4; }` — a side-effect-free infinite loop (almost certainly a misread `blr`), which is UB in C++, so clang's optimiser produced garbage register state in the inlined callers.
- **Fix:** override returning `r3 = 0` (`nsmbw_func_801a9ce0.cpp`).
- **Scope:** General (translator decode bug). **Unconfirmed** — the decode bug itself was never fixed in the translator, only worked around.

### Five callers of the overridden state-free variant lost their bodies
- **Symptom:** `undefined symbol: func_801AF900` etc. at link, then `missing_target` for each at boot.
- **Root cause:** overriding `func_801A9CE0` removes its `_statefree_v0` definition, and the emitter excluded every caller that forward-declared it. Hand-appended bodies in a generated shard vanished on the next regeneration (shard names are content-hashed).
- **Fix:** `nsmbw_func_801af900_registration.cpp`: `func_801AF900` (colour/curve table builder) is a no-op, `func_801B8B20` (init-callback table walker) is reimplemented, `func_801AC980` / `func_801AD620` / `func_801AD9E0` abort loudly if reached. Re-translating with the override removed still did not emit them.
- **Scope:** **Unconfirmed / open** — the no-op is a cosmetic risk; the second cause for the missing translation was never diagnosed.

## 2026-09-01 → 2026-09-02 — thread scheduler

### Thread-lifecycle HLE bound at MKW addresses; "Entry point returned"
- **Symptom:** boot ended with the entry point returning; `main` created the game thread, resumed it, suspended itself and fell through. Then, once creation worked, every `SelectThread` bailed early.
- **Root cause:** `runtime/src/hle/os/*` addresses are MKW's: `SelectThread` 0x801A9C08 → real 0x801B4FE0, `OSCreateThread` 0x801A9E84 → 0x801B5270, `OSSuspendThread` 0x801AA6A8 → 0x801B5C40, `OSResumeThread` 0x801AA58C → 0x801B59A0, `OSInitContext` 0x801A20BC → 0x801AD0F0, VI retrace queue 0x80386BC0 → 0x8042AB28; five `os_internal.h` scheduler constants likewise. Each real address was confirmed by matching field offsets in the disassembly. `Fiber::GuestFiberManager::Initialize()` was also never called for the NSMBW product.
- **Fix:** `nsmbw_{select,create,suspend,resume}_thread_override.cpp`, per-product constants in `os_internal.h` / `vi.cpp`, fiber init in `nsmbw_product.cpp`. Overrides must live under `projects/nsmbw/native/` — the translator's override-skip scan only reads that root, and a registration in `runtime/src` produced a duplicate symbol.
- **Scope:** NSMBW-specific (class 1). The lesson that the shared HLE headers hardcode one title's layout is general.

### Bogus `OSSaveContext` call masked blocking; alarm pump walked garbage
- **Symptom:** removing the `0x801A1ED8` call from `SelectThread` moved the stall *earlier* and produced ~1,850 access violations per 30 s.
- **Root cause:** 0x801A1ED8 is not `OSSaveContext`; its non-zero return made `SelectThread` early-return, so guest waits that should have blocked did not (the apparent progress to `GXInitTexObj` was an artefact). The violations came from the OSAlarm pump walking `r13-0x6360`, which no NSMBW instruction references (reads as ASCII "iceo"); `OSSetAlarm` at 0x801A0870 is a different leaf.
- **Fix:** call removed for good; alarm pump inert for NSMBW with the evidence recorded in `os_internal.h`.
- **Scope:** NSMBW-specific. **Open:** the OSAlarm HLE is still unbound for NSMBW.

### CP / PE register blocks
- **Symptom:** raw writes to 0xCC000000 (Command Processor) and 0xCC001000 (Pixel Engine) faulted inside `dSys_c::create()`.
- **Fix:** store-only backing, `runtime/src/hle/cp.cpp`, `pe.cpp`.
- **Scope:** General.

### `VIWaitForRetrace` HLE bound to a padding gap; retrace callbacks never registered
- **Symptom:** the guest's own `VIWaitForRetrace` (0x801BCE30) spun forever (`g_vi.retraceCount` stayed 0; breakpoint on `VI_HLE_PollRetrace` never hit). Later, EGG's `endRender` slept on its queue forever.
- **Root cause:** the HLE was registered at 0x801B99EC, which in NSMBW is padding before an unrelated function. The pre/post-retrace callback setters were likewise unbound, so `AdvanceRetrace` had nothing to invoke and the waker (0x802BBAA0) never ran.
- **Fix:** `nsmbw_vi_wait_for_retrace.cpp` binds the existing HLE and the two setters.
- **Scope:** NSMBW-specific (class 1).

### IOS IPC family bound at MKW addresses
- **Symptom:** SCInit's `IOS_Open("/dev/fs")` chain parked forever in `OSSleepThread`.
- **Root cause:** `ios.cpp` / `nand_isfs.cpp` register at 0x801937E0–0x801945E0 (MKW). NSMBW's 14 `IOS_*` entry points (0x80224C90–0x80225AE0) all tail-call the submitter at 0x80224A50 and were identified by the command id each writes.
- **Fix:** `nsmbw_ios_ipc_overrides.cpp`.
- **Scope:** NSMBW-specific (class 1).

### DSP task boot hangs polling the mailbox
- **Symptom:** boot stuck in `__DSP_boot_task` (0x801D60B0) polling 0xCC005000.
- **Root cause:** `audio.cpp`'s DSP HLE is at MKW's addresses; the flat DSP register store never answers.
- **Fix:** `nsmbw_dsp_overrides.cpp` binds the five leaves MKW binds.
- **Scope:** NSMBW-specific (class 1).

### `__AXOutInitDSP` spins waiting for the DSP task's init callback
- **Symptom:** spin on `*(r13-0x5100) == 0`.
- **Root cause:** nothing executes DSP microcode, so the callback that sets the flag never fires.
- **Fix:** bind 0x801A1E20 to `AxDspHle::InitForAXOut` (`nsmbw_ax_overrides.cpp`); per-product guest globals in `ax_internal.h`.
- **Scope:** NSMBW-specific (class 1).

### `AIInit` sample-rate calibration never terminates
- **Symptom:** boot hung at 0x8019F644 in `do { s = AISCNT } while (s == prev)`.
- **Root cause:** flat AI register storage; the sample counter never advances.
- **Fix:** bind `AIInit` (0x8019F330) to the HLE (`nsmbw_ai_overrides.cpp`).
- **Scope:** NSMBW-specific (class 1).

## 2026-09-03 — boot ordering, arena, disc

### Constructors ran before the entry point; OSInit wiped the REL images
- **Symptom:** `fProfListMg_c::m_data_p` (0x8042A698) read null; `fBase_make` virtual-called through a null list; the game looped drawing nothing.
- **Root cause:** (1) static ctors and REL `_prolog`s ran before `__start`, whose `__init_data` (0x80004250 → memset at 0x80004600) then zeroed every BSS word they had written. (2) `InitializeDataSections()` places the REL blobs at 0x807685A0+, inside MEM1's arena, which OSInit (0x801AA940) clears — measured at `profileList` (0x8076A828): correct after `__init_data`, zero the instant OSInit returned. On a console RELs load from disc *after* OSInit.
- **Fix:** hook 0x80004040 (a two-instruction leaf `__start` calls exactly once, after BSS clear and OS bring-up, before `main`) restores the four REL images and runs ctors + prologs there (`nsmbw_guest_ctor_hook.cpp`).
- **Scope:** General pattern for any pre-seeded-REL runtime; the hook address is NSMBW-specific.

### Boot stack placed inside the arena; OSInit zeroed its own frame
- **Symptom:** `DVDReadDiskID(block=0x40, buf=0x20)`; `r30 == 0` inside OSInit although the translation of `func_801AA280` saves/restores it correctly.
- **Root cause:** `mem1ArenaLo` was seeded as the DOL BSS end (0x8042FF1C); OSInit's `DCZeroRange(arenaLo, arenaHi−arenaLo)` therefore covered the live stack (`_stack_addr` = 0x8043FF20 from `__init_registers`) and wiped the saved-r30 slot at 0x8043FEE0. The zero propagated into DVDInit.
- **Fix:** `mem1ArenaLo = 0x8043FF20`, above the stack (`nsmbw_product.cpp`). NSMBW-Decomp's `ARENA_HI 0x817f0000` confirmed the upper bound.
- **Scope:** NSMBW-specific (memory-map constant). Lesson general: the arena must not contain the boot stack.

### DI commands through `/dev/di` unserviced
- **Symptom:** DVDInit's first command failed and the DVD state machine took its error path; ReadDiskID never issued.
- **Root cause:** NSMBW reaches the drive via `IOS_IoctlAsync` on `/dev/di` (only two DOL functions touch DI registers); `NAND_IOS_Ioctl_HLE` had no `DI_DEV_FD` case. Commands identified from the functions' own error strings: 0x86 `DVDLowClearCoverInterrupt` (0x801D3840), 0x12 `DVDLowInquiry` (0x801D25B0), 0x70 `DVDLowReadDiskID` (0x801D15E0); plus `DVDReadAbsAsyncPrio` (0x801CEE00) identified by its command-block stores.
- **Fix:** `nsmbw_dvd_overrides.cpp` binds them to MKW's existing HLE (cover-interrupt returns TRUE — with no lid there is never one pending).
- **Scope:** NSMBW-specific (class 1).

### No FST in guest memory — every path lookup failed
- **Symptom:** black screen; `dDvd::loader_c::request` called 4,188 times; `DVDConvertPathToEntrynum("/WIIMJ2DNP.str")` = −1 for a file that exists.
- **Root cause:** `__DVDFSInit` is *inlined* into `DVDInit` (0x801CAE70) — a breakpoint on 0x801CA790 never fired — and latches `OSBootInfo.FSTLocation` (0x80000038) once, early-returning on zero. MKW's `DVDInit_8015EA1C()` publishes the FST but is bound at MKW's address; `SystemBridge::Initialize()` (which reserves 2 MiB for it) is MKW-only. Loading the disc's raw `sys/fst.bin` instead was wrong: the read HLE resolves extents against its own generated FST.
- **Fix:** `SeedLowMemDefaults` makes the 2 MiB reservation below `ipcBufLo` and lowers MEM2 arena hi; `DVDInit_8015EA1C()` runs pre-entry (`nsmbw_product.cpp`).
- **Scope:** NSMBW-specific (class 1); the ordering constraint is general.

### DVD reads rounded to 32 bytes overran indexed files
- **Symptom:** "range extends beyond the indexed DVD file" (218 vs 224, 8789 vs 8800, …).
- **Root cause:** the SDK rounds every read length up to 32 bytes; real discs store files padded.
- **Fix:** `dvd.cpp` allows the overrun and zero-fills the padding.
- **Scope:** General.

### VAT never pushed to aurora on the raw-FIFO path
- **Symptom:** aurora sized vertex format 5 at 3 bytes/vertex; FIFO desynced at byte 3855 of the second draw; ~322 "Ignoring nested GX_CMD_CALL_DL" per run (a symptom of parsing mid-vertex, not a nested list).
- **Root cause:** `gx_dl.cpp` `SyncAppliedVtxStateFromHleReal()` memcpy'd the HLE VAT into the "applied" mirror and marked it applied without calling aurora's `GXSetVtxAttrFmt`, so `SameVtxAttrFmt` compared the value with a copy of itself. MKW's display-list path always pushed first; NSMBW's raw-FIFO route never had.
- **Fix:** clear the mirror row so the push cannot be skipped.
- **Scope:** General (raw-FIFO path).

### Zero-vertex draw wedged the FIFO decoder
- **Symptom:** only two draws ever rasterised; `g_hleGxState.inBegin == true` 24 s in, stuck on vtxFmt 7 — the `fmt=7 n=0` draw NSMBW issues during GX bring-up.
- **Root cause:** the draw handler set `inBegin = true` and only cleared it inside `if (vertsRemaining > 0)`; the command loop runs `while (!inBegin)`, so every later byte was eaten as vertex data.
- **Fix:** a zero-count draw does not enter begin mode (`gx_fifo.cpp`).
- **Scope:** General.

### Guest re-loaded the pre-seeded RELs and zeroed `profileList[1..8]`
- **Symptom:** after the save screen, black; `dScCrsin_c::m_isDispOff` stuck true; a child process stuck in CREATING; `dScene_c::createNextScene()` could not build RESTART_CRSIN; later "BAD PTMF" and `unmapped guest touch` warnings. (First misdiagnosed as a cross-module relocation bug; the translator's blob and `RestoreRelImages()` were verified correct.)
- **Root cause:** `DynamicModuleControlBase::link()` (0x80160080) runs `do_load()`/`do_link()` — and `load_async()` runs `do_load_async()` — for the four RELs, which exist on disc only as `.LZ` the DVD layer cannot decompress; the failed load allocates from `sDylinkHeap` over memory the pre-seed already filled and zeroes it.
- **Fix:** `nsmbw_preseeded_rel_link.cpp` skips `do_load`/`do_link`/`load_async` for exactly those four module names and reports success.
- **Scope:** NSMBW-specific.

## 2026-09-04 — first pixels, input

### GX HLE bound only at MKW addresses (texture load, PE state)
- **Symptom:** `GXLoadTexObj` (0x801C7600) hit 7,000+ times as translated code; `GXSetBlendMode`/`SetColorUpdate`/`SetAlphaUpdate`/`SetZMode` (0x801C8F00/8F50/8F80/8FB0) likewise.
- **Fix:** bound in `nsmbw_gx_overrides.cpp`.
- **Scope:** NSMBW-specific (class 1). Real fixes, but not the black-screen cause at the time.

### `GXTexObj` format decoded from the wrong word
- **Symptom:** the full-screen background quad's texture decoded as `GX_TF_Z24X8` (22) and read back transparent white.
- **Root cause:** `ExtractTexObjMetaFromGuest` trusted `word5` whenever it decoded to *any* valid enum; `word2` (hardware-packed with width/height) said RGBA8.
- **Fix:** prefer `word2` when they disagree (`gx_objects.cpp`).
- **Scope:** General.

### GX BP register-ID table unseeded (commit `0a4d08a`)
- **Symptom:** colour writes masked off, cull mode corrupted; black screen under a correct pipeline.
- **Root cause:** the table `GX_WRITE_RAS_REG` uses to route state writes to BP registers is seeded inside the native `GXInit` override, bound at MKW's address. Unseeded, `GXSetColorUpdate`/`GXSetBlendMode` landed on register 0x00 (genMode) instead of 0x41 (cmode0).
- **Fix:** seed at boot regardless of the binding.
- **Scope:** NSMBW-specific trigger (class 1); the seeding itself is general.

### Startup overlay never dismissed (commit `0a4d08a`, then 2026-09-05)
- **Symptom:** opaque "WiiCompiled" card over correctly rendering output.
- **Root cause:** dismiss hook at MKW's `StrapScene::CheckInput` (0x800077C8).
- **Fix:** NSMBW hook at `dScBoot_c::finalizeState_WiiStrapDispEndWait` (0x8015CFB0); then `settings_overlay::DisableStartupScreen()` per product, since NSMBW's strap screen is itself the first thing drawn.
- **Scope:** NSMBW-specific (class 1).

### Input never wired (PAD/WPAD at MKW addresses; `_wpdcb[0]` null)
- **Symptom:** the save-confirm dialog waited for A forever; keyboard and controller did nothing.
- **Root cause:** `pad.cpp`/`wpad.cpp` bind at addresses that do not exist in NSMBW; `WPADProbe_HLE` returns "no controller" unconditionally; no `WPADRead` equivalent exists. NSMBW's real `WPADProbe` (0x801E1080) reads the `_wpdcb[chan]` control block directly, and `_wpdcb[0]` was null because `WPAD::Init` (0x801DFB90) is replaced wholesale and the linking loop at 0x801DF930 never ran. Wholesale-replacing `mPad::beginPad()` crashed (`guest address 0x0`): it constructs `g_core[]` on first call.
- **Fix, in three generations:** (1) 2026-09-04 vtable patch of `beginFrame` slot 12 + trampoline; (2) 2026-09-05 seed `_wpdcb[0]` as a synced remote (`nsmbw_wpad_overrides.cpp`, kept) + `EGG::CoreController::downTrigger` override (edges only); (3) 2026-09-20 `KPADRead`/`KPADReadEx` internal 0x801ED500 returns one real sample per VI frame (`nsmbw_kpad_overrides.cpp`, commit `33702c4`). Inject where the SDK *samples* input, not where the game consumes it.
- **Scope:** NSMBW-specific (class 1).

## 2026-09-05 → 2026-09-18 — uncommitted stretch

### Wipe-circle diagnostic recursed into itself (self-inflicted)
- **Symptom:** process vanished without output at the STAGE wipe; 27,551 back-to-back `ENTER` lines; Windows reported `STATUS_STACK_OVERFLOW` (the crash handler only catches access violations).
- **Root cause:** the diagnostic override called `InvokeIndirectCpu` on its own address (0x8001B580); once overridden, the translated body is excluded, so "call the real calc()" recursed.
- **Fix:** reimplement the three-line dispatch and call only the non-overridden sub-parts (`nsmbw_wipecircle_calc_diag.cpp`).
- **Scope:** N/A (tooling lesson): an override cannot call through to the function it replaces.

### Strap panes at alpha 0 — chased as a TEV-colour animation bug
- **Symptom:** `GX_TEVREG0` source (0x8043FB08) animated RGB every frame with alpha fixed at 0 across 267 samples; strap text/illustration invisible.
- **Outcome:** the panes were sampling a transparent sliver of their texture — the SU texture-size bug below. The alpha reading was true but not the cause.
- **Scope:** superseded (see 2026-09-20 `GXLoadTexObj` entry).

## 2026-09-19 — first 3D frame (commit `590ae0a`)

### Texture copies clobbered the display-copy registers
- **Symptom:** 2D content as a 143-pixel-wide strip.
- **Root cause:** BP 0x4D (copy stride) and 0x49/0x4A (copy source rect) are shared by display and texture copies; `GXSetTexCopySrc` (0x801C5AA0), `GXSetTexCopyDst` (0x801C5B10), `GXCopyTex` (0x801C63D0) ran translated and overwrote them before the display copy read them.
- **Fix:** `nsmbw_gx_texcopy_overrides.cpp`.
- **Scope:** NSMBW-specific (class 1).

### Indexed matrix loads dead
- **Root cause:** `GXLoadPosMtxIndx` (0x801C9AD0), `GXLoadNrmMtxIndx3x3` (0x801C9B60) unbound — nw4r::g3d loads node matrices by palette index.
- **Fix:** `nsmbw_gx_mtxindx_overrides.cpp`.
- **Scope:** NSMBW-specific (class 1).

### 3D projection cached in `__gx`, never flushed by the display-list HLE
- **Symptom:** projection set but never reached aurora before the scene's display lists ran.
- **Root cause:** NSMBW's `GXSetProjection`/`GXSetCurrentMtx` cache into `__gx` and set a dirty bit at `__gx+0x5FC` that `__GXSetDirtyState` (0x801C5430) flushes from `GXBegin`/`GXCallDisplayList`; the runtime's `GXCallDisplayList` HLE knew nothing of it.
- **Fix:** `NsmbwCallDisplayList_801C9720` invokes 0x801C5430 when the bit is set (`nsmbw_gx_overrides.cpp`).
- **Scope:** NSMBW-specific (class 3).

### Locked-cache DMA never happened — the actual "no 3D" cause
- **Symptom:** every 3D vertex collapsed; view-matrix palettes in main RAM stayed zero.
- **Root cause:** nw4r::g3d computes node matrices in the locked L1 cache (0xE0000000) and DMAs them back with `LCLoadBlocks`/`LCStoreBlocks`/`LCStoreData`. Binding those (`nsmbw_os_lockedcache_overrides.cpp`) was insufficient: the translator inlines them (`inline leaf 0x…` in the shards), so callers wrote SPR 922/923 (DMAU/DMAL) directly and nothing honoured the writes (class 2).
- **Fix:** `PPC_WriteSpr` in `runtime/src/ppc_helpers.cpp` performs the DMA on the SPR 923 trigger bit and calls `GxNotifyGuestRamDmaWrite`.
- **Scope:** General (any title using the locked cache).

### Pipeline cache WAL corruption after an abort
- **Symptom:** after one killed run, every launch aborted `0xC0000409` right after "Using framebuffer size".
- **Root cause:** half-written SQLite WAL in `nsmbw_data/Cache/{pipeline_cache,dawn_cache}.db*`; the prewarm crashed reading it. Config and NAND save ruled out first.
- **Fix:** `ResetPersistentStateForCleanRun()` writes `.last_run_unclean` at start, removes it in `atexit`, and wipes `Cache/` only if the marker survived (`nsmbw_product.cpp`; `NSMBW_KEEP_STATE=1` opts out).
- **Scope:** General.

## 2026-09-20 — cutscene, file select, audio, input, world map, 1-1

### Display-list recording was a dead override (commit `5c4baa9`)
- **Symptom:** cutscene crash `[aurora] unmapped vtx attr 9`; ~98 `GX guest pointer: memory error` lines per run; 10+ FIFO-desync events. The `NSMBW_LOG_FIFO_DESYNC` ring showed draws with `LR=0x801C9690`, inside NSMBW's `GXEndDisplayList`.
- **Root cause:** the host diverts gather-pipe writes into the guest's buffer only while `g_dlRecordState.active`, which only MKW's bound `GXBeginDisplayList` ever set. NSMBW's Begin/End (0x801C95B0 / 0x801C9670) ran translated, so recorded commands executed live and the buffer replayed stale memory. The record state also published wrap/count to MKW's fifo-object address, which is live NSMBW `.data`.
- **Fix:** `nsmbw_gx_displaylist_overrides.cpp` mirrors the guest bookkeeping (dirty flush, `__gx+0x5F8/0x5F9`, state save at 0x80390850) and starts/stops host recording; record state carries the guest fifo-object address (NSMBW 0x803907D0). Memory errors 98 → 0, desyncs → 0.
- **Scope:** NSMBW-specific (classes 1 and 3); the parameterised fifo address is a general runtime change.

### GAME_SETUP stuck in `VoiceEndWait` — audio never advanced (commit `b4f0f8d`)
- **Symptom:** after player-count select nothing happened; `NSMBW_LOG_STATE_CHANGES` showed the last transition `LowBatteryCheck → VoiceEndWait`.
- **Root cause:** only `AIInit` was bound. `AIRegisterDMACallback`/`AIInitDMA`/`AIStartDMA`/getters (0x8019F1F0/F240/F2C0/F2E0/F2F0/F310) ran translated against flat storage, so `__AXNextFrame` never ran and no sound ever "finished". `AIStartDMA` and the getters are inlined into their AX call sites (class 2). The four AX DSP-task callbacks (0x801A1D90/1DA0/1E00/1E10) are reached only through a struct of pointers and were never translated. With audio live, the scheduler's idle loop broke out right after `Audio_HLE_Poll` on every pass and starved `VI_HLE_PollRetrace`, leaving the main thread WAITING in `EGG::AsyncDisplay::beginFrame`.
- **Fix:** bind the AI DMA family (`nsmbw_ai_overrides.cpp`); `dsp.cpp` serves the AI DMA registers (0xCC005030–3A) and starts DMA on the CTRL_LEN bit-15 write; callbacks seeded in `function_map.txt`; early break removed from the idle loop (`os_scheduler.cpp`).
- **Scope:** NSMBW-specific for the bindings; General for the register-level AI DMA and the idle-loop fix. Pitfall: re-seeding from 0x80004000 instead of the entry 0x80004050 drops the entry point.

### `GXLoadTexObj` override dropped the SU texture-size cache (commit `0db7c99`)
- **Symptom:** every 2D layout screen a smeared gradient with a hard band; strap and title elements invisible; `NSMBW_LOG_DRAW_TEXGEN` showed `suScale=1/1` against 628×96 / 198×164 textures while decoded textures and TEV/blend/projection were correct.
- **Root cause:** SU_TS0/1 (BP 0x30/0x31) are written by the guest's `__GXSetSUTexRegs` (0x801C7A10) from the image0/mode0 words the SDK's `GXLoadTexObj` caches at `__gx+0x564` / `+0x584`; the native override never stored them, so the guest computed 1×1. MKW HLEs `__GXSetSUTexRegs` itself.
- **Fix:** the override writes both words under `MKW_RUNTIME_PRODUCT_NSMBW`.
- **Scope:** NSMBW-specific (class 3).

### Raw-FIFO staging buffer reset on overflow (commit `5ffe822`)
- **Symptom:** cutscene item rain: FPS to 1–2, `GX guest pointer memory error 0x58000004`, XF PosMtx warnings, access violation.
- **Root cause:** `g_hleGxState.fifoBytes` was a fixed 4,096-byte array; a single raw draw exceeded it, `pushBytes` reset the buffer and the parser resumed mid-packet.
- **Fix:** growable `std::vector` (observed 16,384 bytes).
- **Scope:** General.

### World-map crashes: cross-module calls, REL `.bss`, REL vtables (commit `b571273`)
- **Symptom:** `missing_target 0x80B6E7A0`, `0x80B73330`; `missing_target 0x0` from 0x808DC34C at the level-entry wipe (a world-map object's vtable word read 0x000254E8 at boot).
- **Root causes:** (1) calls between RELs go through relocations the recursive translator does not follow — 77 targets never translated. (2) `RelFile.BuildImage` copied the REL file's tail (relocation tables) over the `.bss` range instead of leaving it zero, as `OSLink` does. (3) `extract-data-function-pointers` scanned only main.dol's data, so REL vtables yielded no seeds.
- **Fix:** `cross_module_call_target_*` seeds (re-translating a REL needs `--rel-projects` with all four ymls); `BuildImage` stops at `bssOffset` (570 translator tests pass); REL data scanned via `CollectDataSectionFunctionPointerTargets()` (21 `rel_vtable_target_func_*` seeds).
- **Scope:** General (translator) for (2) and (3); (1) is a general limitation with NSMBW-specific seeds.

### Save re-created on every launch (commit `078a0f5`)
- **Symptom:** `wiimj2d.sav` on disk, yet every run replayed the intro; `NSMBW_LOG_NAND` showed `ExistFileCheck → NandSpaceCheck → CreateFile` after `IOS_Ioctlv(READDIR, '/title/…/wiimj2d.sav') -> -106`.
- **Root cause:** the SDK's `NANDGetType` classifies a path by `ISFS_ReadDir`'s *error code*: OK = directory, EINVAL (−101) = file, ENOENT (−106) = nothing. `HandleIsfsReadDir` returned ENOENT for any non-directory.
- **Fix:** return EINVAL for an existing file (`nand_isfs.cpp`); `ResetPersistentStateForCleanRun` keeps the save unless `NSMBW_RESET_SAVE=1`. (A slot is only marked started on first reaching the map, so a run stopped mid-intro still shows "NEW" — game behaviour.)
- **Scope:** General (error-code semantics are part of the HLE contract).

### Levels invisible: viewport/scissor bookkeeping never mirrored (commit `1a07f39`)
- **Symptom:** in 1-1 HUD/hills/clouds drew; sky black, ground, Mario and enemies missing. 351 logged level draws all had `vp=(0,0 0x0)` and `scissor=(-342,-342 1x1)`.
- **Root cause:** `nsmbw_gx_setters_diag.cpp` bound `GXSetViewport` (0x801C9D50) / `GXSetScissor` (0x801C9DA0) without the `__GXData` stores (six floats at `__gx+0x544`; `suScis0/1` at `+0x148/0x14C`); translated readers `GXGetViewportv`, `GXGetScissor` (inlined into `d2d::Multi_c::draw`, `LytBase_c::SetScissorMask`, 0x8008A230) and `__GXSetViewport` restored zeros after each render-to-texture pass. Scissor −342/1×1 is the fingerprint of raw-zero BP registers.
- **Fix:** overrides mirror the SDK stores exactly.
- **Scope:** NSMBW-specific (class 3).

### Regression: 2 px alternation from re-setting `GX_DIRTY_VIEWPORT` (commit `a2642e8`)
- **Symptom:** wrong/black patches on the map, title and levels right after the fix above (black grass on part of the world map); `NSMBW_LOG_VIEWPORT` showed `ox=660` and `ox=662` alternating per frame.
- **Root cause:** mirroring the dirty bit made the guest's `__GXSetViewport` re-emit XF 0x101A–0x101F on every flush with the SDK's +342 centre offset, while aurora encodes/decodes its own viewport with +340.
- **Fix:** store the floats (for `GXGetViewportv`) without the dirty bit; the HLE call already applied the viewport. Mirror the *stores* other guest code reads, not side effects the host already performed.
- **Scope:** NSMBW-specific. **Open:** aurora's +340 vs hardware +342 means guest-written XF viewports (display lists, `GXSetViewportJitter`) are 2 px off.

## 2026-09-21 — texture cache across levels

### Stale tileset after a level change: BP 0x66 (texture invalidate) ignored
- **Symptom:** 1-1 renders correctly; 1-2 (and 1-3 / tower) draw every level-specific tile with a slice of 1-1's grass tileset. Geometry, the shared Pa0 tiles (? blocks, bricks, pipes), sprites and the HUD are all right — only the Pa1 tileset is wrong, and it is the *previous* level's.
- **Root cause:** aurora's static texture cache keys a source on (guest pointer, width, height, format, mips) and only re-checks the bytes after its validation revision is bumped, which only `GX_LOAD_AURORA_INVALIDATE_TEX_ALL` did — the private sub-command the host `GXInvalidateTexAll` emits. NSMBW's `GXInvalidateTexAll` (0x801C7800, not bound; MKW's is bound at 0x80171110) runs as translated code and writes the hardware register instead: BP `0x66001000` / `0x66001100`, which `handle_bp` in `aurora-main/lib/gx/command_processor.cpp` dropped. The level heap is rebuilt at the same addresses between levels, so Pa1_chika's 1024×256 RGB5A3 texture landed exactly where Pa1_nohara's had been, matched the key and was served from cache.
- **Fix:** `handle_bp` treats any BP 0x66 write as `invalidate_static_texture_cache()` (checked before the register value dedup, since the write is a command, not state). Guest write-tracking hooks are installed, so the bump costs a generation compare per texture, not a re-hash. Developer confirmed 1-2 renders with the right tileset; 1-1 self-test run unchanged.
- **Scope:** General (aurora) — any title whose SDK `GXInvalidateTexAll`/`GXInvalidateTexRegion` runs as guest code hits this; MKW only avoided it through its native binding. Class 1 (override at MKW's address is dead for NSMBW), fixed at the register level so it doesn't depend on a per-title binding.

## 2026-09-23 — performance, tile animations, controller

### Frame time dominated by uncached `getenv` on the GX path
- **Symptom:** ~25-40 fps with drops to 10 at 1x; world map at 24.7 fps (overlay, `prof1_t200.png`).
- **Root cause:** 113 `std::getenv("NSMBW_LOG_*")` checks, 81 of them evaluated on every call - per FIFO command, per draw, per uniform build (`command_processor.cpp`, `gx_fifo.cpp`, `gfx/common.cpp`, ...). UCRT `getenv` locks and scans the whole environment case-insensitively each time. `NSMBW_PROFILE_SAMPLER` on the map: the getenv internals were 53.6 % of the main thread's busy samples, called from `aurora::gx::fifo::process`, `HleFifoWrite`, `build_uniform`, `handle_bp`.
- **Fix:** `aurora-main/include/aurora/env.hpp` `AURORA_ENV("NAME")` - one cached lookup per call site (valid because nothing in the process writes its environment after startup). All 113 sites converted mechanically.
- **Scope:** General (every diagnostic switch in the shared runtime/aurora was on the hot path; any title pays it).

### Per-frame diagnostic logging on the steady-state path
- **Symptom:** same run; transitions also lagged.
- **Root cause:** unbuffered stderr/stdout lines every frame from settled investigations: `SelectThread: entering idle loop` (several per frame, ~15 % of main-thread time), the tick-pump heartbeat (three `printf`s every 30 ticks), and the wipe-circle dump (six lines per frame of every wipe). Each line is a synchronous `WriteFile`.
- **Fix:** gated behind `NSMBW_LOG_IDLE_THREADS`, `NSMBW_LOG_HEARTBEAT`, `NSMBW_LOG_WIPE` (`os_scheduler.cpp`, `nsmbw_tick_read_pump.cpp`, `nsmbw_wipecircle_calc_diag.cpp`).
- **Scope:** NSMBW-specific diagnostics; the class (unconditional logging on a per-frame path) is general.
- Result of both, measured by the overlay only so far: 60.0 fps on the world map and in 1-1 at 1x (`coin1_t160/170.png`, was 24.7 on the map). A post-fix profiler run has not been done yet.

### Placed coins (and other animated tiles) frozen
- **Symptom:** coins placed in levels never spin; star coins and coins from blocks (3D actors) do.
- **Root cause:** NSMBW animates tiles by rendering each frame (e.g. the spinning 3D coin, `0x8008A780`: `YrotM(dCoin_c::m_shapeAngle)` -> CALC_WORLD/VIEW/MAT -> DRAW_OPA) into a 32x32 EFB area and `GXCopyTex`-ing it into the tile's slot *inside* the tileset atlas: `GXSetTexCopyDst(1024, 1024, RGB5A3)` = the atlas pitch, destination = atlas base + slot offset (1-1: six copies into the 1024x1024 texture at 0x10332960, offsets 0x1E00, 0x1F00, 0x10F00, 0x11000, 0x11100, 0x11E00; `NSMBW_LOG_TEXFMT` now also prints `NSMBW_TEXCOPY` lines). aurora kept copies GPU-only, matched them to textures by exact start address only (`find_copy_texture_for_texobj`), and treated the destination width/height as the copy's output size. The atlas is uploaded from guest RAM, which never received the frames.
- **Fix:** `GXCopyTex` (`aurora-main/lib/dolphin/gx/GXFrameBuffer.cpp`): a destination pitch wider than the copied rectangle marks a sub-rectangle copy; the GPU copy is sized to the rectangle (it was 1024x1024 x internal scale per tile per frame) and `efb_ram::schedule_strided` (`efb_ram_copy.cpp`) reads it back frame-latently and scatters each block row at the destination pitch, then `notify_guest_write`s the span so the atlas re-uploads. Developer confirmed placed coins spin.
- **Scope:** General (aurora) - SDK semantics of `GXSetTexCopyDst` width as pitch; any title that updates part of a texture with an EFB copy hits it.
- Ruled out on the way: `dCoin_c::execute` runs every frame (angle advances, `NSMBW_LOG_COIN`); the drawing thread's GQRs are the standard 0x00040004/0x00050005/0x00060006/0x00070007 and `YrotM` gives the correct matrix with them. An early test that returned identity had run on another guest thread's registers (GQR = 0, normal for a thread that never called `G3dInit`).

### Gamepad left stick did nothing
- **Symptom:** Switch Pro Controller: buttons and d-pad work, stick does not.
- **Root cause:** `TranslatePadToWpad` only read `PADStatus.button`; the stick lives in `stickX/stickY`.
- **Fix:** stick past 50/127 on an axis sets that d-pad direction (`nsmbw_kpad_overrides.cpp`). Remap menu (`settings_overlay.cpp`) labels the PAD slots with their Wii meaning for NSMBW (1, 2, +, -, Shake...); config keys unchanged.
- **Scope:** NSMBW-specific. Developer confirmed stick, keyboard (+/-/C) and the remap labels on a Switch Pro Controller.

### Water, lava and poison never visible
- **Symptom:** liquid levels play (swimming, lava kills) but no water surface, tint or lava is drawn.
- **Root cause:** bug class 1 + 3 together. All liquids are drawn by raw GX code in main.dol (`0x8000AFA0` and the helpers `0x8000B530..0x8000CA50`, reached from AC_BG_WATER/LAVA/POISON's `m3d::proc_c` draw slots via `m3d::proc_c_drawProc` 0x801650E0). BP 0x41 (cmode0) holds blend mode *and* colour/alpha update. NSMBW binds `GXSetBlendMode`/`GXSetColorUpdate`/`GXSetAlphaUpdate` natively (aurora's `__gx->cmode0` copy), but `GXSetDither` (0x801C90D0) was only bound at MKW's address, so it ran as guest code and re-sent the *guest's* cmode0 copy (`__GXData+0x220`), which no native setter updates: blend none, colour and alpha update off. Every liquid routine calls it after setting blend/colour update. `NSMBW_LOG_LIQUID` (stream-ordered: a GX debug marker from the `GXLoadTexObj` binding arms aurora's per-draw log) showed the liquid draws with `colorUpdate=0 alphaUpdate=0 blend=0`.
- **Fix:** bind 0x801C90D0 to the existing `GX__SetDither_80172930` (`nsmbw_gx_overrides.cpp`, shard manifest regenerated). After: all 240 captured liquid draws `blend=1 src=SRCALPHA dst=INVSRCALPHA colorUpdate=1`; developer confirmed water (1-4) and lava (8-Castle) draw.
- **Scope:** NSMBW-specific binding; the class (a register shared between bound and unbound SDK setters) is general - any shared-register setter left unbound re-sends a stale guest copy.
- **Open:** afterwards the sky above the waterline looks darker than on hardware (developer screenshot vs a 1-4 reference video). Not the liquid geometry (the captured surface draws are 8-unit columns from the crest to y=-8) and not dMaskMng's darkness overlay (it never set a TEV colour in the demo runs). Suspect another `GXSetDither` caller whose draws changed with the binding (tile animator 0x8000A3D0, BG/tile code 0x8008A9C0-0x8008BA00, EGG::StateGX 0x802D32D0, ...). `NSMBW_DITHER_LEGACY=1` restores the old behaviour for every caller outside the liquid renderer for an A/B check (`projects/nsmbw/tools/capture_on_log.ps1`); not run yet.

## 2026-09-26 — EFB copy addressing, World 2 map (open)

### GPU copies registered under the virtual address, textures looked up under the physical one
- **Symptom:** found while chasing the black World 2 map ground: the map's light-texture copies go to `0x80F67700...` (cached) and are sampled through texture objects at `0x00F67700...` (physical).
- **Root cause:** guest memory is several host mappings of one backing store (physical / cached / uncached views), so `GuestToHostPtr(0x80F67700)` and `GuestToHostPtr(0x00F67700)` are different pointers to the same bytes. `WriteGuestTexObj` canonicalises texture addresses; `GX__CopyTex` passed the game's address through, and aurora matches copy textures by exact pointer.
- **Fix:** `GXCopyTex(GuestToHostPtr(CanonicalizeGxMainRamAddress(da)), ...)` (`runtime/src/hle/gx/gx_copy.cpp`). `NSMBW_LOG_COPYMATCH` afterwards: 194 cached-copy hits for the map's 32x32 light textures. Did **not** by itself fix the W2 ground.
- **Scope:** General (runtime) - any title copying to a cached/uncached address and sampling through another view.

### World 2 map ground black (fixed 2026-09-27 - see that day's entry; the theory below was wrong)
- **Symptom:** World 2 map: paths, props and UI draw, the sand ground is solid black (developer screenshot; reproduced in the portable test copy with a save parked in W2). Other worlds fine.
- **Established (each by a capture):** the ground draw uses the 256x256 CMPR sand texture (decodes fine) x two 32x32 RGBA8 light textures sampled by normal (texgen MTX3x4 from NRM, tex matrix 33/36, dual-tex post matrix 67/70, normalize) x vertex colour. Light textures are rendered each frame (EGG LightTexture, 640x72 strip at y=456, ramp textures 64x4 I8) and copied; dumped via readback they are bright (avg RGB ~190,189,140 / specular ~57,61,54). Vertex colour = FF FF FF FF (1-entry indexed array). Normals: S16 frac 14, sane. All three rows of tex 33/36 and post 67/70 sane; dualTex=1; post row 2 = (0,0,0,1). Worked through for an up-facing normal the lookup lands near the bright centre.
- **Ruled out:** strided-copy rule (all map copies have dst == src size), fog (`NSMBW_DEBUG_NO_FOG`), lighting (`NSMBW_DEBUG_NO_LIGHTING`), copy lookup (fixed above, now hits), light-texture content, vertex colour, normals, matrices, SU scale (only used for indirect fixed-point UVs).
- **Superseded theory:** the ground is drawn correctly and later masked/covered by a full-screen pass. The map makes one 640x332 A8 (alpha) EFB copy per frame, and the ground draw has alpha update off - a composite that uses EFB alpha as a mask would black out whatever never wrote alpha. Next: find the draw that samples that A8 copy and what it does with it (`NSMBW_ARM_ON_TEX=640x332:39`-style arming, or dump the A8 copy with the readback switch).
- **Scope:** Unconfirmed.

## 2026-09-26 — Output quality vs Dolphin (aspect, render scale, copy filter)

### Title and levels shown at 4:3 inside a black border
- **Symptom:** in a 16:9 window the picture filled a 1500x873 box of a 2000x1125 window (measured on a `PrintWindow` capture), with bars on all four sides; less of the scene visible left/right than in Dolphin.
- **Root cause:** bug class 1. `SCGetAspectRatio_HLE` (`runtime/src/hle/sc.cpp`) was registered only at MKW's 0x801B1BE4. NSMBW's copy at 0x801DD310 ran translated, read the emulated SYSCONF (IPL.AR), got 4:3, and the game letterboxed its 16:9 scene inside the 640x480 frame. The presenter then fitted that frame as 4:3 in the 16:9 window (pillarbox).
- **Fix:** bind 0x801DD310 to the HLE (`projects/nsmbw/native/nsmbw_sc_aspect_ratio.cpp`, shard manifest regenerated; the function writes only its own stack, so there is no guest bookkeeping to mirror). The game then renders anamorphic 16:9 (squeezed into the 640-wide frame), so `InitializeAuroraWindow` also calls `VILockAspectRatio(16, 9)` when `widescreen` is on (`runtime/src/product/nsmbw_product.cpp`). After: in a 2560x1417 window the picture is 2518x1417, which is 16:9, and the framing matches Dolphin's.
- **Scope:** NSMBW-specific binding. The present-aspect lock is general to any title on this init path.

### F10 render scale lost on every launch
- **Symptom:** the resolution picked in F10 was saved to Config.toml but each launch rendered at 1x (`Using framebuffer size 640x528 scale 1`).
- **Root cause:** `ResetPersistentStateForCleanRun` wrote `resolution_multiplier = 1` on every launch, and NSMBW's `InitializeAuroraWindow` never called `VISetFrameBufferScale` (MKW's `main.cpp` does).
- **Fix:** the reset keeps the saved scale (it only pulls values above 4x down to 4x), and init applies it; `NSMBW_RES_SCALE=<n>` overrides it for test runs (`nsmbw_product.cpp`). After: a normal launch with 4 saved logs `scaledDst=2560x1920 rect=(0,0,2560x1824)` (`NSMBW_LOG_COPYDISP_GEOM`) from the first frame.
- **Scope:** General to this init path (not title behaviour). The 4x cap reads config inside the reset and may run before Config.toml is loaded (its log line printed 1x during a 4x run), so the cap is **untested**.

### Edges blurred compared to Dolphin at the same resolution
- **Symptom:** at 4x the 3D edges and logo were visibly softer than in Dolphin (developer's side-by-side screenshots).
- **Root cause:** the NSMBW init never set `AuroraConfig::disableCopyFilter` (MKW's `main.cpp:1327` sets it from Config.toml, default true), so it was zero, meaning `false`. The display copy therefore applied the game's vertical deflicker filter: each line is averaged with its neighbours, and at 4x the taps are 4 rendered rows apart (`copyFilterRowStride` = 1824/456). The F10 checkbox reads Config.toml and showed the filter disabled while it was active.
- **Fix:** `config.disableCopyFilter = RuntimeConfigFile::DisableCopyFilter(true)` in `InitializeAuroraWindow`. Developer confirmed the output is now as sharp as Dolphin. No controlled A/B capture was taken: the scripted one failed, and an earlier pair landed on different scenes.
- **Scope:** General to this init path. "Deflicker" is a CRT-era smoothing the Wii applies when copying the frame out; Dolphin disables it by default too.

### Dolphin texture packs ignored
- **Symptom:** `texture_replacements = true` in Config.toml had no effect in NSMBW; aurora never logged `Indexed N texture replacements`.
- **Root cause:** same gap as the copy filter: `InitializeAuroraWindow` never set `AuroraConfig::allowTextureReplacements` / `allowTextureDumps` (MKW's `main.cpp` does), so both stayed false.
- **Fix:** set both from Config.toml (`nsmbw_product.cpp`). aurora also logs `texture_replacement: loaded <file>` once per file it loads (`aurora-main/lib/gfx/texture_replacement.cpp`). Verified with nymo's HD HUD Tweaks (GameBanana 480785, a Dolphin pack: `SMN/` copied unchanged into `build_nsmbw/nsmbw_data/texture_replacements/`). Result: `Indexed 36`, and 11 files loaded during boot, title, map and a level: 8 font sheets (64x1024 IA4) and the 40x40/48x48 HUD and map icons. So aurora's XXH64 naming matches Dolphin's for these formats. Developer confirmed visually. The 24 MotionHint textures were not exercised: the game shows that hint only to players who haven't used the shake/spin yet.
- **Scope:** General to this init path. Hash compatibility is confirmed only for IA4 and RGB5A3 so far; palette (CI) formats are untested.

### Item boxes, bricks and coins untextured above 1x (the "item box regression")
- **Symptom:** above 1x render scale, ? blocks are flat yellow squares, bricks show vertical stripes and coins vanish. 1x is fine (developer, confirmed by a direct 1x/4x switch). Texture replacement on/off made no difference.
- **Root cause:** NSMBW's animated tiles draw each frame into a 32x32 scratch area of the EFB at y=456 and copy it into its slot of the 1024-wide tileset atlas in guest RAM (strided copy, written back via `efb_ram::schedule_strided`). Above 1x the GPU copy is larger than the slot, so `ensure_native_texture` blits it down to native size first. That blit's uniform set `flags.w` (the clamp's max V) to 0, and `clamp_copy_uv` pinned every sample to row 0. The written-back tile was its top row smeared downward. `NSMBW_LOG_TILECOPY` confirmed the copy geometry itself was correct at 4x (`src=(0,456 32x32) -> render=(0,1824 128x128) rt=2560x2112`). This blit runs only when the copy is scaled, which is why the regression "came and went": it tracked the render scale, which was forced back to 1x on most launches until today.
- **Fix:** max V = 1 in `nativeBlitUniform` (`aurora-main/lib/gfx/efb_ram_copy.cpp`). After: 4x capture of 1-1 shows textured ? blocks, bricks and coins.
- **Scope:** General (aurora). It affects every >1x readback of a scaled copy into guest RAM, in any title. Remaining limitation: those tiles are written back at native resolution, so they look 1x next to the 4x scene. A scaled tile cache is being built for that.


## 2026-09-27

### Unattended self-test runs stall at file select
- **Symptom:** with `NSMBW_AUTO_PRESS_SELFTEST=1` the run reached file select (profile 0xA) and stopped there. This happened with both the new action-binding input path and `NSMBW_LEGACY_PAD_MAPPING=1`, so input translation was ruled out.
- **Root cause:** the self-test only synthesizes A/2 presses during its first `NSMBW_AUTO_PRESS_TICKS` ticks (default 1200). All 20 presses (every 60 ticks) were used up before file select accepted one. With a 4000-tick window, the same build reached the map and 1-1.
- **Fix:** default window 4000 (`projects/nsmbw/native/nsmbw_tick_read_pump.cpp`). A default run then reached 1-1 in ~30 s.
- **Scope:** NSMBW-specific (test tooling only; no effect on real play).

### NSMBW never published the translated-function registry
- **Symptom:** every indirect call (virtual calls, function pointers) resolved through `FindByAddressPtrSlow` under the registry mutex (2.4 % self plus lock time in a 1-1 profile), and the raw-dispatch fast path was never enabled.
- **Root cause:** only MKW's `main.cpp` calls `TranslatedFunctionRegistry::Finalize()`. Calling it for NSMBW failed validation, because the shared runtime registers `PPCMfhid2_HLE_8012e630` (an MKW-address HLE, `runtime/src/hle/os/os_init.cpp`) that NSMBW's generated dispatch table correctly does not list, and the validator treated any unlisted translated winner as fatal.
- **Fix:** `nsmbw_product.cpp` calls Finalize (guarded). `abi_bridge.cpp` puts unlisted translated winners in the dynamic raw-dispatch list and logs a count instead of failing. Log: "registry finalized", "omits 1 translated winner(s) (first 0x8012e630)". The game ran boot -> 1-1 -> map repeatedly afterwards.
- **Scope:** General (any product whose generated table does not cover every shared-runtime registration); the stray MKW-address HLE registration itself is the recurring cross-product class and is still registered.

### Tileset atlas decoded, hashed and uploaded every frame
- **Symptom:** RGB5A3 decode was the top self-time function in 1-1 (10.7 %), plus XXH hashing and a 4 MB upload per frame.
- **Root cause:** animated-tile copies write the atlas's RAM every frame, so the texture cache saw new bytes and re-decoded the whole 1024x1024 atlas. The scaled tile cache then replaced the result with its GPU composite anyway. At 1x the cache was off entirely.
- **Fix:** `scaled_tile_cache::lookup_unchanged` returns the composite while the bytes outside the tile slots are unchanged, and `gx.cpp` tries it before decoding; the cache now also runs at scale 1. Verified at 4x and 1x: tiles animate, and the decode is gone from the profile.
- **Scope:** General (any title that EFB-copies into a texture it also samples); the atlas layout itself is NSMBW's.

### Saved F10 settings ignored at startup (interpolation 180 needed re-selecting)
- **Symptom:** Config.toml said `frame_interpolation_fps = 180`, but interpolation stayed off until 180 was picked again in F10 (developer; `NSMBW_LOG_INTERP` logged `target=0`). The saved volume/mute were ignored too.
- **Root cause:** `settings_overlay::InitializeRuntimeSettings()` applies them, and only MKW's `main.cpp` called it.
- **Fix:** `nsmbw_product.cpp` calls it after the window's first frames. After: `target=180` from the first logged window.
- **Scope:** NSMBW-specific init path (the class - NSMBW's `main` skipping something `main.cpp` does - is general).

### 180 FPS interpolation stalled the game (Dawn lock held by a blocking surface acquire)
- **Symptom:** at 180 FPS target, ~130 FPS presented and the game itself fell to ~51 real frames/s (60 with interpolation off); worse on the world map.
- **Root cause:** the presenter's `GetCurrentTexture` blocked 6-59 ms per present inside Dawn's device lock. That stalled the worker's seal, which stalled the producer's `fifo::drain`. Measured with `AURORA_LOG_WORKER_TIMING` / `NSMBW_LOG_INTERP`, see the progress log. Contributing: per-frame RAM readbacks of GPU-owned tile copies, and a texture-cache sweep that re-ran on every insert.
- **Fix:** wait for the previous present's GPU work outside the lock before acquiring (`aurora.cpp`); skip RAM write-back for tile copies the scaled tile cache owns (`GXFrameBuffer.cpp`, `scaled_tile_cache.cpp`); amortized cache sweeps (`gx.cpp`). After: 120 mode locked; 180 improved but not locked.
- **Scope:** General (aurora). 180 remains partly open.

### World 2 map ground black: palette (CI) textures never got their palette
- **Symptom:** World 2 map sand ground solid black; paths, props, UI fine (developer; reproduced with the portable test copy parked in W2).
- **How it was found:** the 2026-09-26 trace had armed on 256x256 CMPR draws, which turned out to be the fortress, so every "ground input" it verified belonged to another draw. New `NSMBW_DEBUG_TEXWHITE=<w>x<h>:<fmt>[,...]` (aurora `gx.cpp`) samples solid white for textures of those shapes. Light textures white: ground still black. A group of large textures white: dunes appear. Bisected to the two CI8 textures (128x128 and 256x128, TLUT 0).
- **Root cause:** two layers. (1) Bug class 1: `GXInitTlutObj` / `GXLoadTlut` were bound only at MKW's 0x80170F80 / 0x80170FA8, so NSMBW's 0x801C7660 / 0x801C7690 ran translated and aurora never got a palette. (2) Binding them was not enough: NSMBW's NW4R g3d fills its `GXTlutObj`s itself, so the `GXInitTlutObj` HLE is never called (`NSMBW_LOG_TLUT` showed GXLoadTlut calls and no init), and the HLE load saw an unknown object -> empty palette.
- **Fix:** bind both at NSMBW's addresses (`projects/nsmbw/native/nsmbw_gx_overrides.cpp`, shard manifest regenerated). The `GXLoadTlut` HLE (`runtime/src/hle/gx/gx_texture.cpp`) decodes objects the HLE never initialized from their guest bytes, laid out as `GXInitTlutObj` writes them: +0 format bits 10-11, +4 physical address >> 5 in bits 0-23, +8 u16 count. The first attempt masked 21 address bits and read MEM1 garbage for these MEM2 palettes: grey dunes. With 24 bits: golden sand (screenshot). Title, W1 map and 1-1 unchanged.
- **Scope:** NSMBW-specific bindings. The guest-byte decoding is general to any title whose engine builds TLUT objects without `GXInitTlutObj`. Also found: aurora's BP 0x65 handler treats the TMEM address bits as a TLUT slot index, which only matters for palettes loaded via display lists (not the case here) - left as an open item.

### Build folder not runnable on another PC: `wii_bootstrap` and `dsp_coef.bin` never copied
- **Symptom:** the first run on a second PC (a friend's; exe + DLLs copied over, own disc extracted) failed twice, one file per launch. First at NAND init: "Unable to initialize managed NAND: ...\WiiCompiled\NAND". Then, after that folder was supplied, right after `AIInit`: `libc++abi: terminating due to uncaught exception of type std::runtime_error: Missing bundled Wii DSP coefficient ROM (dsp_coef.bin)`. Never seen on the development machine.
- **Root cause:** both files are looked up next to the exe first. If they aren't there, the lookup walks up from the working directory to `runtime/assets/` (`runtime/include/nand_path.h:60`, `runtime/src/hle/audio/ax_mix.cpp:34`), so any run inside this checkout found them in the source tree. The copies that put them next to the exe live in `mkw_configure_product()` (`runtime/cmake/PublicProducts.cmake`), which NSMBWCompiled doesn't call. Its comment said NSMBW didn't need those assets "yet"; that stopped being true once NAND saves (2026-09-20) and the AX mixer came online, and nobody revisited it. *DSP coefficient ROM*: a fixed table in the Wii's audio chip that the mixer uses for resampling. *wii_bootstrap*: WiiConnect24 template files copied into a fresh emulated NAND.
- **Fix:** `runtime/cmake/NsmbwProduct.cmake` now copies both next to the exe after every link (MKW's `initial_pipeline_cache.db` is left out on purpose: it holds Mario Kart shader recipes, and aurora only warns when it's missing). New `projects/nsmbw/tools/package_nsmbw.ps1` builds `dist\NSMBWCompiled-<commit>.zip` from an explicit required-file list and fails if any file is missing, with `PLAYING.txt` (setup steps for players) included. Verified by unzipping the package into a folder outside the repo, so the fallback can't reach `runtime/assets/`. It ran 40 s through boot, title and the opening movie (profiles 0 → 6 → 7 → 5 → 8), past NAND init and `AIInit`. The same folder with `dsp_coef.bin` deleted reproduced the friend's exact exception after 7 s. The NAND *seeding* path wasn't exercised, because this machine's NAND already exists and seeding only copies missing files. The friend's successful run covers it.
- **Scope:** NSMBW-specific build config. The class is general: the NSMBW product skipping a step MKW's product setup does, like `InitializeRuntimeSettings` above. Any test run inside the checkout hides the gap.
- **Commit:** `70304b2`.

### 180 FPS interpolation below target at 4x (presenter blocking inside Dawn's device lock)
- **Symptom:** 4x / 180 target: ~130-160 FPS presented, the game itself below 60 on the map (follow-up to the 2026-09-27 entry).
- **Root cause:** aurora runs Dawn with `ImplicitDeviceSynchronization`, so every Dawn call shares one mutex. The presenter waited for GPU completion inside it (`WaitAny`, and before that `GetCurrentTexture`), which stalled the frame worker and the game. Separately, D3D12's Immediate swapchain has only 2 buffers, so each present had to wait for the GPU to finish the present two back (~5 ms of queue latency against a 5.5 ms budget).
- **Fix:** poll GPU completion with `ProcessEvents` + sleep outside the lock, for present N-2; interpolated replay slots skip resolve-only passes; Mailbox present mode on D3D12 (`aurora.cpp`, `gfx/common.cpp`, `webgpu/gpu.cpp`). Evidence: `AURORA_DEBUG_SKIP_SLOT_PRESENT` A/B, `GetCurrentTexture` timing, 2-vs-3 in-flight test (see the progress log). After: 1-1 at 180.0, map mostly 162-180.
- **Scope:** General (aurora presentation).

### Wii Remote tilt never reached the game (tilt lifts, remote wire and door could not be steered)
- **Symptom:** no input could tilt the remote. The only accelerometer input was shake. In the first test with tilt keys bound, `NSMBW_LOG_TILT` showed acc.z following the key while the game's tilt angle (`dGameKeyCore_c+0x8E`) stayed 0.
- **Root cause:** bug class 3 (dropped bookkeeping). The game's tilt getter `getAccVerticalAngleX` (0x800B5CA0) returns `+0x8E`. For a remote with no extension, `func_800B61F0` sets that to `0x4000 * KPADStatus.acc_vertical.y` (`+0x54` Vec2, copied in by 0x800B5CB0). The SDK's KPAD read derives `acc_vertical` from the accelerometer (0x801EB170: `(sqrt(ax²+ay²), -az) / |acc|`, smoothed). Our `KPADRead` override (0x801ED500) replaces that read and zeroed the whole struct, so `acc_vertical` was always (0, 0). The acc.z path I read first applies only with an extension attached (`+8 != 0`).
- **Fix:** new in-course actions "Tilt remote left/right", default A/D and right stick left/right; sticks tilt in proportion (`NsmbwControlsReadTilt`, `runtime/src/product/nsmbw_controls.cpp`). The KPAD override writes acc.z = t and `acc_vertical = (sqrt(1-t²), -t)` for tilt amount t, which is what a face-up remote tilted by asin(t) reports (`projects/nsmbw/native/nsmbw_kpad_overrides.cpp`). t eases 0.25 per tick so a z jump can't mask a shake. Verified in 1-1 with `NSMBW_LOG_TILT` on a portable copy: holding D takes the game angle 0 → -0x4000, holding A takes it 0 → +0x4000, and both return to 0 on release. `ext=0` confirms the no-extension path.
- **Sign:** first derived from KPAD's axis conversion (0x801EB2A0: acc.z = +raw Y) plus the Wii Remote convention that raw Y is positive with the pointer end up. That was **wrong**: the developer tested on a tilt platform and A tilted it right, D left. Flipped by observation (tilt right = -acc.z = positive game angle); after the flip `NSMBW_LOG_TILT` shows D -> +0x4000, A -> -0x4000. The actual platform direction after the flip still needs the developer's confirmation. Tilt actors are placed in course files 01-05 (`AC_WIRE_REMOCON`) and 01-20 (`EN_LIFT_REMOCON_TRPLN`); found by mapping the sprite table at 0x8030A340 to profiles and scanning `Stage/*.arc`.
- **Scope:** NSMBW-specific binding. The class is general: an override of an SDK read must fill every field the SDK derives that the game consumes, not just the raw inputs.


### REL images overwritten by the dylink heap (blank "return to the map?" text)
- **Symptom:** the pause menu's Exit confirmation had no text. `NSMBW_LOG_MSG` showed its main message lookup failing (group 0, index `0x46520000`, no entry). `d_profileNP`'s `dYesNoWindow` MainMsgIDs table (guest 0x8076A5F8) read `... 62 | 0x46520000 0x004FCFA0 0 0 | 67` against `... 62 | 63 64 65 66 | 67` in the REL file, so the prompts using entries 12..15 were affected (RETURN_TO_MAP, BACK_TO_COURSE_SELECTION, GOT_ALL_STAR_COINS_ALL_WORLDS, QUICK_SAVE).
- **Root cause:** `RestoreRelImages()` copies the four RELs to their retail addresses at the start of boot, and the game's own load/link is skipped. Those addresses lie inside the game's 5 MB dylink ExpHeap (logged as [0x80767660, 0x80C675D8)), which never allocated them. During `DynamicModuleCallback::InitCallback` the game allocates ~8 KB from that heap and frees it. Freeing merges the block but leaves the split point's free-block header in memory: magic `'FR'` (0x4652), size 0x4FCFA0 (up to the heap end), at 0x8076A628, inside `d_profileNP`. On a console the REL is loaded after that and overwrites the stale header; here the REL was already there. Found with `NSMBW_WATCH_WRITE=8076A628` (value correct at tick 0, header by tick 4-11) and a dump of the heap's block lists. *Heap* here means the region the game allocates from; memory the allocator was never told about can be handed out again.
- **Fix:** `createDylinkHeap` (0x8016EC60) is overridden with a structural copy that, right after creating the heap, reserves each REL's range while the heap is still empty (`projects/nsmbw/native/nsmbw_dylink_heap_reserve.cpp`). Each block is placed exactly with a padding block that is freed afterwards. Block size is fixSize + bssSize from the .rel header, the size the console's loader shrinks each REL to; the retail addresses fit that exactly. A gap too small to pad (0x10 bytes before `d_en_bossNP`) is absorbed by the previous block. A first attempt reserved at link time instead: too late for the transient allocation, and the later RELs missed their addresses. Evidence (portable copy, boot to 1-1): `4 of 4 REL ranges reserved`, each at its image address; the watched word stays 63 from tick 0 onward; no failed text lookups. The text on screen has not been confirmed yet (a scripted run never reached the window: arrow keys sent by `keybd_event` without the extended flag arrive as numpad keys).
- **Scope:** General class (any port that pre-places code or data inside memory a guest allocator manages must reserve it through that allocator); the addresses and sizes are NSMBW's.

## 2026-10-11 — v0.1.0 release setup

### First-run setup needed hand-editing Config.toml, and its text said "Mario Kart Wii"
- **Symptom:** testers had to extract the disc in Dolphin and type `dvd_root` into Config.toml (see the 2026-09-27 open items). The template and the DVD error popup pointed at a "Mario Kart Wii DATA directory".
- **Root cause:** no setup UI; the runtime only reads an extracted disc folder, and the strings come from the shared MKW runtime.
- **Fix:** release builds (`-DNSMBW_RELEASE=ON`, `build_release\`) run `NsmbwEnsureDiscFolder()` before DVDInit (`runtime/src/product/nsmbw_disc_setup.cpp`). If `dvd_root` is not a valid extracted disc, it asks for a disc image, extracts it with the bundled `DolphinTool.exe extract -g` (Dolphin 2609a) into `disc\` next to the exe, checks `sys\boot.bin` for SMNP01 rev 1, and writes `dvd_root` with TOML escaping, so the backslash parse error can't happen. The Config template and DVD error text say NSMBW under `MKW_RUNTIME_PRODUCT_NSMBW` (`runtime_config.h`, `dvd.cpp`). Verified from the packaged zip, extracted outside the repo in portable mode with `NSMBW_SETUP_IMAGE=<rvz>`: 1217 files (342 MB, SMNP01) extracted, `dvd_root` saved, and the scenes ran BOOT → 6 → 7 → 5 → 10 → 8. The dialogs themselves were not clicked through by a script.
- **Scope:** NSMBW-specific (release packaging). The DolphinTool approach would work for any title.

### Second controller never joined (multiplayer impossible)
- **Symptom:** with two controllers, both moved Mario; no second player could join.
- **Root cause:** the input HLE was built for one Wii Remote. `_wpdcb` was seeded for channel 0 only, so `WPADProbe` reported channels 1-3 as having no controller. `WPADGetInfoAsync` and the `KPADRead` override (0x801ED500) answered only channel 0, with one global hold/shake/tilt state. And `nsmbw_controls.cpp`'s `ActivePads()` merged every gamepad into that one remote. (`mPad`'s 0x8042A758, which the old code set to 1, is a polling interval in `beginPad` 0x8016F360, not a player count; it was left at 1.)
- **Fix:** player N = the Nth connected gamepad (the overlay's port-0 pad first), and the keyboard belongs to player 0 (`NsmbwControlsReadWpad/ReadTilt(chan)`, `NsmbwControlsPlayerCount`). `KPADRead` keeps per-channel state (`nsmbw_kpad_overrides.cpp`). `NsmbwWpadSetConnectedCount` marks channels below the player count connected and the rest disconnected each frame, and `WPADGetInfoAsync` answers those channels with LED = 1<<chan (`nsmbw_wpad_overrides.cpp`). Verified so far: single player still boots to a level (`connected remotes: 0 -> 1`). A second controller joining was verified later by the developer (reported 2026-10-31).
- **Scope:** Unconfirmed (needs a two-controller test). The class is general: per-channel SDK state faked for channel 0 only.

## 2026-10-12 — button glyphs

### Keyboard glyphs spelled key names; glyphs jagged without a texture pack
- **Symptom:** Kenney's keyboard glyphs for Backspace/Enter/Shift/Space/Tab are words, unreadable at prompt size. Without an HD pack, every glyph's thin outline broke into jaggies.
- **Root cause:** without a pack the patched base is the native picture font (32 px cells), and a 128 px glyph was point-sampled into it: one source sample per destination pixel, so most of the glyph's pixels were dropped.
- **Fix:** `projects/nsmbw/tools/draw_key_icons.py` redraws those five as symbol keycaps (called by `import_kenney_glyphs.py`). `aurora-main/lib/gfx/texture_replacement.cpp` bilinearly upscales the base before patching and averages an n×n sample grid when shrinking a glyph. Commit `812ad7d`. Compiles; not re-checked on screen.
- **Scope:** Unconfirmed (no on-screen check). The class is general: point-sampled downscaling of replacement art.

---

## 2026-10-16 — shader cache

### Shader cache thrown away on every launch (0.5 s stalls in the first minute)
- Symptom: every launch recompiled all ~230 pipelines on first use. Frames of 150-590 ms in the first ~40 s, against a 30 ms worst frame with a warm cache (same exe, save and route, 2026-10-16 A/B). Every test log began with "Dawn cache schema changed; recreating", which is what a brand-new DB logs.
- Root cause: `ResetPersistentStateForCleanRun` (`nsmbw_product.cpp`) deletes `pipeline_cache.db`/`dawn_cache.db` whenever `nsmbw_data/Cache/.last_run_unclean` is still present at startup. Only an `atexit` hook cleared it. Closing the window exits through `ExitForAuroraWindowClose` (`runtime/include/aurora_events.h`), which calls `ExitProcess(0)` deliberately (CRT shutdown from a guest fiber faults) and therefore runs no `atexit` handlers. Reproduced: CloseMainWindow → the marker survived → the next launch logged "Reset: previous run did not exit cleanly - wiped 6 pipeline/shader cache file(s)".
- Fix: `ExitForAuroraWindowClose` now drains aurora's pipeline-cache writer (new `aurora_flush_pipeline_cache()`, `aurora-main/lib/gfx/pipeline_cache.cpp`), then calls `g_beforeWindowCloseExit`, which NSMBW sets to the marker-clearing function. Verified: window close → no marker → the relaunch logged "Pipeline prewarm finished: 226 pipelines in 0.0 s (Dawn blob cache: 886/886 hits)" and no wipe.
- Scope: NSMBW-specific (the crash marker is NSMBW's). The class is general: any exit path that skips `atexit` also skips `aurora_shutdown`, so before this fix MKW's window close also dropped pipeline recipes still queued for the cache DB. Still open: a force-kill (every `run_nsmbw.ps1` test run) still wipes the cache; plan item 2 in MASTER_PLAN 2026-10-16.

### Texture source cache grew without bound (memory climbing, GPU texture churn every frame)
- Symptom: memory climbed for as long as the game ran: 700 → 2,240 MB private and 290 → 838 MB GPU in 6 minutes at 1x, no interpolation, identical across two runs. The developer reported an Iris Xe laptop starting at 30 fps and sliding to about 3 fps; Confirmed fixed there by the developer's log the same day: steady 60 fps at 1x, live textures ~400, static source cache ~230 entries for the whole session.
- Root cause: aurora's `s_staticTextureSourceCache` (`aurora-main/lib/gx/gx.cpp`) keys each entry on the source address, shape and `texDataVersion`. The runtime's `GXLoadTexObj` path calls `GXInitTexObjData`, which bumps that version whenever a guest cache flush overlaps the texture's bytes (`needsUpload`, `runtime/src/hle/gx/gx_objects.cpp`). NSMBW does that every frame for some textures. Per frame on the world map: 1024x32 IA4 x36 and 64x1024 IA4 x8 (both HD-pack hits), and 64x4 I8 x20. Each new version missed the cache: decode or pack lookup, a new GPU texture, and a new entry beside the old one. The amortised sweep only drops entries nothing else references, and the pack's LRU always references its textures, so those entries were never dropped. `AURORA_LOG_TEXTURE_STATS=1` showed 819,000 entries and 77,000 live GPU textures after 5 minutes.
- Fix: `s_staticSourceLatestVersion` remembers the latest version per (address, shape). On a miss, `take_previous_static_source_version` removes the older entry, and if the bytes still match its digest it re-keys the same GPU texture with no decode or upload. Verified with the same 6-minute route: memory flat at 560 MB private / 218 MB GPU, 112 entries, 267 live textures. Screenshots of the title backdrop and the World 1 map are fully textured (`build_nsmbw/shots/texfix_level_0.png`, `texfix_map2_0.png`).
- Scope: General. Any title whose texture objects get re-armed for upload while their bytes are unchanged hits this. `s_staticPaletteTextureSourceCache` has the same keying and was not changed; NSMBW never used it in these runs (paletteSrc=0).

### First launch froze mid-game compiling shaders; any crash or force-kill wiped the cache
- Symptom: on a fresh install every pipeline compiled on first use (Iris Xe log: a 3.1 s freeze on the first world-map visit, 17-26 fps for the first 30 s). Separately, any crash or force-kill (every `run_nsmbw.ps1` test run) left the crash marker, so the next launch deleted the whole cache.
- Root cause: NSMBW shipped no seed pipeline cache (`NsmbwProduct.cmake` deliberately skipped MKW's), so aurora had nothing to prewarm on a first run. The crash marker stayed armed for the whole run, although the only failure it guards against (2026-09-19) is a crash during the boot prewarm.
- Fix: `projects/nsmbw/assets/pipeline/initial_pipeline_cache.db` holds 398 recipes merged from every local cache with the new `projects/nsmbw/tools/merge_pipeline_cache.py`. A recipe is GX state, not compiled code, so it is GPU-independent. It is copied next to the exe (POST_BUILD) and into packages. The marker is now also removed once the pipeline queue first drains (product event hook in `nsmbw_product.cpp`). Verified: a run with an empty cache logged "Seeded pipeline cache ... (398 rows merged)" and "Pipeline prewarm finished: 398 pipelines in 2.1 s"; its worst frames in the first 50 s were 32 ms, against 150-590 ms for the unseeded cold run. A force-kill after that left no marker.
- Scope: NSMBW-specific (seed contents, marker). The seed only covers scenes already played on this machine (title, file select, W1 map, W1 levels); re-collect after a `GXPipelineConfigVersion` bump, which invalidates every row.

### Every animated-tile copy allocated a new GPU texture (~363/s in levels)
- Symptom: inside levels aurora created ~725 GPU textures every 2 s, all "Resolved Texture 32x32", even though memory was flat after the 2026-10-16 leak fix. On the world map it was ~0 (`AURORA_LOG_TEXTURE_STATS`, which now lists creations by label).
- Root cause: NSMBW re-renders each animated tile into a 32x32 EFB area every frame and copies it into the tileset atlas, then flushes the atlas range. The runtime correctly treats the flush as "RAM changed" and emits `GXDestroyCopyTex` (`runtime/src/hle/gx/gx_copy.cpp`). But aurora's `evict_copy_texture` also called `prune_copy_texture_pool(dest)`, which emptied the destination's pool of spare copy targets. The next copy then found nothing to reuse and created a texture (temporary debug print: `sameKey=0` on every steady-state creation). Enlarging the pool changed nothing, which ruled out a cap problem.
- Fix: `prune_copy_texture_pool` (`aurora-main/lib/dolphin/gx/GXFrameBuffer.cpp`) keeps a destination's spares on eviction. The pool holds storage, not content, and the next copy overwrites it. Instead it frees spares that have been unused and unreferenced for 600 frames. Verified: creations in levels fell from ~725 to 1-6 per 2 s, memory stayed flat at 592 MB / 218 MB GPU for 150 s, and screenshots of 1-1 (`build_nsmbw/shots/poolfix_level_*.png`) show the ? and brick blocks drawn normally.
- Scope: General (any game whose copy destinations are also cache-flushed).

### Palette texture cache had the same version-in-the-key design as the leaking cache (preventive)
- Symptom: none observed. NSMBW's palette tier held 0-1 entries.
- Root cause: `s_staticPaletteTextureSourceCache` keys on texture and TLUT data versions, like the static source cache that leaked, so re-armed uploads of unchanged palette textures would add entries the same way.
- Fix: the same retire-and-reuse pattern (`s_staticPaletteSourceLatestVersion`, `take_previous_static_palette_source_version` in `aurora-main/lib/gx/gx.cpp`), checking both the texture and TLUT digests. Verified only that the build runs and renders; NSMBW does not exercise it.
- Scope: General; Unconfirmed as a live bug.

## 2026-10-25 — Select World frame rate, GPU timer deadlock

### Select World dropped to ~55 fps at 4x/180 (full-frame resolve snapshots)
- Symptom: opening Select World (-) on the world map at 4x with 180 FPS interpolation dropped the presented rate from 180 to 53-58 on an RTX 4060 (developer's log: the game thread waited ~1,500 ms per 2 s for the render worker). The GPU sat at ~100% while the timed render passes totalled only ~280 ms/s. The laptop's "frame rate halves in Select World" is probably the same cause; not confirmed there.
- Root cause: before an EFB copy that also clears, aurora snapshots the copy source (`calculate_resolve_snapshot_rect`, `aurora-main/lib/gfx/common.cpp`). Upstream kept the snapshot full-target for shader-sampled or format-converted copies, citing MKW's DOF chain. At 4x that meant a 2560x2112 copy for every small (e.g. 128x128) copy: the menu made ~172 per submission, 9,500 copies/s, 51.7 Gtexel/s (~400 GB/s of reads and writes, more than the card's ~272 GB/s), against ~21 Gtexel/s on the plain map. Found with the new copy counters in `AURORA_GPU_TIMING`.
- Fix: sampled and converted copies now snapshot only the source rectangle plus a 2-texel border; the copy shader samples nothing outside that (linear filtering and the copy filter read one neighbour, half-scale averages 2x2). `NSMBW_FULL_RESOLVE_SNAPSHOT=1` restores the old behaviour. Verified: Select World at 180 fps with snapshot traffic at 1.0 Gtexel/s (55 fps with the switch); screenshot A/B of Select World, the W1 map and 1-1 shows no visible difference.
- Scope: General (aurora). Unconfirmed for MKW: the upstream comment says its depth-of-field chain needed full-target snapshots, and that hasn't been tested here.

### The GPU timer deadlocked the game when enabled
- Symptom: with `AURORA_GPU_TIMING=1` the game froze within seconds, intermittently. It showed up as test runs that never reached the menu, with logs ending early.
- Root cause: the timer called Dawn (resource creation, ResolveQuerySet, GetConstMappedRange/Unmap) while holding its own mutex, and Dawn runs the AllowSpontaneous map callback (which takes that mutex) while holding its device lock. Two locks taken in opposite orders: a lock-order inversion.
- Fix: no Dawn call is made while holding the timer mutex. Resources are created once through `std::call_once`, resolves are recorded after the lock is released, and the readback is copied out and unmapped before the lock is taken (`gpu_timing` in `common.cpp`). Verified: runs complete and the scripted Select World press happens.
- Scope: General (diagnostic only; off by default, so players were not affected).

## 2026-10-26 — stability audit: lock-order inversions

### EFB RAM readback and depth peek could deadlock the same way the GPU timer did
- Symptom: none observed. Found by auditing every mutex that a Dawn map callback takes, after the 2026-10-25 GPU-timer deadlock.
- Root cause: both use `AllowSpontaneous` map callbacks that take a module mutex (`complete_async_slot` takes `g_asyncMutex` in `efb_ram_copy.cpp`; `complete_slot` takes `g_mutex` in `depth_peek.cpp`). Dawn may run such a callback while holding its own device lock, and both modules called Dawn while holding their mutex: `seal_async_downloads` created textures and `encode_async_downloads` created buffers and recorded copies; depth peek's `find_available_slot` created and released buffers. That is the same two-locks-in-opposite-order pattern (a lock-order inversion: thread A holds lock 1 and waits for lock 2 while thread B holds lock 2 and waits for lock 1). The EFB readback path runs whenever the game reads back an EFB copy, so players could hit it; whether Dawn actually takes its lock on those calls in this build was not checked.
- Fix: a slot is claimed under the mutex (new states `AsyncState::Encoding` / `SlotState::Preparing`, which the callbacks never touch), its Dawn work is done with the mutex released, and its state is published under the mutex afterwards. Verified: 8 scripted map + Select World runs at 4x/180 with `AURORA_GPU_TIMING=1` completed without a freeze; A/B with verified exe swaps gave 180 fps for both old and new builds. Both builds also showed runs at 130-145 fps, with GPU ms/s doubled for identical work, which is measurement noise (GPU clock state or background load), not this change.
- Scope: General (aurora). Unconfirmed as a real-world hang cause; it is a removed risk, not a reproduced bug.

## 2026-10-26 — re-key hashing, GPU timer resolve alignment

### Texture re-keys hashed the source bytes twice
- Symptom: none visible; found in the performance audit. On the world map and in Select World, ~15,600 texture sources are digested per second.
- Root cause: when NSMBW re-arms a texture upload (new `texDataVersion`, same bytes), `take_previous_static_source_version` hashed the bytes to prove them unchanged, and `make_static_texture_source_entry` then hashed them again to build the new entry's digest. Same in the palette tier. The guest-write generation cannot skip the first hash: the flush that re-armed the upload also bumps the 64 KiB range's generation.
- Fix: the re-key check returns the finished entry (verified digest plus the generation sampled before reading) and the insert stores it (`aurora-main/lib/gx/gx.cpp`). `AURORA_LOG_TEXTURE_STATS` now prints the digested bytes and the re-key bytes. Measured: 445 MB hashed per 2 s, plus 329 MB of re-keys that are no longer hashed twice, so ~42% less hashing (roughly 1% of one core; no fps change expected). Select World screenshot looks correct.
- Scope: General (aurora).

### GPU timer resolved timestamps at unaligned offsets
- Symptom: in one test run (with injected errors, see the progress log) Dawn reported `The destination buffer [Buffer "GPU timing resolve"] offset (752) is not a multiple of 256`; from then on every frame's encoder was invalid and the screen flashed between Select World and a stale title-screen frame.
- Root cause: one timing batch is resolved in several segments per submission (one per command encoder: each presentation slot and the ImGui snapshot). Each segment started where the previous one stopped, but `ResolveQuerySet`'s destination offset must be a multiple of 256 bytes (32 timestamps). Release-mode builds run Dawn with `skip_validation`, which normally hides this; why it was reported in that run was not established.
- Fix: each segment starts on a 32-query boundary, and every pass stores its own query index (`gpu_timing` in `aurora-main/lib/gfx/common.cpp`). Verified: two normal timing runs with no errors and the same per-pass breakdown as before the fix. The condition that made Dawn report the error was not reproduced again, so the fix is checked by construction, not by a before/after of the error.
- Scope: General (diagnostic only; `AURORA_GPU_TIMING` is off for players).

## 2026-10-29 — options menu work

### Music, Sound effects, Voices and Menu sounds sliders did nothing
- Symptom: only Master changed the volume; the other F10 sliders were saved but had no audible effect (developer, 2026-10-28).
- Root cause: the category volumes live in `runtime/src/music_attenuation.cpp`, which reaches the game through Mario Kart Wii's sound-manager address and MKW's 11 sound players. NSMBW doesn't build it, so its setters were no-op stubs in `nsmbw_runtime_shims.cpp`. Master worked because it is applied at the host audio output, not in the game.
- Fix: `projects/nsmbw/native/nsmbw_sound_volumes.cpp` follows NSMBW's own chain: `SndAudioMgr::sInstance` (0x8042A768), then the SoundArchivePlayer at +0x5BC, then 22 players of 0x64 bytes from +0x40. It scales each player's volume (+0x2C) by category: Music players 16-21, Menu players 0/1/11, Effects the rest. The layout is found by search and is only accepted if each player's playable-sound count matches `wii_mj2d_sound.brsar`. Verified: a quiet run logged the layout and the scaled volumes at 0.3 / 0.6 / 0.5, and the developer confirmed the sliders by ear. There is no Voices slider: voices share the effect players.
- Scope: NSMBW-specific (the class is general: a shared-runtime feature bound to MKW addresses).

### A replacement file larger than the disc file kept the disc file's extent
- Symptom: none seen in play. Found while serving the patched pause-menu archive, which is larger than the original.
- Root cause: `BuildAndPublishRuntimeFst` gave every runtime entry that replaces a disc file that file's physical offset. When the replacement is larger, its tail overlaps the next file's extent, and absolute disc reads there would resolve to the wrong file.
- Fix: a replacement larger than the disc file keeps no disc offset and gets a synthetic extent, like a newly created file (`runtime/src/hle/storage/dvd.cpp`). Verified: both patched archives were served and the menus loaded them.
- Scope: General (DVD HLE; it also applies to Riivolution file replacements).

### Menu back / confirm keys differed between our menus and the game's
- Symptom: some prompts showed Backspace for Back and others showed X (developer screenshots, 2026-10-29).
- Root cause: the menu context's default keyboard lists were `enter, z` and `backspace, x`. Prompts show the first key, while the game's own screens draw the Wii button that the gameplay bindings (Z / X) map to.
- Fix: the defaults are now `z, enter` and `x, backspace`, and saved lists still in the old default order are swapped once (`runtime/src/product/nsmbw_controls.cpp`). Built, not yet checked on screen.
- Scope: NSMBW-specific.

## 2026-10-31 — options menu

### Options menu Select / Back ignored the menu bindings
- Symptom: after binding menu confirm and back to other buttons, the options menu's Select and Back were swapped against its own prompts (developer report).
- Root cause: the options menu's key and gamepad handlers had a fixed layout (gamepad south = Select, east = Back; Enter/Z/Space = Select, Esc/Backspace/X = Back), while its prompts are drawn from the menu bindings (`MenuPromptGlyph`), so any rebinding made the two disagree.
- Fix: a control bound to menu confirm selects and one bound to back goes back, using the bindings of the player the pad drives (player 1's for keys). Unbound controls keep the fixed layout, and Esc always goes back (`nsmbw_controls::MenuActionForButton` / `MenuActionForKey`, `runtime/src/product/nsmbw_options_menu.cpp`). Confirmed fixed by the developer.
- Scope: NSMBW-specific.

## 2026-10-31 — combination bindings

### Back + Start opened and closed the options menu at once
- Symptom: pressing - and + together sometimes opened the options menu and closed it again immediately (developer report).
- Root cause: the "open" binding was checked on each button's press event against SDL's live state. When both buttons went down in the same instant, both events arrived in one batch with both buttons already held in the live state, so each event completed the combination: the first opened the menu, the second closed it.
- Fix: `nsmbw_controls::OptionsActionFor` follows which controls are held through the press and release events themselves, and an action counts only on the event that presses the last control of a binding. Controls SDL no longer reports as down are dropped, in case a release was missed. Confirmed by the developer.
- Scope: NSMBW-specific (the class, using live input state to judge which event completed a chord, is general).

## 2026-11-05 — 8-1 smoke invisible

### The killing smoke in 8-1 was never drawn
- Symptom: in 8-1 the smoke that chases the player and kills on contact could not be seen; Mario died standing still with nothing near him.
- Root cause: bug class 2 + 3 together, through stale translated output. The smoke (`EN_CLOUD`, sprite 234, type 5 from settings `0x52`, textures `wny_mist.9/.10/.11` in `env_mist.arc`) is drawn by raw GX in `func_80008C50`. That function ends its setup with `GXSetDither`. `func_80008C50.cpp` was generated on 2026-09-20 and `GXSetDither` was bound natively on 2026-09-23, so the file still held `inline leaf 0x801C90D0`, which re-sends the guest's own stale `cmode0` (BP 0x41). The draw log showed the quads in the right place (x=267, y=-696) with `blend type=0 colorUpdate=0 alphaUpdate=0`. Adding an override only regenerates the shard manifest; the translator's inline block list is applied only when a function is translated.
- Fix: re-translated into a scratch folder and replaced only the 11 functions in the generated shards that still inlined a bound NSMBW function: `GXSetDither` in 0x80007DE0, 0x80008C50, 0x8000A3D0, 0x8000D930, 0x8000E060, 0x802D32D0, and `GXInitTlutObj` (0x801C7660) in 0x801826E0, 0x8023E4D0, 0x80245C80, 0x8029C960, 0x802B4D80. This changes files under the gitignored `build/` only, so there is no source diff and no commit carries it: a machine with older `build/` output needs the same re-translation, and `build_release` needs a rebuild.
- Verified: same draws now log `blend type=1 src=4 dst=5 colorUpdate=1`; screenshots show the crimson smoke following from the left through a played run of 8-1; developer confirmed on screen. Regression run (title, file select, a level, world map, a bonus room) looks normal in stills, no `missing_target`. Not checked: the palette textures the `GXInitTlutObj` callers load, and animated tiles in motion (stills only).
- Scope: General class (any override added after translation stays bypassed at call sites already inlined). The binding and the smoke are NSMBW-specific.

## 2026-11-05 — Texture patches on HD-pack textures

### A texture patch could not be applied to a block-compressed pack texture
- Symptom: a patch had nothing it could write to when the HD pack's copy of the texture was block-compressed. Found with NSMBW's bubble arrow, whose pack copy is format 62 and whose only patch erases it.
- Root cause: `find_patched` used the pack image as its base whenever one existed, but patches are written into RGBA8/BGRA8 pixels and a block-compressed image can't be written to that way.
- Fix: `aurora-main/lib/gfx/texture_replacement.cpp` drops a pack base that isn't RGBA8/BGRA8 and patches the original texture instead. The upscale step and the log line now follow the base actually used (`baseFromPack`), not whether a pack entry exists.
- Verified: compiles and is in the running build. No on-screen check is on record for this entry.
- Scope: General (aurora): any patched texture whose pack copy is block-compressed. The bubble arrow is only where it was found.

## 2026-11-06 — Full re-translation of `build/`

### A full re-translation would have dropped a function the pause menu still calls
- Symptom: none seen; caught before it shipped. A static check of a scratch re-translation found `0x800D0F80` missing. The build would still compile and link, then hit `missing_target` when the game reached one of two calls on the pause-menu confirm path. Which button presses reach them was not worked out.
- Root cause: `nsmbw_pause_options.cpp` overrides `0x800D0DA0` with a structural copy of its translated body, and the copy still calls `InvokeDirectCpu<0x800D0F80u>` (lines 1216, 1315). The translator does not read native C++, so once the guest caller was overridden it saw no caller. `0x800D0F80` had survived only in `build/` output older than the override.
- Fix: seeded `0x800D0F80` in `projects/nsmbw/function_map.txt`, plus `0x801B93A0` and `0x801BA5F0`, which `nsmbw_exi_init.cpp` / `nsmbw_exi_deselect.cpp` call the same way and which were missing even before this (no `missing_target` for them in the logs; why that path does not run is unverified). Then re-translated all five modules in place, regenerated the shard manifest and rebuilt `build_nsmbw`. `build/` is gitignored: another machine needs the same re-translation. The seeded map is the part a commit carries.
- Verified: 41,006 functions registered, the same set as a scratch run. Against the old build, 24 functions are gone and 5 are new (the two EXI seeds and the three functions they call). Compile errors: 0. One portable smoke run (2026-11-07, copied save) booted to the map, entered 1-1, paused (`Pausewindow_c` reached `PauseDisp`), and a confirm on Exit ran the input handler's hit path through the yes/no window back to the map. It logged no `missing_target` and no crash. That run is not clean evidence. Another `NSMBWCompiled` instance (from `build_nsmbw`) was running at the same time, and the Exit cursor moves and the OK press were not sent by the test script. Continue with Enter was never driven, because the first Escape opened the Options overlay instead of pausing. Whether `0x800D0F80` itself ran is not logged. The developer then played the new build (2026-11-07), including pausing and choosing Continue, and found it fine. `build_release` is not rebuilt.
- Scope: General class (a native copy of a guest function hides its callees from the translator). The three addresses are NSMBW-specific.

## 2026-11-06 — Animated tiles after a resolution change

### Coins, item blocks and other animated tiles froze when the resolution changed
- Symptom: after a render-scale change, animated tiles stop on one frame while sprites and 3D actors keep moving. It happens in a level, and also when the scale changes on the world map and that level's atlas is entered again.
- Root cause: `scaled_tile_cache` keeps the tileset atlas as a GPU texture at one scale. After a change, `queue_paste` rejected each new tile (`slot_belongs` compares scales). Only `lookup()` resizes an atlas, but `gx.cpp` tries `lookup_unchanged` first, and that never checked scale. Its hash skips the tile slots, and a scale change does not alter the other atlas bytes, so it kept returning the old texture. Also, at 1.5x and Auto the copy can be a non-whole multiple of the tile, so `note_tile_copy` returned early and the old atlas stayed in use.
- Fix: `note_tile_copy` (`aurora-main/lib/gx/scaled_tile_cache.cpp`) now calls `drop_entries_at_other_scale`, which removes the atlas and its old-scale slots as soon as a copy arrives at another scale. Dropping the slots matters because `lookup()` takes its scale from the first slot in range and slots are never removed otherwise. At a non-whole scale no atlas is rebuilt, so tiles use the RAM write-back, as they do when launching at that scale.
- Verified: new `NSMBW_RES_SCALE_SWITCH` in 1-1, same source with the fix stubbed out vs. on, windowed, interpolation off. Changed pixels inside two `?` blocks across a 5-frame burst: 4x -> 2x 0 vs. 162-204; 2x -> 1.5x 0 vs. 128-213; scale changed on the map, then level re-entered, 0 vs. 89-178; 1.5x -> 4x with the fix on, 130-209. Log with the fix: `drop atlas ... x4: tile copies are now x2`, then `build atlas ... x2 -> 2048x2048, 6 tiles pasted`; without it, no `build atlas` line. Only `?` blocks were measured. Auto, coins by eye and interpolation on were not tested.
- Scope: General (aurora): any title that EFB-copies tiles into a texture it samples, once the render scale changes at runtime.

## 2026-11-07 — Title screen stutter

### The title stuttered as its logo and text appeared (HD pack on)
- Symptom: just after the title's iris wipe opens, as the logo and button prompt appear, frames of 64-86 ms (3-5 retraces) in every run with the HD pack (2 runs: 70 and 72 ms). Without the pack, the same frame was 25 ms and missed no retrace.
- Root cause: two blocks of work on the game thread in the frames where the title's text and logo are first drawn. (1) The 33 HD-pack files the title uses (44 MB, every file uncompressed BGRA) were read and uploaded the first time each texture was drawn: about 40 ms of reads and 20 ms of uploads. (2) The button-icon font (`tex1_256x256_7b53229a3b86fede_5`, pack base 2048x2048) was patched with the keyboard/pad glyphs at first draw: 24-31 ms. The same rebuild ran whenever the icon set changed with the input context (map / course / menu), so entering or leaving a level also cost ~25 ms. A prebuild for it could not have matched: `set_patches` is called once per icon texture and bumped one global generation, so the font's generation had moved on by the time it was drawn.
- Fix (`aurora-main/lib/gfx/texture_replacement.cpp`, `projects/nsmbw/native/nsmbw_create_next_scene_diag.cpp`): (1) new `aurora_texture_preload_scene`. NSMBW names each scene in `createNextScene`, after the previous scene has faded to black (STAGE by game mode + world + level, the world map by world, others by profile). Every pack file a scene loads on demand is appended under that name to `<cache>/texture_preload.txt`, and on the next start of that scene those files are read on 8 threads and uploaded before its first frame, so the black lasts slightly longer instead. A seed list ships next to the exe (`projects/nsmbw/assets/textures/initial_texture_preload.txt`, 85 files / 5 scenes; grow it with `merge_texture_preload.py`). (2) The patched texture is built on a worker thread as soon as its patch list is set (and again once the pack index exists, and on a pack toggle), with a generation per texture; the game thread only uploads it.
- Verified: portable copy, RTX 4060 desktop, `NSMBW_LOG_LONG_FRAMES` (new). Title preload: `preloaded 33 pack files (44.1 MB) ... in 24.8-29.8 ms (read 11-14 ms on 8 threads, upload 13-17 ms)` in the scene-creation frame (47-61 ms, a screenshot burst showed that frame black). After that, no frame >= 30 ms in 7 runs, and in an 18 ms-threshold run one 18.0 ms frame that kept its retrace. Font: `prebuilt - 3.2-4.1 ms on the game thread` at the title and at every map/level switch in a self-test run. A first launch with only the seed (no learned file) preloaded the title. Without the pack the font is still built on first draw (20 ms, no missed retrace) and prebuilt afterwards. Not checked: the laptop (Iris Xe), a cold OS file cache, or levels beyond 1-1.
- Scope: General (aurora) for the patch generation bug and the on-demand pack loads; any title with a large uncompressed pack hits the latter. The scene keys and the seed list are NSMBW-specific.

## 2026-11-07 — F10 menu during replays and cutscenes

### Opening the F10 menu during a hint movie desynced every player's replay
- Symptom: a hint movie replayed correctly for all four players until the F10 options menu was opened and closed; after that every player's input was out of step with the level.
- Root cause: `dSys_c::execute` calls `dScStage_c::play` (0x80102250) every frame, outside `fManager_c::mainLoop`. It steps each player's replay object (0x800DDD40). That step holds the replay only while the game-stop word 0x8042A228 has PAUSE, OTASUKE_PAUSE or WARNING set, or the real HOME Menu is up. F10 set HOME_MENU and stopped mainLoop's process updates, so the actors froze while the recorded input kept advancing one frame per frame.
- Fix (`runtime/src/product/nsmbw_options_menu.cpp`): F10 also sets GAME_STOP_OTASUKE_PAUSE (0x4), the bit the game sets for its own pause during a hint movie, and clears only the bits it added. Besides the replay step, only 0x800D0DA0 and 0x800D1350 test single bits, and both still see HOME_MENU.
- Verified: portable copy, title-screen demo (TITLE_REPLAY, same replay objects), F10 scripted open for 300 frames (`NSMBW_OPTIONS_MENU_TEST`, `NSMBW_LOG_REPLAY`, both new). Old behaviour (`NSMBW_F10_NO_REPLAY_HOLD=1`): the replay's frame index (+0x74) ran 0xDA → 0x224 with the menu open. New: the replay switched to its hold state (+0x18 = 0x80371D30), the index stayed at 0x111 and continued from 0x111 after closing. The developer reported "it works" from their own play, and tested everything in this section on 2026-11-07, real hint movies included.
- Scope: NSMBW-specific (addresses, stop-word bits). The class is general: freezing a game by stopping its object updates misses whatever its system loop runs outside them.

### Sound kept playing under the F10 menu
- Symptom: with F10 open, sound effects kept playing (developer, during the opening cutscene).
- Root cause: the game pauses its sound through 0x8006A830(stopWord) (pause 0x8019C930 / resume 0x8019C9C0 when PAUSE, WARNING or HOME_MENU is set or cleared). Only 0x800B3A30, the per-frame recompute of the stop word, calls it, and that runs inside a process update the menu stops. The HOME_MENU bit F10 set never reached the sound system.
- Fix (`nsmbw_options_menu.cpp`, `projects/nsmbw/native/nsmbw_kpad_overrides.cpp`): on open and close, the KPAD override calls 0x8006A830 on the game thread with the new stop word. It is skipped until the sound manager (0x8042A788) exists. The menu's own sounds play after this call, as system SEs.
- Verified: developer's play ("it works", and "tested everything" on 2026-11-07). I didn't measure audio.
- Scope: NSMBW-specific.

### The hint movie list used the course's (Gameplay) bindings
- Symptom: menu confirm (South) did nothing on the hint movie list; B confirmed and Y went back, though the developer's Menu bindings are A = confirm, B = back.
- Root cause: the list opens when Mario hits the hint block in a small course at the far left of World 1 (scene 5, STAGE), and it doesn't pause the game. So `CurrentContext()` returned Gameplay: B is "bubble" there (Wii A) and Y is "run" (Wii 1). The list confirms with Wii A and goes back with Wii 1; its back check (0x800B53F0) asks mPad's core remote for 1. Wii 2 does nothing there.
- Fix (`runtime/src/product/nsmbw_controls.cpp`): while the list is on screen, the context is Menu, with 2 and A swapped (confirm is sent as A, "A button" as 2; back stays 1). The prompt glyphs use the same swap. "On screen" is the MODEL_PLAY_MANAGER object (profile 729), found in fManager_c's execute list (0x80377D34, read-only), with its state ID (+0x88) not the idle 0x809930B8. The object exists for the whole course, so its existence alone put the course itself in Menu context (Mario couldn't jump; 2026-11-07 run).
- How it was found: `NSMBW_TEST_INPUT` (new, scripted presses as action bits) drove a fresh save to the hint block. `NSMBW_DUMP_HINT_LIST` (new) showed +0x88 going 0x809930B8 → 0x809930F8 → 0x80993138 / 0x80993478 when the block was hit and back to 0x809930B8 after a back press, matching screenshots.
- Verified (portable copy, fresh save): `NSMBW_LOG_CONTROLS` shows `context=gameplay` with jump sent as 0x0100 until the block is hit, then `context=menu hintList=1`, with confirm sent as 0x0800 and back as 0x0200. Back closed the list on screen. Confirm showed no visible effect: the only movie needs 3 star coins and the file had 0. The developer then tested the list ("tested everything", 2026-11-07).
- Scope: NSMBW-specific (profile number, state address).

## 2026-11-07 (v0.2.3 work)

### Resolution menu named scales, not resolutions
- Symptom: players (and the developer, in public replies) did not know what "2x" meant; a reply assumed a 480-row base.
- Root cause: labels were multipliers inherited from WiiCompiled. The game's framebuffer is 640x528 at scale 1 (aurora logs "Using framebuffer size 640x528 scale 1"), so 2x was 1056 rows, not 960.
- Fix (`runtime/src/settings_overlay.cpp`): presets named by internal height: Auto, 528p (native), 720p, 1080p, 1440p, 4K, 5K, 6K, each stored as the scale height/528 (Config.toml still holds the scale). The "no interpolation" limit (`IsHighResolutionScale`) is now "above 4K" instead of exactly 6x/8x, so 5K and 6K are covered. 8K is not offered. README updated.
- Verified: builds. Not yet seen on screen; fractional scales other than 1.5x are untested (the scaled tile cache is keyed on the scale). Whether all 528 rows are visible picture or include borders is not checked. A saved scale that is not a preset (e.g. 2x) shows as "Custom".
- Scope: General (menu); the 528 base is NSMBW-specific.

### Backend ignored `graphics_api`; Proton drew nothing (Reddit report, unverified)
- Symptom: a user on Linux/Proton got a blank screen until they set the renderer to Vulkan in the config.
- Root cause: `InitializeAuroraWindow` hard-coded `BACKEND_AUTO` (Config.toml `graphics_api` was only read on the MKW path in `main.cpp`), and `auto` prefers Direct3D 12, which under Proton goes through vkd3d. The Proton failure itself is the user's report; not reproduced here.
- Fix (`runtime/src/product/nsmbw_product.cpp`): `ChooseGraphicsBackend()` honours `graphics_api`; `auto` means Vulkan when Wine's `wine_get_version` export is present, else aurora's normal order. aurora still falls back if the backend is unavailable.
- Verified: builds only. The backend selection was not exercised (the portable runs stopped at "DVD data unavailable"), and nothing was run on Linux.
- Scope: General. Status: Unconfirmed.

### "Set nand_root" error gave no reason (Reddit report, unverified)
- Symptom: the same Linux user was told to set `nand_root` by hand, as if the default failed.
- Root cause: not found. With `nand_root` unset the runtime uses `<app data>/NAND` (`nand_path.h`); the error comes from either creating that folder or copying the `wii_bootstrap` files, and the message did not say which.
- Fix (`runtime/include/nand_path.h`): the two failure messages now name the reason (the OS error text, or "wii_bootstrap not found next to the exe"). This does not fix the underlying failure.
- Scope: Unconfirmed.

### No backup of the game save
- Symptom: none yet; a crash while the game writes `wiimj2d.sav` would lose the playthrough with no way back.
- Fix (`nsmbw_product.cpp`, `BackUpSaveFile`): once per launch, before anything touches the save, copy it to `<app data>/SaveBackups/wiimj2d_YYYYMMDD_HHMMSS.sav` unless identical to the newest copy; keep 10. Skipped for the self-test and `NSMBW_KEEP_STATE`.
- Verified: portable copy with a fake 200-byte save made one backup, "1 kept". Not tested: the identical-skip, the 10-file rotation, or a real save.
- Scope: General.

### 21:9 stretched the world, then the HUD, then wipes stopped short
- Symptom: with the 16:9 canvas widened to 1092, the world and the HUD were stretched sideways (the developer: "Don't just stretch the game"; castle 32% wider than tall vs 16:9). After the world was fixed, HUD icons were still stretched, and the Bowser-face wipe left 32 px at each side.
- Root cause: the canvas table moves only some layout maths. The level view comes from the base view width 0x8042D058 (408.70) via `mVideo::create` and `dBg_c`; HUD panes are counter-shrunk by a 19/26 constant per layout class; the faders have their own 16:9 constants. All were still at their 16:9 values.
- Fix (`runtime/src/product/nsmbw_product.cpp` ApplyAspectSetting, `aurora-main/lib/gx/command_processor.cpp` + `AuroraSetWideViewportLimit`): widen each constant by the aspect ratio before the game boots, and squeeze the game's over-wide 3D viewport back to 640.
- Verified: captures at 21:9 of the title, map, 1-1 (running), pause menu; ? block square, HUD icons round; 16:9 unchanged. The world map also needed a perspective x-scale (it was still stretched, developer's screenshot). Still open (21:9 stays experimental): tile pop-in at the sides, menu backgrounds narrower than the screen, the end of the wipe, the title's ground edge - docs/futureplans.md 1b. All four are fixed: the first two on 2026-11-14 (entries below), the wipe and the title's ground confirmed fixed by the developer in the 2026-11-22 playtest, with the fixing change not identified.
- Scope: NSMBW-specific (addresses). The class is general: a widescreen hack has to find every place a game hard-codes its screen width, not just the canvas record.

### 21:9 menu backgrounds stopped short of the screen edges
- Symptom: at 21:9 the file select, player count and course intro backgrounds ended at about 80% of the width, with window borders visible (developer's screenshots).
- Root cause: those panes are ~900 layout units wide (past the 832-unit 16:9 screen) and sit under a "location adjust" pane, which the 21:9 fix draws 1:1 in canvas units, so they cover 900 of 1092 units.
- Fix (`runtime/src/product/nsmbw_layout_patch.cpp`, WidenBackgrounds): at wider ratios, serve copies of 9 layouts with those panes widened to the canvas width + 64, centre kept.
- Verified: captures of the file select and player count at 21:9 fill the width; the developer confirmed it on their screen.
- Scope: NSMBW-specific (layout names, the 790-unit threshold).

### 21:9 ground popped in at the right edge while scrolling
- Symptom: at 21:9 the ground at the right edge appeared late as the level scrolled (developer: "the level is loading in ahead of me"); a capture showed the slope stopping in a hard vertical edge ~40 px from the right edge.
- Root cause: the BG tile drawer (0x80082740) draws ceil(28 / zoom + 0.999) + 2 tile columns from the view's left edge; 28.0 (0x8042C1A4) is sized for the 16:9 view. Found by logging every GXLoadTexObj caller (the 1024x1024 tile texture is loaded via 0x8010AAC0, called only from 0x80082740) after RAM scans for a stored 16:9 width found nothing.
- Fix (`runtime/src/product/nsmbw_product.cpp` ApplyAspectSetting): scale that constant with the view width (+1 column).
- Verified: burst captures running right through 1-1 at 21:9; the ground reaches the right edge in every frame.
- Scope: NSMBW-specific (address).

## 2026-11-14 — CPUs without AVX2

### The game could not start on a CPU without AVX2
- Symptom: on any CPU older than Intel Haswell (2013) / AMD Excavator (2015), the exe showed "Unsupported Processor" and exited (README and PLAYING.txt listed AVX2 as a requirement).
- Root cause: a build setting, not a game need. Upstream WiiCompiled compiles everything with `-march=x86-64-v3`, NSMBW's targets copied it, and `host_cpu_baseline.cpp` enforced it. The flag lets the compiler use AVX2/FMA/BMI anywhere, and 7 FMA intrinsics in `ppc_isa_float.h` (the paired-single madd family) needed it to compile.
- Fix: `-DMKW_HOST_ISA=v2` (`runtime/CMakeLists.txt`, used by `PublicProducts.cmake` and `NsmbwProduct.cmake`) builds an `x86-64-v2` compat exe. `runtime/include/isa/ppc_isa_fma_compat.h` (new) emulates float fused multiply-add exactly with SSE2: the float product is exact in double, TwoSum recovers the add's rounding error, round-to-odd, then one rounding to float. `ppc_isa_float.h` picks it when `__FMA__` is not defined. The CPU check takes its feature list from the same level. On a failed check the v3 exe runs `<name>-compat.exe` from its folder with the same arguments, waits, and passes back the exit code. `package_nsmbw.ps1` ships the compat exe when one is built.
- Verified:
  - `projects/nsmbw/tools/test_fma_compat.cpp` (new): 320M lane results bit-identical to vfmaddps/vfmsubps, under FTZ/DAZ off/on, on random bit patterns and on generated near-tie cases. The only allowed difference is which NaN comes out when a and c are both NaN, which also varies per call site in the v3 build. The test does see errors: multiply-then-add was wrong on 75% of near-tie cases, and double without round-to-odd on about 47k of 20M.
  - Hand-off tested with two probe exes (`MKW_FORCE_UNSUPPORTED_CPU=1`). The error message box itself was not triggered.
  - `llvm-objdump` scan of the compat exe: no AVX/FMA/BMI/MOVBE/LZCNT in translated or runtime code (the v3 exe has 2.1M). What remains is zstd's runtime-dispatched `_bmi2` paths (source checked) and SDL's `...AVX2` blitters. About 700 instructions sit in stripped code in `webgpu_dawn.dll` / `dxcompiler.dll` / `dxil.dll`, not attributed.
  - Speed: portable copy, 7 alternating 80 s self-test runs. Game-thread spare time on the map was v3 72.9% vs v2 73.3%, in the level 77.6% vs 78.7%. No measurable difference, but that only rules out a large slowdown on this CPU.
- Not verified: no run on a real pre-AVX2 CPU or under Intel SDE.
- Scope: General.

### `msub` compat helper flipped the sign of a NaN addend (found in testing, before any use)
- Symptom: `test_fma_compat` reported 2.7M NaN payload differences for msub, against 0.5M for madd.
- Root cause: the first version negated b with a sign-bit XOR. vfmsubps returns a NaN b unchanged (measured with a probe).
- Fix (`ppc_isa_fma_compat.h`): negate only the non-NaN lanes, the same rule as `PpcNegateNonNanLanesInline`.
- Scope: General.

## 2026-11-14 — Game split into a DLL behind a launcher

### `resolve_profile.py` could not name frames in the game DLL
- Symptom: after the game became `NSMBWCompiled-P1.dll`, 58% of the busiest thread's samples resolved to `?`.
- Root cause: the script turned `llvm-nm` addresses into offsets by subtracting a fixed 0x140000000, the default base of an exe. A DLL's default base is 0x180000000, so every lookup missed.
- Fix (`projects/nsmbw/tools/resolve_profile.py`): read `ImageBase` with `llvm-readobj --file-headers`; default `--exe` is now the game DLL. Same run then resolved to `func_801A39C0`, `Audio_HLE_Poll`, etc.
- Scope: General (any tool that assumes the exe's base).

### Exe-only assumptions handled before they could fail (DLL split)
- Symptom: none observed; each would have broken once the game code moved into a DLL.
- Root cause and fix:
  - The 16 MB stack reservation is read from the exe header only; moved to the launcher target (`NsmbwProduct.cmake`).
  - `GetModuleHandleW(nullptr)` is the launcher, so crash/stall offsets would point at the wrong file; now `__ImageBase` (`memory.cpp`, `nsmbw_product.cpp`).
  - `ExitProcess` on window close would run the DLL's destructors through `DLL_PROCESS_DETACH`; now flush + `TerminateProcess` (`aurora_events.h`). Checked: window close logs `[runtime] window closed - exiting`, exit code 0, no crash event.
  - A v3 DLL runs AVX2 code while loading, so the CPU check moved into the launcher (`nsmbw_launcher.cpp`, `MkwHostCpuMeetsLevel`).
- Scope: General.

## 2026-11-14 — Setup screen moved into the launcher

### Launcher source compiled into the game DLL as well
- Symptom: none at run time; found while adding the setup screen. The DLL contained the launcher's `main()`.
- Root cause: `NsmbwProduct.cmake` builds the runtime from a glob of `runtime/src/**/*.cpp` and removes the product files by name; `nsmbw_launcher.cpp` (new that day, in `src/product/`) was not on that list.
- Fix: `nsmbw_launcher.cpp` and `nsmbw_launcher_setup.cpp` added to the `REMOVE_ITEM` list.
- Scope: General (any new file under `runtime/src/` lands in the runtime unless excluded).

## 2026-11-14 — USA build bring-up

### Copied overrides read small globals 0x20 bytes off on USA (`r13 + -N`)
- Symptom: the first USA boot read a pointer whose value was the text "Expi" (0x45787069) inside the EXIInit override.
- Root cause: copied translated code reaches small globals as `r13 + -N`. The USA `r13` is 0x300 lower than PAL's, but those globals moved by other amounts (0x2E0, 0x2F8, ...), so each PAL offset misses its object.
- Fix: `va_codemod.py` rewrites them to `r13 + -NSMBW_SDA13(N)` (22 sites in `nsmbw_exi_init.cpp`, `nsmbw_pause_options.cpp`, `nsmbw_dylink_heap_reserve.cpp`); the four `ctx->gpr[13] - 0x...` sites by hand.
- Scope: General (any copy of translated code, any second game version).

### Shared runtime called NSMBW functions by their PAL address outside the version layer
- Symptom: USA boot stopped at `missing_target 0x801AD0F0` (OSInitContext) from `main`.
- Root cause: `os_thread.cpp`, `gx_fifo.cpp` and `vi.cpp` hold NSMBW addresses outside any NSMBW `#if`, so the codemod (which covers projects/nsmbw/native and the product files) did not see them.
- Fix: wrapped in `NSMBW_VA`. Found by listing shared-runtime literals that are PAL NSMBW function addresses or sit next to an NSMBW comment.
- Scope: General.

## 2026-11-15 — USA build reaches the game

### USA exited at boot: our __OSInitSTM wrote PAL r13 offsets
- Symptom: USA ran the game's global destructors right after creating the main thread; `NSMBW_LOG_SCHED_DISABLE` showed SelectThread returning early with a "scheduler disable count" of 0x00535401.
- Root cause: `nsmbw_os_init_stm.cpp` writes the STM markers ("ST" 01 / 02) and an initialized flag at `r13 - 20352/20348/20356`, PAL offsets the codemod did not recognise in that spelling. On USA `r13 - 20352` is the scheduler-disable count (0x8042A700).
- Fix: `NSMBW_SDA13(...)` on those offsets; `va_codemod.py` now rewrites `r13 - N` too (found 5 more: `nsmbw_exi_probe.cpp`, `os_init.cpp`, `os_interrupt.cpp`).
- Scope: General (any second game version; any hand-written r13-relative access).

### Runtime scheduler read PAL's run-queue globals on USA
- Symptom: USA's main thread slept in EGG::AsyncDisplay forever although its waker ran every frame.
- Root cause: `os_internal.h` holds the scheduler globals NSMBW's SelectThread uses (run queues, pending mask, reschedule counter, disable count, switch callback) as PAL addresses, outside the version layer. The game woke the thread onto USA's run queue; the runtime looked at PAL's.
- Fix: the shared runtime's literals are mapped (`va_codemod.py --shared`).
- Scope: General.

### World-map cursor stayed behind the options menu
- Symptom: choosing Options in the world-map menu opened the options menu with the map menu's yellow selection brackets still drawn behind it (reported by the developer, both versions). F10 and the pause menu's Options were fine.
- Root cause: `nsmbw_map_options.cpp` hid the cursor with `dSelectCursor_c::Cancel(0)`, copied from the pause window, whose cursor is slot 0. The map menu's cursor is slot 4 (its `SelectCursorSetup(..., 4, false)`; the game's own close, `func_8077B190`, calls `Cancel(4)`).
- Fix: `Cancel(4)` in `nsmbw_map_options.cpp`. Built for PAL; not yet checked on screen.
- Scope: NSMBW-specific.

### Compat DLL refused to load when forced with the test switch
- Symptom: with `MKW_FORCE_UNSUPPORTED_CPU=1` the launcher loaded `NSMBWCompiled-*-compat.dll`, which then stopped at an "unsupported processor" box while loading; no log was written.
- Root cause: the switch was inherited by the DLL, whose load-time CPU check honours it too. Test-only: a real older CPU passes the DLL's own (level 2) check.
- Fix: `nsmbw_launcher.cpp` clears the variable after reading it. Verified: both compat DLLs from the zip reach the opening movie with the switch set.
- Scope: General.

### 180 FPS interpolation locked at 40 fps after a while
- Symptom: 180 FPS interpolation (528p, any window size) dropped to exactly 40 fps and stayed there; the log repeated `Presenter fell behind; dropped 140/147 stale presentation jobs` every second (developer report; reproduced ~140 s into a 200 s run on the world map). In that state the presenter waited 24.6 ms on average for each slot's deadline while acquire and Present took under 0.3 ms.
- Root cause: `encode_sealed_frame` (`aurora-main/lib/aurora.cpp`) slides a group that finished encoding after its anchor forward by whole periods, and the cursor `s_lastGroupAnchor` forced every later group to `last + interval`, so the schedule could only get further ahead, never catch up. With 2 periods of lead, 8 jobs were waiting when each group of 3 arrived, over the presenter queue's 9, so every arrival cleared the queue. The late groups come from the presenter saturating on a 179.953 Hz display at 180.0 presents/s (see Open items).
- Fix: a group whose own anchor is earlier may start up to 1/24 period before `last + interval`, so a lead of one period decays in ~24 groups (0.4 s). `AURORA_LOG_PRESENT_ANCHOR=1` logs the lead. Verified: 240 s run, 11 slides, each back to 0 within ~0.4 s, lead never above 1.0 period, every 2 s window 179.9-180 fps, one drop of 7 jobs (before: one slide stuck at 1.0 period for the rest of the run, and the long run locked at 40).
- Scope: General (aurora presenter; any title using frame interpolation).

### Fixed 180 FPS presented faster than the display
- Symptom: at 180 FPS on a 179.953 Hz display, frame groups slid one period ~11 times per 240 s on the world map (held frames), and those slides fed the 40 fps lock above.
- Root cause: the VI clock is 16666 us (60.002 Hz), so 180 FPS presents 180.007/s, faster than the display; together with the presenter creep (Open items) the presenter runs out of time and groups finish late.
- Fix: new interpolation option "Match display" (`frame_interpolation_fps = 1`): slots from the display refresh (`aurora_get_display_refresh_hz`, DWM's exact rate on Windows), and the 60 Hz game frame stretched to slots / refresh (`vi.cpp` `MatchDisplayRateTick`). Verified: 240 s, 0 slides, 178.9-180 fps. The fixed 120/180/240 options are unchanged.
- Scope: General.

### World-map player always drawn as Mario
- Symptom: with player 1 set to another character (`NSMBW_DEBUG_P1_CHARACTER=1`), the map HUD and the level showed Luigi, but the map walked Mario, even in a map scene built afterwards (`build_nsmbw/shots/p1luigi_level_0.png`).
- Root cause: the world-map player's constructor (d_basesNP 0x809027C0) builds its model manager (`dPyMdlMng_c`, 0x800D6DB0) with model type 0, i.e. Mario, whoever player 1 is; the original never lets player 1 be anyone else.
- Fix: structural-copy override in `projects/nsmbw/native/nsmbw_p1_character.cpp` passing player 1's character number as the model type. A first version took it from the REL table 0x8093CDF0 and drew Yellow Toad for Blue Toad: that table is slot -> default character. Verified on PAL for Luigi, Blue and Yellow (`p1luigi3_map2_0.png`, `p1c2_map2_0.png`, `p1c3_map2_0.png`).
- Follow-up (developer report): changing the character in F10 still left the running map's player as it was, because the model is only built when a map scene is created. The map now reloads itself after a change (`nsmbw_p1_character.cpp`, `ReloadMapIfModelIsStale`); verified with `p1reload_after_0.png`.
- Scope: NSMBW-specific (game behaviour exposed by the new option).

### Toad numbers taken from NSMBW-Decomp's enum were swapped
- Symptom: choosing "Yellow Toad" (2) gave Blue Toad in the level and on the HUD (`p1kinoy_level_0.png`).
- Root cause: NSMBW-Decomp's `PLAYER_TYPE_e` names 2 Yellow Toad and 3 Blue Toad; the game has 2 = Blue, 3 = Yellow. The decomp's own code agrees with the game (its map HUD table maps 2 to `P_BkinoFace`; the selector card showing lives of 2 makes `P_kinoB` visible).
- Fix: option labels (`nsmbw_options_menu.cpp`) and the character -> portrait mapping (`nsmbw_mario_portrait.cpp`, since retired: Mario has his own card) use 2 = Blue, 3 = Yellow; the MASTER_PLAN entries using the old names are corrected.
- Scope: NSMBW-specific (reference-material error; the class - trusting a decomp's names over its code - is general).

### Both selector arrows showed on Mario's card
- Symptom: in the four-character Add/Drop selector, Mario's card (position 0, the end of the carousel) showed both arrows, at first and after scrolling back to him (`build_nsmbw/shots/sel10_11.png`, `sel12_11.png`).
- Root cause: the arrow code hard-codes position 1 as the first end: 0x8076E600 (initial arrows) and 0x8076EA00 (on arriving at a position) hide that arrow only for position 1.
- Fix: structural copies of both in `projects/nsmbw/native/nsmbw_p1_character.cpp` use position 0 when Mario is offered. Verified: Mario's card shows only the left arrow at first and after returning from Blue Toad (`sel13_*.png`).
- Scope: NSMBW-specific (follows from adding a fourth carousel position).

### Choosing "1 player" played Mario's "here we go"
- Symptom: with the character select, choosing "1" on Number of Players played Mario's voice before anyone had picked a character (developer report).
- Root cause: dSelectPlayer_c's decision (d_basesNP 0x807AC7A0) plays SE_VOC_MA_PLAYER_DECIDE (803) when "1" (+620 == 0) is chosen, because player 1 was always Mario.
- Fix: `nsmbw_p1_character.cpp` structural copy of 0x807AC7A0 skips it while the selector offers Mario. Verified: log `"1" chosen: Mario's decide voice skipped`, and game setup's VoiceEndWait moves on.
- Scope: NSMBW-specific.

### Mario's card confirmed with Yellow Toad's voice
- Symptom: confirming Mario in the Add/Drop selector played a Toad voice (developer report).
- Root cause: the selector's confirm voice (0x80771090) plays Luigi's (869) for character 1, Blue Toad's (940) for 2 and Yellow Toad's (1010) for anything else; Mario (0) was never offered.
- Fix: structural copy plays SE_VOC_MA_PLAYER_JOIN 797 (798 small) for Mario. IDs from the disc's `wii_mj2d_sound.brsar`. Verified by log (`join voice for character 0 (Mario's)`); not listened to.
- Scope: NSMBW-specific.

### Start Game played Mario's voice for any player 1
- Symptom: found while tracing the above: Start Game on the Add/Drop screen plays SE_VOC_MA_PLAYER_DECIDE (803/804) whoever player 1 is, and game setup's VoiceEndWait (0x80919130) waits on 803 only.
- Root cause: 0x807A1B60 (ButtonSelect) hard-codes Mario's voice.
- Fix: structural copies of 0x807A1B60 (player 1's character's decide voice: Luigi 875, Blue Toad 946, Yellow Toad 1016) and 0x80919130 (waits on the voice played). Verified by log with Luigi (`decide voice 875`, then VoiceEndWait -> NextSceneWait -> map).
- Scope: NSMBW-specific.

### Back after choosing a character went to Number of Players
- Symptom: Back on the Start Game / Back buttons after picking a character returned to Number of Players (developer report).
- Root cause: original flow: ButtonSelect (0x807A1B60) ends the screen with +1736 = 1 and game setup's ConnectionCheck (0x80918D10) goes to StartMember.
- Fix: in game setup with the character select, ButtonSelect's Back sets a flag and the ConnectionCheck copy re-opens the screen with the same count (join states cleared, +1662 = 1, as StartMember opens it). Back on the selectors themselves still leaves to Number of Players. Verified: Back, then Luigi, then Start Game reaches the map as Luigi (`build_nsmbw/shots/back4_1.png`).
- Scope: NSMBW-specific.

### Map reloaded under the open Add/Drop screen
- Symptom: first version of the world-map character pick: confirming player 1's card reloaded the map at once, under the still-open Add/Drop screen (2026-11-15 test, log `map player was built as 0, player 1 is 2` while the selector was still in PlayerOnStageWait).
- Root cause: the selector writes `mPlayerType[0]` on confirm, and the reload waited only for the game-stop word (0x8042A228), which the map's Add/Drop screen does not set.
- Fix: the reload (and the pick fallback) also waits until 0x807A0170, which places the screen's cards every frame while it is open, has not run for 2 frames (30 at first; lowered 2026-11-16 because the developer found the wait too long) (`g_addDropSeenTick`, `nsmbw_p1_character.cpp`). Verified: confirm, OK, screen exit, then the reload; the map shows Blue Toad's model and HUD (`build_nsmbw/shots/mapadd4_4.png`; with player 2 as Luigi, `map2p3_*.png`).
- Scope: NSMBW-specific.

### Old map showed for ~0.6 s after picking a character on the map
- Symptom: after OK in the map's Add/Drop Players, the screen closed, the map with the old model and the HUD sliding in stayed up for ~0.6 s, then the wipe (developer report, 2026-11-16; shots `reloadt3_*`, 0.2 s apart).
- Root cause: two parts. Our reload waited for the screen to close (+2 frames), and the world map holds a requested scene change until its own menu is back. A fade-out started on OK did not advance either: the game does not run the fader's calc while the map's menu is up (fader status stayed FADE_OUT for 63 frames).
- Fix: on OK, request the reload and `dFader_c::startFadeOut` (0x800B0A90) that frame (1 frame, a cut to black, by the developer's choice; `NSMBW_P1_OK_FADE_FRAMES` for A/B); our tick runs `dFader_c::calc` (0x800B0B00) on frames the game skipped until the fader is opaque (`nsmbw_p1_character.cpp`, `KeepOkFadeRunning`). Verified: at most one 0.2 s screenshot of the map after the screen closes, then black (`reloadt9_19..22`); developer confirmed.
- Scope: NSMBW-specific.

### With 2-4 players, player 1 had no selector and its card overlapped player 2's
- Symptom: choosing 2 players let only player 2 choose, with player 1's figure standing beside player 2's card; with 3 or 4, player 1 was hidden behind player 2's card (developer report and screenshots).
- Root cause: in game setup player 1 was pre-joined and drawn as a figure; once it was given a selector (all counts), its card stayed at the layout's default place because the per-frame card placement (0x807A0170) only moves selectors 1-3 to their spots (+1716, table 0x80935330).
- Fix: player 1 starts not joined for every count, the screen runs `count` selectors from selector 0 (selector 1 for one player), and a structural copy of 0x807A0170 also places selector 0. Verified: 2, 3 and 4 players show two, three and four cards side by side (`two7_1.png`, `three1_1.png`, `four1_1.png`), and a 2-player game reaches 1-1 as Mario and Luigi (`two10_1.png`).
- Scope: NSMBW-specific.

### Render-scale setting not kept between launches
- Symptom: any F10 render scale except Auto and 528p came back as 528p on the next launch (developer report).
- Root cause: `runtime_config.h` `IsSupportedResolutionMultiplier` accepted only 0, 1, 1.5, 2, 3, 4, 6, 8 (unchanged since the first commit); the presets became heights on 2026-11-07 (`31d39f4`: 1080p = 2.0455, 4K = 4.0909, ...), so they were saved and then rejected on load. Behind it, `nsmbw_product.cpp` capped a saved scale above 4.0 to 4.0 at startup, which would have turned 4K into 4.0.
- Fix: accept 0 or any finite 1-8; the startup cap is now the 4K value (2160 / 528). Verified: saved 4K rendered 2618x2160 and 1440p 1745x1440, values kept in Config.toml.
- Also explains the second report, "HD pack not applied to ? blocks, bricks and coins in levels": those are animated tiles, copied into the tileset atlas at the render scale, so at 528p the HD art is squeezed to 32x32. Slot dumps: ? block 32x32 with square rivets at 1x, 128x128 with the pack's round rivets at 4x. Animated bricks have no pack entry for their format (pack limitation, not ours).
- Scope: General (config reader; the cap is NSMBW product code).

## 2026-11-18 — Options menu audit

### "Bloom" option did nothing, and was not shown
- Symptom: F10 Graphics had a Bloom toggle (and the Shift+F10 bar a "Disable bloom" box); the developer saw no difference. Since 2026-11-07 the row was not even drawn: adding "Aspect ratio" made the Graphics tab 6 rows and the menu draws 5 (`kRowY`), so Bloom, the last, was cut (screenshot of the tab, 2026-11-18).
- Root cause: inherited from Mario Kart Wii. The switch rewrote the post-processing path mask in r4 when the game called MKW's `ScnRenderer::createPath` at 0x8023BD38 (`ApplyRuntimeCallOptions`, `abi_bridge.h`). No NSMBW function starts at that address (it falls between nw4r `ResMdl` functions; no `func_8023BD38` in the translation), so the check never matched. NSMBW also has no bloom at all: its DOL and disc have only depth-of-field / heat-shimmer resources (`dof/*.bdof`, `dof/shimmer.bti`).
- Fix: removed the row, `settings::Bloom` / `SetBloom`, the Shift+F10 checkbox, `[video] disabled_post_processing_paths`, `game_graphics_options.h`, and `ApplyRuntimeCallOptions` with its call in `InvokeDirectCpu`, `InvokeIndirectCpu` and the shard emitter's `MKW_STATIC_TRANSLATED_CALL` (which ran the address compare on every static call). Shards re-emitted for PAL and USA; the emitter test updated.
- Scope: General class (an option bound at Mario Kart's address, silently dead for NSMBW: the recurring bug class in CLAUDE.md), NSMBW-specific in that NSMBW has nothing to bind it to.

## 2026-11-18 - Power-up freeze option did not cover deaths

- **Symptom:** with F10 > Advanced > "Power-up freeze" off, the level still froze for the death jingle when a player died (developer report).
- **Root cause:** a non-last player's death runs `dAcPy_c::stopOtherDownDemo` (0x8013DA30), which calls `daPlBase_c::stopOther` (0x8004E050), the same freeze request as the power change, but the option only overrode the power-change functions. The last player's death (`m_7c`) sets `mExecStopReq` itself and ends the level; left alone.
- **Fix:** `projects/nsmbw/native/nsmbw_death_freeze.cpp`, a structural copy of 0x8013DA30 that skips the `stopOther` call when the option is off. Compiles; **not yet run** (the game was running, so the DLL could not be relinked).
- **Scope:** NSMBW-specific.
- **Menu showing "On" after reopening:** reported, then the developer said it was fixed (2026-11-18) without a cause found; nothing changed in code for it.

## 2026-11-19 - Map Add/Drop pick sent the player back to World 1

- **Symptom:** after changing player 1's character in the world map's Add/Drop Players on World 3, the map reloaded in World 1 (developer report).
- **Root cause:** the reload (`nsmbw_p1_character.cpp`, through the game-over "back to map" state 0x809218B0) builds its scene parameter in 0x80102B50 from `dInfo_c`+0x3C (world) and +0x40 (sub-map). Those hold the world the file was loaded in or a course was entered from, not the map's current world: after Select World to World 5 they were 0/0 while `dScWMap_c::m_WorldNo` (0x8042A52D) was 4 (log, 2026-11-19).
- **Fix:** before the reload, copy `dScWMap_c::m_WorldNo` / `m_SceneNo` (0x8042A52D / 0x8042A52E) into `dInfo_c`+0x3C / +0x40. Verified (scripted: Select World to World 5, then a Luigi pick 40 s in; `NSMBW_DEBUG_P1_CHARACTER` now takes `@<map frames>`): the map reloads in World 5 with Luigi on the node Mario stood on; before the fix the same script landed in World 1.
- **Scope:** NSMBW-specific (our own reload).
- **Not checked:** a node other than the world's start node (the test file has World 5 locked, so the player could not walk); sub-maps (World 4/7 style `m_SceneNo` != 0).

## 2026-11-19 - Coins and ? blocks low-res at the 4K (2160p) render scale

- **Symptom:** spinning coins in levels looked soft and stair-stepped at 4K, worse than before (developer report; a 1440p crop showed ~2 px steps on the coin edges).
- **Root cause:** the 2160p preset is a non-whole scale (2160/528 = 4.09x), so each 32x32 animated-tile copy is 131x131. `note_tile_copy` (`aurora-main/lib/gx/scaled_tile_cache.cpp`) only accepts copies that are a whole multiple of the tile; since e9039fb (2026-11-06) a non-whole copy drops the atlas and the tiles are drawn from the game's 32x32 RAM write-back. The developer only reached this scale after 56f51e4 (2026-11-16) made the saved render scale stick, which is why it showed up now. Log: 0 `build atlas` lines at 4.09x before the fix.
- **Fix:** a non-whole copy is resampled on the GPU (the same linear blit the atlas build uses) into a texture at the nearest whole scale (131 -> 128), kept per tile, and the atlas takes that. Verified at 4.09x in 1-1: `build atlas ... x4 -> 4096x4096, 6 tiles pasted`; `AURORA_DUMP_TILE_ATLAS` slot dumps show 128x128 coins rendered at the render scale, and the HD-pack ? block and brick. On-screen comparison at full window size not done (the test window was 656x519).
- **Scope:** General (aurora: any title whose tile copies land in this cache at a non-whole scale).

## 2026-11-19 - 21:9: menu 3D models stretched; camera jumping in narrow zones

- **Symptom (models):** at 21:9 the Select World islands and the 3D characters on the player-count and items screens were stretched wide (developer's screenshots).
- **Root cause:** those models are drawn with an orthographic camera 853.3 x 456 units (16:9), not a perspective one, so the world-map perspective fix did not reach them (`NSMBW_LOG_PERSP=1`, new: the only perspective camera in scenes 3/10 is the map's; the 853x456 orthographic one appears in both).
- **Fix:** `AuroraSetModelOrthoXScale` (aurora `command_processor.cpp`): while that 16:9 orthographic camera is current, each position matrix loaded has its x row's rotation/scale part scaled by (16:9)/(21:9), so a model narrows around its own origin and keeps its place. Set from `nsmbw_product.cpp` with the perspective scale. Verified: Select World at 21:9, same frame before/after, islands narrower and in place. Not checked: the items screen and the 2-player character select (could not open them by script), normals (lighting uses the unscaled normal matrix).
- **Symptom (camera):** in World 4's Big Bertha arena at 21:9 the camera jumped between far left and far right with the player's position.
- **Root cause (from the translated code, not reproduced):** 0x8007A6C0 clamps the camera x to [left limit, right limit - view width]; when the zone is narrower than the 21:9 view that range is empty and the result flips between its ends.
- **Fix:** `projects/nsmbw/native/nsmbw_wide_camera.cpp`, a structural copy that centres the camera between the two limits when they cross. `NSMBW_LOG_WIDE_CAMERA=1` logs when it does. Checked: title and 1-1 at 21:9 unchanged (centring never triggered). The arena itself is untested.
- **Scope:** models: General class (aurora), the 853x456 match is NSMBW's camera. Camera: NSMBW-specific. **Unconfirmed** until the arena is played.

## 2026-11-19 - 21:9: the level ends inside the view in narrow zones

- **Symptom:** in World 3-3's pipe room (area 3, zone 2: 576 units wide, narrower than the 21:9 view) the camera sat at the room's right limit; the room's wall continued to the right edge (the tile drawer wraps past the zone's end) but stopped on the left with bare background beyond (developer report, first named as 3-2; reproduced 2026-11-19 with 2 players, `NSMBW_DEBUG_WARP=3-3:1:0` + `NSMBW_DEBUG_GOTO=3:4@240`).
- **Root cause:** the level has no art past a zone's edges. The tile drawer (0x80082740 -> 0x80082BE0) starts at the zone's first column and wraps columns past its last; the camera's clamp range [left, right - view width] is empty in such a zone and each camera mode resolves it its own way (this room's camera does not go through 0x8007A6C0).
- **Tried and dropped (developer's call):** repeating the edge column (stripes), mirroring it (copied the room's pipe), filling with the wall's own tiles at random (seams), black bars (wanted the background).
- **Fix:** (1) `nsmbw_wide_camera_limits.cpp` wraps `dBg_c::getLeftLimit` / `getRightLimit` (0x80078A70 / 0x80078C10): when the zone is narrower than the view, the limits become one view width centred on the zone, so every camera mode centres. (2) `nsmbw_zone_pillarbox.cpp` gives aurora the zone's x range each tick (`AuroraSetLevelClipX`); aurora classifies each draw before its pipeline lookup (`update_level_draw_class`, gx.cpp: a 1024x1024 tileset under the full-width level camera - the pipeline config is cached across draws, so a check inside `populate_pipeline_config` or `handle_draw` missed most tile draws) and scissors those to the zone, so the room's tiles stop at its edges and the background layers, drawn wider, fill the sides; the HUD is not clipped. Verified in 3-3's pipe room at 21:9, 2 players: room centred, background on both sides, clean wall edge; 1-1 at 21:9 unchanged. Not checked: the Bertha arena, levels whose background is also tile-drawn. `NSMBW_ZONE_PILLARBOX=0` / `NSMBW_WIDE_CAMERA_CENTRE=0` turn them off; `NSMBW_LOG_ZONE_PILLARBOX=1` logs the range.
- **Also built, kept off:** a fade of tile draws past the zone edges (`ShaderConfig::edgeFade` / `edgeFadeOpaque` in former padding bits, uniform `edge_fade`, blending forced on; `AuroraSetLevelFadeWidth`, `NSMBW_ZONE_FADE=<units>`). It worked with a drawer that extended the wall past the edge, but the developer preferred the clean edge, so the drawer copies were removed and the width defaults to 0 (no draw takes the fade path).
- **Scope:** NSMBW-specific (the clip mechanism is general aurora).

## 2026-11-20 - 21:9 menu models still stretched (the 2026-11-19 fix never applied)

- **Symptom:** at 21:9 Mario on "1 Players" and the Select World islands were still stretched after e766732 (developer's screenshot).
- **Root cause:** the check for the menus' 16:9 orthographic camera compared its width with 456 x 16/9 = 810.7, but the camera is 853.3 x 456 (logged with `NSMBW_LOG_MODEL_CAM=1`, new). It never matched, so nothing was narrowed; the 2026-11-19 Select World "verification" was not a real difference.
- **Fix:** match 853.3 x 456, and narrow at draw time when the matrices are staged (`aurora-main/lib/gx/shader_info.cpp`; `model_ortho_x_scale_now` in `command_processor.cpp`). Player-select models narrow around their own origin (stay on their cards); on the world map (Select World, one 3D scene) positions narrow around the screen centre too. Verified with PrintWindow captures at 21:9: "1 Players" Mario round-headed next to the developer's stretched shot; Select World islands round and centred; 1-1 unchanged. Not checked: items screen, 2-player selectors. `NSMBW_DEBUG_MODEL_X=<scale>` overrides the factor for tests.
- **Scope:** General class (aurora); the 853x456 camera is NSMBW's.

## 2026-11-20 - 21:9: map Add/Drop figures off their cards; dropped player 1 waits at the left

- **Symptom:** on the world map's Add/Drop Players at 21:9, a player's figure stopped short of its card, and a dropped player 1 walked to the left edge and stood there (developer's screenshot: the old Mario figure at the far left).
- **Root cause:** my 6235bb8 Select World fix narrowed 3D model *positions* toward the screen centre for every model drawn under the 853x456 menu camera on the world map, not only Select World's. That pulled the Add/Drop figures toward the centre (off their cards) and pulled their walk-off spot, just past the 16:9 edge and off-screen, back onto the screen.
- **Fix:** positions narrow only while Select World is open: `g_nsmbwWorldSelectOpen` is set from `dWorldSelect_c`'s state changes (any state but `StateID_OnStageWait`) in `nsmbw_state_change_diag.cpp`, and read in `aurora-main/lib/gx/shader_info.cpp`. Verified by script (2 players, player 1 set to Blue Toad, Add/Drop, drop and re-pick): figures centred over their cards, the dropped figure leaves the screen, Select World still centred. `NSMBW_LOG_P1_CHARACTER=1` now also logs the join states and the screen's slot/spot words.
- **Scope:** NSMBW-specific (a regression of my own fix).

## 2026-11-21 - 21:9: world map shows past its edges (Worlds 1 and 3)

- **Symptom:** at 21:9 the world maps of World 1 and World 3 showed where the map's art ends at the sides, walking and in free-look (developer's screenshots; World 2 checked and fine).
- **Root cause:** the map camera (`dWCamera_c`, not decompiled) has no limits of its own: `0x8092CD30` copies the player's focus into the camera target every frame. The 16:9 game never shows the edge only because the art extends past where the camera goes; free-look clamps to per-map limits it computes when it starts (`0x8092D620` -> offset box at +0x658 / +0x664, applied by `0x8092DF30`). The wider 21:9 view reaches past the art.
- **Fix:** `nsmbw_wm_camera_clamp.cpp` (copy of 0x8092CD30) clamps the target x to that map's 16:9 limits pulled in by the extra 21:9 half-width (~180 units), and `NsmbwWmShrinkFreeLook` (`nsmbw_wm_camera_limits.cpp`, every map tick) pulls the free-look box in the same way. Limits measured with `NSMBW_DUMP_WMCAM=1` (World 1: 210..2200, World 3: 510..1800, World 4: -240..1290, World 5: 420..3360); only maps in that table are touched. World 3's castle half (sub-map 1, camera x 120..180, as wide as the 16:9 view) is zoomed instead: `AuroraSetPerspectiveZoom` (aurora `command_processor.cpp`) scales x and y of perspective projections by the aspect factor there, so its horizontal view is 16:9's and the top and bottom are cropped (developer's choice). The developer checked Worlds 2, 6-9 at 21:9: no edge, not changed. `NSMBW_DEBUG_MAP_WORLD=<n>` loads a world's map for tests; `NSMBW_WMCAM_CLAMP=0` turns the clamp off. Verified: World 1 and World 3 by the developer; World 3's castle half before/after zoom (edges gone). Follow-up after the developer's test (2026-11-21): World 5's right limit pulled in 140 and World 4's left in 100 (the far top corner still showed; perspective puts the far edge further in). World 4 walking still showed the top-left corner while free-look did not: free-look also limits depth (z), which the walking clamp did not; World 4 now clamps the walking target z to its free-look range too (-2460..-380, `[nsmbw][wmlimits]` now logs z). Only World 4 gets the z clamp (Worlds 1, 3, 5 were confirmed fine). Verified: World 5's right end and World 4's left end in free-look by the developer; World 4 walking z stays in range in a log; the top-left node itself not reached by script.
- **Scope:** NSMBW-specific.

## 2026-11-21 - World 2 map: sandfall black

- **Symptom:** World 2 map: the sand flowing over the dune ledges (behind the mushrooms and tower) drawn as dark brown/black wavy bands (developer's screenshot; reproduced in the portable copy with the completed save, `NSMBW_DEBUG_MAP_WORLD=2`).
- **Root cause:** bug class 3, exposed by the 2026-11-05 re-translation. The bands are material `mtSandTide` in `CS_W2a` (`WorldMap/CS_W2.arc`), which samples the CI8 texture `W2SandFall` (256x128, 224-entry RGB565 palette). The ground's CI8 texture `W2_desert` (32-entry palette) shares palette slot TLUT0. NW4R g3d's palette loader (0x8024BAD0) compares each material's 12-byte `GXTlutObj` with the one it last loaded into that slot and skips `GXLoadTlut` when they match. Since 2026-11-05 g3d's bind (0x8023E4D0) calls our native `GXInitTlutObj`, which built the host object but left the guest object's bytes at zero, so both palette objects compared equal: only the ground's palette was ever loaded, and the sandfall was converted with 32 entries. Every pixel index 32..208 then became transparent black. Evidence: `NSMBW_LOG_TLUT` showed one load per frame (the ground's) and `resolve ... 256x128 -> objId=1 n=32` every frame; `NSMBW_DEBUG_TEXWHITE=256x128:9` removed the dark bands.
- **Fix:** the `GXInitTlutObj` HLE (`runtime/src/hle/gx/gx_texture.cpp`, commit 0383ddf) writes the guest object as the game's own 0x801C7660 does: +0 format << 10, +4 `0x64000000 | (addr >> 5)`, +8 u16 entry count. After: both palettes load each frame (`resolve ... 256x128 -> objId=2 n=224`), the bands are golden sand (screenshot), and the developer confirmed it fixed.
- **Scope:** General (any title whose engine compares or copies `GXTlutObj` bytes after `GXInitTlutObj`); the map is NSMBW's. Diagnostics added: `NSMBW_LOG_TLUT` now logs each palette object once with its guest bytes, plus aurora's palette conversions and resolves; `NSMBW_LOG_TLUT_ALL=1` logs every load; `NSMBW_LOG_TEXFMT` prints the raw texture-object words; `NSMBW_LOG_DRAW_TEXGEN_TEX=<w>x<h>` limits the per-draw log to one texture size.

## 2026-11-21 - World 4 map: blocky blue rectangles behind the clouds (HD pack file)

- **Symptom:** World 4 map, top of the view: stepped medium-blue rectangles behind the clouds (developer's screenshot, free-look). The developer's console/Dolphin reference shows a smooth blue sky band.
- **Root cause:** the HD texture pack's replacement for `W4_Cloud_fix` (`texture_replacements/SMN/World/Clouds/tex1_256x80_5040f01a9e7ecc48_6.dds`, 2048x640 BC7) has blocky colour data where its alpha is 0. The backdrop `mtCloudB` (`CS_W4`, object `polygon105`: one continuous sheet, V -0.683..1.283, T clamp) is opaque and ignores alpha, so it shows that colour; the disc texture's colour there is a smooth gradient. Ruled out on the way: the indirect ripple (`water_wave1mm` forced white), the blended layer `mtCloudA` (`NSMBW_DEBUG_SKIP_DRAWS=256x80:1`: blocks stay), vertex colours (B alone with a white texture), the texture decode. Proof: the same view with `texture_replacements = false` has no blocks (screenshot). aurora uploads BC7 to the GPU unchanged (`dds_io.cpp`), so nothing of ours sits between the file and the screen.
- **Fix:** aurora's pack index skips that file by name (`kIgnoredReplacements` in `aurora-main/lib/gfx/texture_replacement.cpp`, commit 0383ddf; logged as `ignoring known-bad pack file`), so every player with this pack gets the disc's 256x80 clouds there; the rest of the pack is unchanged (306 files indexed instead of 307). Developer's decision (remove rather than repair). Verified: same view with the pack on, no blocks (screenshot).
- **Scope:** NSMBW-specific (pack content). New switch `NSMBW_DEBUG_SKIP_DRAWS=<w>x<h>:<blend mode>` (aurora `command_processor.cpp`) drops draws by texture size and blend mode, to look at one layer of an effect.

## 2026-11-22 - Linux guest fibers overflow a 64 KiB host stack

**Symptom:** a guest fiber running 129 nested calls with 4 KiB frames crashes with SIGSEGV.

**Root cause:** the Linux branch passed 64 KiB to libco's fixed-size stack allocator.
Windows `CreateFiber` interprets that size as an initial commitment, with a larger
reserve inherited from the executable. Raising the Linux main thread's stack
limit does not grow the separately allocated fiber stacks.

**Fix:** `runtime/include/host_fiber.h` allocates 16 MiB for Linux guest fibers.
`GuestFiberManager` uses that allocator. The same real-libco regression test in
`runtime/tests/linux/fiber_stack.cpp` changes from exit 139 to a successful return.

**Scope:** General Linux runtime; Windows fiber allocation is unchanged.

## 2026-11-22 - NSMBW Linux memory-fault handling and diagnostics

**Symptom:** native compilation stops in `ReportFatalGuestFault` on Win32-only
`CaptureStackBackTrace` types. NSMBW's entry point also installs no POSIX fault
handler, so protected guest pages cannot reach the existing fault resolver.

**Root cause:** the stack diagnostic was not platform guarded. Linux fault
handling existed only in Mario Kart Wii's `main.cpp`, excluded from NSMBW.

**Fix:** use `backtrace` for the Linux diagnostic and install the SIGSEGV/SIGBUS
dispatcher from `runtime/include/posix_memory_fault.h` in the NSMBW entry point.
It passes the fault address and x86 write bit to `GuestFlat::HandleAccessViolation`,
resumes handled accesses, and preserves fatal signals for unrelated faults.
`runtime/tests/linux/memory_fault.cpp` tests protected reads/writes and a fatal
unhandled signal using actual page protections and a child process.

**Scope:** NSMBW-specific handler installation; General Linux stack diagnostic.

## 2026-11-22 - Fresh translations miss native-only character/card and map calls

**Symptom:** a clean USA build reaches the title but stops at character selection
with `missing_target` for `0x80773220`, called from `0x807736E0`.

**Root cause:** `nsmbw_p1_character.cpp` calls the card setter through
`InvokeDirectCpu<kCardSetter>`. The translator does not discover calls from
handwritten C++; the setter was absent from `function_map.txt`. Auditing the
other constant native callees found the same gap at `0x809079B0`, called by
`nsmbw_wm_camera_clamp.cpp`.

**Fix:** seed both PAL addresses in `projects/nsmbw/function_map.txt` and regenerate
the affected translations and shard manifest. Both map to the same USA addresses.

**Scope:** NSMBW-specific translation inputs; applies to fresh builds on either OS.

## 2026-11-23 - Setup: picking a disc image inside `disc\` deletes it (GitHub issue #10)

- **Symptom:** v0.3.0 reporter put `DISC.rvz` in `<game folder>\disc\`, chose "Disc image...", got "Could not move the extracted disc into the game folder" and the image was gone.
- **Root cause:** `ExtractDiscImage` replaced any old extraction with `fs::remove_all(disc)`; the image lives inside `disc\`, so it was deleted. The `remove_all` error code was also ignored. The image deletion reproduced exactly (2026-11-23, portable copy, PAL .rvz in `disc\`). The reporter's rename failure did not reproduce here (the rename succeeded); likely cause, unconfirmed: something (an Explorer window open on `disc\`, antivirus) held the emptied directory so it could not be removed or replaced.
- **Fix:** `nsmbw_launcher_setup.cpp` no longer wipes or replaces `disc\`: it removes its entries one by one, skips the picked image, aborts with a message if a removal fails, then moves the extracted entries in. Tested same setup: old build deleted the image, new build kept it, extracted beside it, and the launcher accepted the disc.
- **Scope:** General (launcher setup, any version).

## 2026-11-25 - The game is always in English (no way to pick a language)

- **Symptom:** a PAL disc with English, French, German, Spanish and Italian folders (`EU/EngEU`, `FraEU`, `GerEU`, `SpaEU`, `ItaEU`) always played in English; nothing in Config.toml or the F10 menu changed it.
- **Root cause:** a console service the runtime does not provide. The game's language folder comes from `dGameCom::AreaLanguageFolder` (0x800B4670) -> `GetLanguageHBM` (0x800B4630) -> `SCGetLanguage` (0x801DD460), which looks up SYSCONF item 11 (`IPL.LNG`; SYSCONF is the Wii's system-settings file) through the SC item lookup 0x801DC9F0. The runtime never fills the SC buffer (`nsmbw_sc_deferred_write_sync.cpp`), so the lookup fails and `SCGetLanguage` returns its fallback, English. The translated body (`build/nsmbw/functions/func_801DD460.cpp`) confirms it; it is not a leaf, so callers (0x800B4630, 0x80107DA0, 0x801D0940, 0x801D0AC0) are not inlined around the override.
- **Fix:** PR ral1009/NSMBWiicompiled#11 (ElAmine01), commit `ca42f40`. `SCGetLanguage_HLE` (`runtime/src/hle/sc.cpp`) bound at 0x801DD460 (`projects/nsmbw/native/nsmbw_sc_language.cpp`; USA maps it to 0x801DD320, same body) answers from Config.toml `[game] language = "en" | "fr" | "de" | "es" | "it" | "auto"`; `NSMBW_LANGUAGE=<text>` overrides it for a test run. Only languages whose `files/<EU|US>/<Lang><EU|US>/Message/Message.arc` exists are offered (`RuntimeConfigFile::DiscLanguages`); one the disc lacks gives English and a log line. Fixed at the first call, so a change applies after a restart. F10 > Advanced > Language edits it. Two corrections made while testing it:
  - `auto` read `GetUserDefaultLocaleName` (the regional *format*, dates and numbers), not the display language: an English Windows with French formats would have picked French. Now `GetUserDefaultUILanguage` (`runtime_config.h`, `SystemLanguageCode`).
  - The F10 row showed `NSMBW_LANGUAGE` instead of the saved value, so in a run with the override a Left/Right press was saved but the row did not move (developer report: "pressing right didn't change the language option"; the USA copy's Config.toml had `language = "es"` written while the row still said French). The menu now reads `SavedLanguageText()`; only the running language uses the override.
- **Verified (2026-11-25, portable copies, screenshots in `build_nsmbw/shots/lang_*`, `usa_*`):** PAL map in French, German, Italian (Italian set through Config.toml); Spanish title ("Pulsa 2 para comenzar"); French pause menu with the added Options button; Spanish course clear ("¡Nivel completado!", reached with `NSMBW_DEBUG_GOTO=1:5`); French and Spanish game over (French/German/Italian `gameOver` layouts are byte-identical to English apart from file names, so "GAME OVER!" in English is the disc's own; Spanish has "¡Fin del juego!"). NTFS last-access times show the game reading `SpaEU`'s fonts, `Message.arc`, `wiiStrap.arc`, `corseClear.arc` and (at game over) `FraEU`'s `gameOver.arc`. `nl` -> English with `Unknown game.language="nl"`; `fr` on a disc copy without `FraEU` -> English with `game.language="fr" is not on this disc`. F10 row: shows the disc's five languages and Auto, Right saves to Config.toml, the next start uses it; after the override fix the row follows presses with `NSMBW_LANGUAGE` set. USA (E1): French and Spanish maps, `FraUS`/`SpaUS` `Message.arc` read. HD pack loaded (306 files) in these runs; the F10 menu draws normally over non-English scenes.
- **Not verified:** `auto` on a non-English Windows (this PC is en-US); the staff roll (`staffroll.bin` is per language); USA pause/course clear/game over.
- **Scope:** NSMBW-specific binding; the class (a console setting the runtime has no SYSCONF for, so the SDK getter returns its fallback) is general. New test switch `NSMBW_DEBUG_P1_LIVES=<n>` (`nsmbw_tick_read_pump.cpp`) sets Mario's lives 60 frames into the first course after a map, to reach game over in a script.

## 2026-11-26 - A Config.toml with a syntax error is silently ignored on every launch

- **Symptom:** a hand-edited Config.toml with a TOML error gave no message. The common one is `dvd_root = "C:\Games\NSMBW"`, where `\G` is an escape in a double-quoted string. Every setting fell back to its default on every launch, and F10 changes did not stick: `WriteSetting` rewrites the file line by line, so the broken line stayed. Before the launcher (2026-11-14) the player saw "No DVD root is configured" instead.
- **Root cause:** `RuntimeConfigFile::ParseConfig` catches the parser's exception, prints `Invalid TOML; using built-in defaults` to stderr (the log file in release builds) and returns defaults. Nothing told the player. The launcher then re-found `disc\` next to the exe and started the game, which hid the problem.
- **Fix:** `RuntimeConfigFile::ConfigParseError()` (`runtime/include/runtime_config.h`) returns the parser's message. The launcher calls it before anything reads the file (`CheckConfigReadable`, `runtime/src/product/nsmbw_launcher_setup.cpp`) and shows a Yes/No box with that message (file, line, a caret under the character), a hint about backslashes in double quotes, and the choice. Yes renames the file to `Config.toml.bad` and writes a fresh default one; No quits without touching it. Self-test runs (`NSMBW_AUTO_PRESS_SELFTEST`) only log it. It runs before the first `RuntimeConfigFile::Get()`, so the launcher and the game DLL (each has its own copy of that cached config) both see the fresh file.
- **Verified (2026-11-26, portable copy, PAL):** with `dvd_root = "C:\Games\NSMBW"` the box showed `toml::parse_basic_string: invalid string format` at line 5 (read back from the dialog's own window). No: the launcher exited, the file was unchanged, no `.bad`. Yes: `Config.toml.bad` holds the old text, the new file is the default template, the launcher re-pointed `dvd_root` at `disc\` and logged `disc: Europe (PAL), revision 1`. A valid file: no box, straight to the disc line. The caret does not line up under the character in the box (proportional font); the line number is right.
- **Not covered (fixed 2026-12-01):** the Linux launcher (`projects/nsmbw/linux/setup.cpp`) had no such check; fixed by LeRatierBretonnien, see the 2026-12-01 entry. A reset still loses every setting, including a `dvd_root` that pointed somewhere other than `disc\` (setup then opens).
- **Scope:** General (launcher; any title reading `runtime_config.h` has the same silent fallback). The related open item about the template's `nand_root` example does not apply to NSMBW: its template has only `dvd_root`, in single quotes; the `nand_root` example is in the Mario Kart branch, and is valid TOML as written there.

## 2026-11-29 - 2-2: dropping out of the sky area at its right end kills you (GitHub issue 13)

- **Symptom:** v0.3.0 reporter: in World 2-2's sky area (area 1, zone 1, reached by the vine), falling off the bottom to leave counts as a death every time, so the second star coin can't be kept. The developer saw it at 16:9 too, only towards the right end, where the level expects the drop. Falling just right of the vine worked.
- **Root cause:** the per-frame camera (0x8007A6C0) is a structural copy in `projects/nsmbw/native/nsmbw_wide_camera.cpp`, and every file in that folder was built with `-ffast-math` (`mkw_apply_common_compile_options`). Fast-math let the compiler drop the copy's `float` casts, which are the PPC's single-precision rounding points (`fadds`). The camera's lower y limit, height 272 + zone bottom −1328, stayed the double −1055.999983 instead of −1056.0. The truncating `stfs`-style store made it −1055.999878 (one ulp above −1056), seen as the camera's `pos.y` from the zone's first frame. The actor spawner's scroll check (`dActorCreateMng_c::MapActorScrollCreate`, NSMBW-Decomp) truncates that to 1055, so its lowest tile row was (1055 + 272 + 32) >> 4 = 84. The exit triggers (sprite 179 = `AC_NEXTGOTO_BLOCK`, 256 × 256 spawn box from their position at y 1360, so tile row 85) sit exactly at the zone's bottom edge and never spawned as their columns scrolled in: 3 of 9 existed (the ones the entry spawn's +48 margin caught, near the vine). A fall elsewhere hit `checkDisplayOutDead` instead of a trigger.
- **Ruled out on the way:** the camera copy's text (identical to the current translation apart from its two narrow-zone edits); the zoom copy at 0x80078EB0 (no change at 16:9); `fmuls` 25-bit rounding (already emulated); the zone data (bottom exactly −1328). A temporary log inside the copy showed the limit register holding −1055.999983 while its `static_cast<float>` printed the same unrounded value, which only happens when the compiler drops the cast.
- **Fix:** `runtime/cmake/NsmbwProduct.cmake`: `nsmbw_native` also gets `MKW_TRANSLATED_PPC_FP_OPTIONS` (`-fno-fast-math -ffp-contract=off`, the translated shards' options), listed last so it wins.
- **Verified (2026-11-29, portable copy, PAL):** camera `pos.y` −1056.000000 at zone entry (was −1055.999878); 8 exit triggers created (was 3). Mario dropped at x 3548 (16:9) and x 3560 (21:9) takes `DemoNextGotoBlock` and the scene change (was `DemoFallDown`). New test tools: `NSMBW_DEBUG_P1_POS`, `NSMBW_LOG_CAMERA_Y` (CLAUDE.md).
- **Not verified:** other structural copies were also built with fast-math since they were added (the wide camera since 2026-11-19, the zone zoom since 2026-11-22, others earlier); any other one-ulp camera or physics difference they caused is fixed by the same change but was not looked for. Not played by hand.
- **Scope:** General (any title's native structural copies compiled with fast-math). The spawn margin that made one ulp matter is NSMBW's own level design.

## 2026-11-29 - 2-2 at 21:9 crashes a few seconds in (`missing_target` 0x0)

- **Symptom:** developer report: entering World 2-2 at 21:9, the background looks broken and the game crashes almost at once. Reproduced: `missing_target - guest address 0x0 was called ... (caller LR=0x802d3a50)`, during drawing (`dGraph_c::painter` → `ScnRoot::DrawOpa`). Also on the title screen when its demo course is 2-2.
- **Root cause:** `EGG::TextureBuffer`'s pool. `dSys_c::create` (0x800E49C0) gives `TextureBuffer::initialize` (0x802D3780) a fixed 2,752,512 bytes and 128 buffer objects. Screen effects ask for screen-sized buffers; at 21:9 the canvas is 1.3125× wider (the crash asked for 420 × 228). When no free chunk is big enough, the allocator (0x802D38B0) returns without linking the buffer anywhere: the effect draws from a buffer with no memory, and the object never returns to the free list. After 128 such frames the list is empty, and 0x802D39F0 calls the virtual function of a null object.
- **Fix:** `projects/nsmbw/native/nsmbw_texture_buffer_pool.cpp`: a structural copy of 0x802D3780 that multiplies the pool size by the canvas width factor (`g_nsmbwAspectWidthFactor`, set when the window opens, before the game boots), rounded up to 32 bytes. 16:9 and 4:3 keep the original size.
- **Verified (2026-11-29, portable copy, PAL, 21:9):** log `TextureBuffer pool 2752512 -> 3612672 bytes`; the title (2-2 demo) and 2-2 itself ran 15+ s with no crash.
- **Not fixed by this:** at 21:9 the 2-2 background still differed from 16:9 (next entry).
- **Scope:** NSMBW-specific (a fixed pool sized for the original canvas); the class (a game buffer sized for 16:9 that a wider canvas outgrows) is general to the ultrawide work.

## 2026-11-29 - F10 menu stays English after changing the game language

- **Symptom:** developer report: with the language option set (2026-11-25), the game switched but the F10 options menu, the cutscene-skip prompt and the rest of our own text stayed English.
- **Root cause:** our menus' text is hard-coded English in C++, with no translations. Also, the menu always loaded the English fonts (`FindFontDir`, whose comment said the language folders' fonts were byte-identical). They aren't: each language's message and Mario fonts carry only that language's accents, and the English ones have none (CMAP dump of every `EU/*/Font/*.brfnt`, 2026-11-29).
- **Fix:** `runtime/src/product/nsmbw_menu_text.{h,cpp}`: `T("English")` returns German, French, Spanish or Italian text for `RuntimeConfigFile::RunningLanguage()`, and the call sites (options menu, controls' choices, cutscene skip, title quit) wrap their literals. `nsmbw_menu_art.cpp` loads the running language's font folder, and `Font::Find` draws an accented letter the font lacks as its plain letter (French ê → e). `projects/nsmbw/tools/check_menu_text_glyphs.py` lists every string that needs that fallback. Five that lost a letter, or would have drawn a blank (German ß in the Mario font), were reworded.
- **Verified (2026-11-29, portable copy, PAL, `NSMBW_LANGUAGE`):** F10 tabs in French (Graphics, Controls, Advanced), German (Graphics, Advanced) and Italian (Advanced) by screenshot. Accents draw, labels fit, and the shortened power-up note no longer runs into the prompts. The glyph check is clean on the PAL fonts and on the USA disc's French and Spanish.
- **Not verified:** Spanish on screen; the bindings screen and its rebind prompt in any language; the USA build. The translations are Claude's drafts, not checked by a native speaker.
- **Scope:** NSMBW-specific.

## 2026-11-29 - 2-2 at 21:9: a blurred panel and a band stay fixed on screen

- **Symptom:** after the pool fix, 2-2 at 21:9 showed two rectangles that stayed put while the level scrolled: an upper panel of blurred sand-and-pyramid art (about screen x 97..315 of 640) and a blue band to its right below it. 16:9 showed neither (`build_nsmbw/shots/bg169_*` vs `bg219_*`).
- **Root cause:** aurora's wide-viewport squeeze (`apply_xf_viewport`, `aurora-main/lib/gx/command_processor.cpp`) squeezed every viewport wider than 640 into the frame, including one that isn't the scene. 2-2's background blur (an EGG post effect) captures the frame, then runs its blur passes in the frame buffer's corner: it sets a canvas-wide viewport with its origin moved to the corner, `(220,108)` 840 wide at 21:9 (`(320,208)` 640 wide at 16:9), with the scissor on the 420x228 scratch area. The squeeze turned that into `(168,108)` 640 wide, so the passes drew shifted 52 px and shrunk; the copies back from `(220,108)` read the wrong pixels, and the effect's own save/restore of that corner then left them on screen. Found with `NSMBW_LOG_TEXFMT` (the copy chain) and `NSMBW_LOG_DRAW_TEXGEN_TEX=420x228` (the passes' `vp=(168,108 640x456) scissor=(220,108 420x420)`).
- **Fix:** squeeze only a viewport whose left edge is at the frame's edge (|left| <= 8; the scene's is 0, or +-2 from the 340/342 offset). An offset viewport keeps its real coordinates, as at 16:9.
- **Ruled out:** squeezing texture-copy sources wider than 640 the same way (the effect's first capture reads `(0,0 840x456)`). Tried first: no visible change alone, and no visible difference once the viewport fix was in (A/B by env switch, three matching positions), so it was removed.
- **Verified (2026-11-29, portable copy, PAL, 21:9):** walking through 2-2's start, the background matches 16:9 at every screenshot (`bg219f_*` vs `bg169_*`); 1-1 and the World 1 map at 21:9 look as before (`reg219_*`). The title screen at 21:9 was not caught on screen in that run.
- **Scope:** General to the ultrawide squeeze (aurora); the corner-viewport trick is NSMBW's (EGG post effects).

## 2026-11-29 — Underwater title: stale picture for half a second

- **Symptom:** with F10 > System > Title screen = Underwater, the title first showed a smeared, magnified picture of the seafloor tiles, green ground and no water tint for about half a second, then looked right (developer report, 16:9 and 21:9).
- **Root cause:** the water (`AC_BG_WATER`, sprite 138) redraws a capture of the screen. Its first frames read that capture before it holds the scene. Ruled out: the HD pack (same with it off), and the water appearing late (without the water sprite the background is right). 1-4 has the same water, but there its first frames sit under the black course-in screen: 40 ms captures of 1-4's entry were correct from the first visible frame. The title's circle wipe starts at once, so they show.
- **Fix:** `nsmbw_title_biome::Draw` (called from the options menu's per-frame draw) keeps the underwater title black for 0.75 s from the scene's start, then fades in over 0.2 s. Verified with 80 ms captures: black, then a fade into the correct water.
- **Scope:** NSMBW-specific (our title-screen biomes). The timing is fixed rather than tied to the water being ready; a much slower load could still show the end of it.

## 2026-11-30 - A Riivolution pack's `<savegame>` redirect is ignored

- **Symptom:** a test pack with `<savegame external="/swaptest/save" clone="true" />` logged `[riivolution] savegame redirect: ...` and the folder was created, but it stayed empty; the game kept reading and writing the normal NAND save.
- **Root cause:** `ResolveRiivolutionSaveHostPath` (`runtime/src/hle/storage/nand_fs.cpp`) only redirects paths under the title's `data/` folder (`/title/00010004/<id>/data`, written for Mario Kart Wii's `rksys.dat`). NSMBW opens its save in the title folder itself: `NSMBW_LOG_NAND=1` shows `IOS_Open('/title/00010004/534d4e50/wiimj2d.sav')` and `banner.bin` beside it. Why the game's path has no `data/` although our `NANDInit` writes `.../data` as the home directory was not found.
- **Fix:** files directly in the title folder are redirected too; its sub-folders (other than `data/`, handled as before) are not. Verified (portable copy, release-configured PAL DLL): with the pack on, `wiimj2d.sav` (16288 bytes) and `banner.bin` were cloned into the pack's `save` folder at boot. Writes during play go through the same function but were not exercised.
- **Scope:** General class (the redirect assumed every title keeps its save under `data/`); the path itself is NSMBW's.

## 2026-11-30 - Release builds' log file loses lines

- **Symptom:** in `nsmbw_data/NSMBWCompiled.log` (release builds) the `[riivolution]` lines and the `[dvd] disc index` line were missing, and one line began mid-way (`.arc (10816 bytes)`). The console build printed them.
- **Root cause:** `NsmbwGameMain` (`runtime/src/product/nsmbw_product.cpp`) opened the log twice, `freopen(path, "w", stdout)` and `freopen(path, "a", stderr)`. Two opens are two file handles with their own write positions, so each stdout flush wrote over whatever stderr had appended at that offset. The lost lines were all stderr (`RT_LOG`, `fprintf(stderr, ...)`).
- **Fix:** stderr is pointed at stdout's file with `_dup2` (`dup2` elsewhere). A duplicated handle shares one file position, so each flush lands after the previous one. Lines from the two streams can still appear out of time order (each flushes its own 64 KB buffer), but nothing is overwritten. Verified (release DLL, Primm pack): the `[riivolution]` and `disc index` lines are present.
- **Scope:** General to any build that sends both streams to one file; the code is NSMBW's.

## 2026-11-30 - Our title-screen biomes restyle a mod's title course

- **Symptom:** with Primm Level Pack (which replaces `/Stage/01-40.arc`, the title-screen course) and a non-default F10 > System > Title screen, the mod's title layout was drawn in our biome's look.
- **Root cause:** `GenerateTitleBiomes` (`runtime/src/product/nsmbw_layout_patch.cpp`) builds the biome copies from whatever file is served for 01-40, which after the overlay is the mod's.
- **Fix (developer's call: the mod wins):** `RuntimeDvd::IsReplacedByMod` (`dvd.cpp`) says whether a mod supplies a disc path; when it supplies 01-40 the biomes are not built, so the F10 row hides and the mod's title is untouched. Verified with `NSMBW_TITLE_BIOME=lava`: with Primm its own title shows (`shots/tb_mod_1_0.png`); without a mod the lava title shows (`tb_nomod_1_0.png`).
- **Scope:** NSMBW-specific (our title biomes).

## 2026-11-30 - Options menu controls sit in different columns; no mouse

- **Symptom:** developer report: "a lot of buttons are in random places", mismatched, odd to navigate, and nothing can be clicked. Screenshots: pickers, On / Off pairs, actions and sliders each start and end at a different x; a six-row tab packs its rows tighter than a five-row one; the selected picker grows past the others.
- **Root cause:** `DrawRow` (`runtime/src/product/nsmbw_options_menu.cpp`) centred each row kind at its own x and width (pickers 150 / 180, toggles 106 and 196 / 80, actions 150 / 160, sliders 128 / 190, players 126 + 242), the selected button grew 1.13x, and six-row tabs used 25-unit spacing. Mouse events were never read.
- **Fix:** one control box for every row (16:9: x 60..262), no growth when selected, five rows at 30 units with a scroll bar for more, the window widened with a 21:9 picture, and a hit list per frame so every control, tab, prompt and scroll arrow responds to the mouse. Verified in screenshots at 16:9 and 21:9 and with `NSMBW_OPTIONS_MENU_TEST_CLICK`.
- **Scope:** NSMBW-specific (our own menu).

## 2026-11-30 - Restart left the course music playing

- **Symptom:** developer report: after Restart (pause window), the course starts again but its music carries on instead of starting over.
- **Root cause:** the restart went course -> course intro -> course with `dInfo_c::startGame`; the game's own course entry comes from the map, whose scene change stops the map music. `dAudio::setNextScene` (0x8006A620) only stops or swaps music for some scene pairs, and nothing stopped the course's song on this path, so the same song kept playing. Not traced into the sound manager: the fix uses the call the game makes when it wants the course music to stop.
- **Fix (`projects/nsmbw/native/nsmbw_practice.cpp`; developer confirmed the music restarts, 2026-12-02):** before `startGame`, `SndSceneMgr::fn_8019be60(sInstance, 1)` - the whole body of `daPyDemoMng_c::stopBgmGoalDemo` (0x8005B810), the goal pole's music stop - and `dScCrsin_c::m_isDispOff = 1` so the intro shows no lives screen, as the game's own restarts do. A version that went through the world map was turned down (no map, no lives screen). Verified: course -> intro (black, `rs_t21.png`) -> course, the flag back to 0 at course start. The music itself was confirmed by the developer by ear (2026-12-02).
- **Scope:** NSMBW-specific (our Restart).

## 2026-11-30 - Options menu drawn at 16:9 size over a letterboxed 21:9 picture

- **Symptom:** developer screenshot: with a 21:9 picture in a 16:9 window, the options window covered the black bars at the 16:9 size instead of fitting the picture.
- **Root cause:** `nsmbw_menu_draw::Canvas` laid the menu out in the largest 16:9 area of the whole window; only a 21:9 *window* widened it.
- **Fix:** `Canvas` takes the running picture's aspect ratio and lays out in the largest area of that shape (letterboxed when the window is narrower), so the menu has the picture's height and width. Verified: `lb_graphics_t17.png` (21:9 picture in the 4:3 test window); a 21:9 window as before (`uw_input.png`).
- **Scope:** NSMBW-specific (our own menu).

## 2026-12-01 - A broken Config.toml is still silently ignored on Linux

- **Credit:** fixed and tested by LeRatierBretonnien (PR ral1009/NSMBWiicompiled#17).
- **Symptom:** on the native Linux launcher, a hand-edited `Config.toml` with a TOML error (e.g. `dvd_root = "C:\Games\NSMBW"`, where `\G` is an escape) produced no message and every setting fell back to defaults on every launch. The 2026-11-26 fix covered only the Windows launcher.
- **Root cause:** `RuntimeConfigFile::ParseConfig` catches the parser's exception and returns defaults, and `LoadConfigFile` is reached only through `Get()`, a function-local static. `PrepareLinuxGame` (`projects/nsmbw/linux/setup.cpp`) read `ResolvedDvdRoot()` without ever calling `ConfigParseError()`, so the bad file stayed cached for the whole session - in the launcher and, after `dlopen`, in the game library's own copy.
- **Fix:** `CheckConfigReadable(bool unattended)` at the very top of `PrepareLinuxGame`, before any config read. An attended launch gets an SDL3 Yes/No message box (Reset / Quit); Reset renames the file to `Config.toml.bad` and calls `EnsureConfigFile()`. Unattended and self-test runs log the error and continue on defaults without waiting on a dialog. `NSMBW_CONFIG_ERROR_TEST=reset|quit` drives the choice in tests, the same way `NSMBW_UPDATE_PROMPT_TEST` drives the Windows updater prompt. Four cases added to `test_linux_launcher.py`.
- **Verified:** 18/18 `test_linux_launcher.py` cases pass against a launcher compiled from the real sources (system SDL3 3.4.20 plus a local imgui stub; the setup window is not exercised by these cases). An invalid config reports the error and leaves the file alone when unattended; `reset` keeps `Config.toml.bad` with the old text and writes defaults; `quit` exits 0 without touching the file; a valid config produces no warning. Not verified in a real Linux game session: the contributor had no supported disc at the time (see MASTER_PLAN 2026-12-01).
- **Scope:** General (launcher; any title reading `runtime_config.h` has the same silent fallback). Same class as the 2026-11-26 Windows fix.

## 2026-12-01 - Fresh PAL translation misses `0x802D3590` (`missing_target` on boot)

- **Credit:** found, fixed and tested on Linux by LeRatierBretonnien (PR ral1009/NSMBWiicompiled#17).
- **Symptom:** the first clean Linux P1 build crashed with `SIGSEGV` 12 s into boot: `missing_target - guest address 0x802d3590 was called but is not translated or registered (caller LR=0x802d37f0)`, just after the four REL ranges were reserved in the dylink heap.
- **Root cause:** `0x802d37ec` is a direct `bl 0x802d3590` (`4bfffda5`) in `EGG::TextureBuffer::initialize`, and the word at `0x802d3590` is a normal PowerPC prologue (`9421fff0 stwu`, `7c0802a6 mflr`). The address was missing from `projects/nsmbw/function_map.txt` (the next entry is `802D35E0`), so a translation from a freshly extracted disc never seeded it and produced no `func_802D3590.cpp`. Same class as the 2026-11-22 fresh-translation gap, which was about calls out of handwritten C++; this one is a direct guest `bl` that the discovery pass did not reach.
- **Fix:** added `802D3590 func_802D3590` to `projects/nsmbw/function_map.txt`, re-ran `translate-recursive 0x80004050` for the DOL (16 177 -> 16 179 functions), regenerated the shard manifest (40 972 -> 40 974 unique functions) and rebuilt. The generated `func_802D3590.cpp` is 3,044 bytes.
- **Verified:** after the rebuild, a 180 s smoke run reached `WORLD_MAP -> CRSIN -> STAGE -> WORLD_MAP` with no `missing_target` and no crash (release log `nsmbw_data/NSMBWCompiled.log`, see MASTER_PLAN 2026-12-01 late). Note: an accumulated Windows `build/` may not reproduce this, which is why a clean Linux translation did.
- **Scope:** NSMBW-specific translation inputs; applies to fresh builds on either OS.

## 2026-12-02 - Pause menu ignores input after a Restart

- **Symptom:** developer report: after Restart, opening the pause menu again in the restarted course showed the window but it took no input.
- **Root cause:** Restart locks the pause handler while its window stays open (`g_restartLockedWindow`, `projects/nsmbw/native/nsmbw_pause_options.cpp`), recognising that window by its address. The restarted course's new pause window was allocated at the same address, so the lock still matched and the handler kept returning early.
- **Fix:** the lock is cleared in the pause window's `create` override (0x8015A750), so every new window starts unlocked. Developer confirmed in play (2026-12-02).
- **Scope:** NSMBW-specific (our Restart). The class is general: an object identified only by its heap address can be a new object at the same address.

## 2026-12-02 - va_codemod wrapped a memory-range boundary in riivolution.cpp

- **Symptom:** running `va_codemod.py --shared` for an unrelated change rewrote `layout.data.push_back({0x80000000u, 0x80004000u})` in `runtime/src/hle/storage/riivolution.cpp` to `NSMBW_VA(0x80004000u)`, and added the `nsmbw_va.h` include. On main, `--shared --check` kept reporting that file as one to change.
- **Root cause:** the tool wraps any literal that looks like a game address. 0x80004000 there is the start of the DOL (the end of low memory), the same on every version, so mapping it would shift the range in the USA build. The PAL build was unaffected (PAL maps to itself).
- **Fix:** the line carries `// nsmbw-va: not an address`, so the tool skips it (`--shared --check` reports 0 files).
- **Scope:** General (the codemod tool, any literal that is a memory-map constant rather than a game address).

## 2026-12-12 - A failed or second disc import replaced the disc already in use

- **Credit:** found and fixed by HodgkinsStudios (Linux: PR ral1009/NSMBWiicompiled#25; Windows: #28).
- **Symptom:** picking a disc image extracted it over the previous one: on Linux into `discs/<version>`, on Windows into `disc\` next to the exe. A second image of the same revision replaced the first, and an import that failed partway could leave the old disc gone.
- **Root cause:** both launchers had one fixed destination per version (Linux) or per install (Windows), so every import competed for it.
- **Fix:** `runtime/include/nsmbw_disc_import.h` (`NsmbwImageImport`): each image gets `discs/images/<hash>/data-<random>/` in the user-data folder, extracted into a `.import-*` staging folder and renamed into place only after the disc check passes. A receipt (`source`: size, modification time, path) lets the same unchanged image reuse its extraction. Both launchers can cancel an import. Linux also ignores a relative `XDG_DATA_HOME` / `HOME`, as the XDG spec requires.
- **Verified (developer's PC, Windows, 2026-12-12):** `--disc` with the PAL `.rvz` extracted and reached the title; a second run reused the same `data-*` folder and reached a level. A Mario Kart Wii `.rvz` was refused ("not New Super Mario Bros. Wii"), its staging folder removed and `dvd_root` left as it was. Cancel was not tried. Linux: contributor's 21/21 launcher tests, not re-run here (no Linux machine).
- **Scope:** General (any launcher that imports a disc image).

## 2026-12-12 - Audio DMA kept a stale block length after the guest's callback

- **Credit:** found and fixed by HodgkinsStudios (PR ral1009/NSMBWiicompiled#26).
- **Symptom:** none seen in NSMBW. The contributor describes inconsistent audio timing when a guest callback stops or reprograms DMA.
- **Root cause:** `Audio_HLE_Tick` (`runtime/src/hle/audio/audio.cpp`) computed the block length in seconds once, before its loop, from the descriptor as it was then. The guest's AI callback (run between blocks) can change the length, sample rate or stop DMA; the loop went on consuming the time accumulator at the old block length, kept pushing blocks after a stop, and the final `bytesLeft` used the old length too.
- **Fix:** each block re-reads the descriptor under the lock (stopping if DMA is off), recomputes the block length, and `bytesLeft` uses the current descriptor. The callback-busy flag is cleared if the callback throws. Timing work is skipped unless `NSMBW_LOG_AUDIO_BACKLOG` is set.
- **Verified:** P1 smoke run after the merge, 150 s with `NSMBW_LOG_AUDIO_BACKLOG=1`: 76 two-second windows, from the second one on 666-667 blocks (100% of real time), backlog 0.000-0.09 s. Not listened to.
- **Scope:** General (shared audio HLE). Whether NSMBW ever changes the DMA length mid-stream was not checked.

## 2026-12-12 - First-launch options menu could call guest sound code too early

- **Credit:** HodgkinsStudios (PR ral1009/NSMBWiicompiled#27).
- **Symptom:** contributor report of possible startup instability; not reproduced here.
- **Root cause (reported, not confirmed):** the options menu opens on first launch before the game's sound archive and players exist, and treated that like the in-game menu: menu sounds and the sound pause go to guest code that may not be initialised.
- **Fix:** `nsmbw_options_menu.cpp` marks the first-launch menu `MenuAudio::Startup`: it plays no menu sounds and does not pause the game's sound; any other open is unchanged.
- **Verified:** `NSMBW_FIRST_LAUNCH_OPTIONS=1` run: `[menu] opened: first launch`, closed with Escape, then boot, title, map and a level with no crash. The old code was not run the same way for comparison.
- **Scope:** Unconfirmed (cause not reproduced; NSMBW-specific menu).

## 2026-12-12 - Experimental USA rev 2 build reported itself as revision 1

- **Symptom:** none observed; found reading PR ral1009/NSMBWiicompiled#28-#33 before merging.
- **Root cause:** `SeedLowMemDefaults` (`runtime/src/product/nsmbw_product.cpp`) writes the disc ID's maker / disc / version word at 0x80000004. Its version-chain gave P2 and J2 revision 2 but left E2 at 1.
- **Fix:** E2 now gets `0x30310002` through `NSMBW_BY_REVISION`.
- **Verified:** P1 build unchanged in behaviour (same run as above). Not built or run for E2: the developer has no USA rev 2 disc.
- **Scope:** Unconfirmed (no E2 run; NSMBW-specific constant).

## 2026-12-17 - Level timer and death counter misplaced at 21:9 and after a mid-course switch

- **Symptom:** developer report: the HUD overlay was "completely broken in ultrawide", and broke when a switch was turned off and back on.
- **Root cause:** two separate faults in `nsmbw_level_timer.cpp` / `nsmbw_death_counter.cpp`. (1) Both drew on the default `nsmbw_menu_draw::Canvas`, always the centred 16:9 area, at fixed x positions measured at 16:9 (±273 units). At 21:9 the game's HUD follows the picture's edges (`N_proportionL_00` / `_R_00`), so ours stayed in the middle. (2) They chose their rows from the current F10 switches, but the HUD layout only changes at the next course load (the file is read when the STAGE scene is created). After a mid-course change the two disagreed, e.g. the timer turned on with the clock removed was drawn in the clock's place, where that course's layout had put the score.
- **Fix:** the overlay draws on a canvas the shape of the running picture (`nsmbw_hud_slots::HudCanvas`, the options menu's rule) and measures x from its edges (`kRightInset`, `kLivesIconInset`). Rows come from the layout actually served (`NsmbwHudServedMask`, nsmbw_layout_patch.cpp; superseded 2026-12-18: the HUD changes live and the rows read `NsmbwHudAppliedMask`, nsmbw_hud_live.cpp). The timer stacks top-right, in the clock's place only when that layout left it, otherwise under the game's row. The death counter stacks top-left (lives row per player when that layout kept it, otherwise under the coins / Star Coins). Verified at 21:9: `uwA` (normal HUD), `uwB` (mask 0x63), `uwToggle_before/after` (timer switched on mid-course: on the row under the score). 16:9 unchanged (`ar169`).
- **Scope:** NSMBW-specific (our overlay).
- **Later the same day (4:3):** the game's 4:3 mode draws its HUD 1.133x larger from the picture's top corners (measured from `ar169` / `ar43`: three rows agree to 0.2%, edges unchanged); `nsmbw_hud_slots::Scale()` applies that to our rows, sizes and left insets. Verified `ar43b`, `ar43c`. The factor is measured, not derived from the game's code: **Unconfirmed** why it is 1.133. 4:3 mode in a 16:9 window not tested.

## 2026-12-19 - Lives count shown under the death counter with Infinite lives

- **Symptom:** developer report: with Infinite lives on, turning the death counter on brought the game's lives count back, with our per-player deaths drawn over it.
- **Root cause:** `nsmbw_hud_live.cpp` made the lives pane (`N_areaZanki_00`) visible whenever the death counter used the lives row (`kLivesRowUsed`). Using the row only needs its space kept free, which the row offsets already do; the pane itself should stay hidden.
- **Fix:** the lives pane is hidden whenever Infinite lives is on; `kLivesRowUsed` now only stops the coins and Star Coins moving up into the row. Verified `liveDeaths_after` (death counter switched on mid-course, mask 0x01 -> 0x41): badge and "0" only, no Mario x99.
- **Scope:** NSMBW-specific (our HUD switches).

## 2026-12-19 - World map showed no follower for a player playing Mario when player 1 was not Mario

- **Symptom:** developer report: Add/Drop Players on the world map did not update the character models. Reproduced: player 1 Yellow Toad and player 2 Mario on the map showed Yellow Toad alone (shots `mpm9_t93`); player 2's Mario walked invisibly and its course-in voice was missing.
- **Root cause:** the map builds three followers (WM_SUBPLAYER, params 1-3, spawned by 0x80902BD0), one per *character*, not per player: 0x808EB7D0 takes the model from the REL table 0x8093CDF0 = {0,1,3,2}, so Luigi, Yellow Toad and Blue Toad, and shows the ones whose character is in play. Mario never had a follower because the original game always had Mario as player 1. Logged: followers `p1 m1, p2 m3, p3 m2` with player 2 as Mario. (A change among Luigi / the Toads was already handled by the game in place: Blue Toad -> Luigi updated without a reload, shot `mpm8_t90`.)
- **Fix:** `nsmbw_p1_character.cpp` rewrites 0x8093CDF0 with the same Mario <-> player-1 swap already applied to the three start tables (`ApplyTables`), so the followers are always the three characters other than player 1's. A player-1 change on the map already reloads the map, which rebuilds them. Verified: same script, followers `p1 m1, p2 m0, p3 m2`, Mario shown behind Yellow Toad (`mpm10_t90`, `fin1_t90`), and entering a level played both course-in voices (Yellow Toad's and Mario's, each ~67 frames).
- **Scope:** NSMBW-specific (comes from our player-1 character feature; the class "a table that assumes player 1 is Mario" is the same as the 2026-11-15 start tables).

## 2026-12-19 - Free Mode / Coin Battle: a Mario figure stood behind player 1's chosen character

- **Symptom:** developer report: choosing player 1's character in Free Mode / Coin Battle was broken. Reproduced: on the "2 Players" screen, player 1 picked Luigi and a Mario figure stayed behind Luigi (`fm5_t62`, `fm5_t78`).
- **Root cause:** the Add/Drop screen's setup (0x807A0DB0) runs the inlined reset 0x800BB180 when `dInfo_c::mGameFlag` bit 0x10 is set (Free Mode / Coin Battle): player types back to {0,1,3,2} and `dInfo_c`+0x384 (player 1 joined) back to 3, after game setup's StartMember had written 0 for player 1's selector. So player 1's slot opened as joined (screen state 3), its Mario figure was placed, and player 1's selector then ran on top of it. The world map already had an EDIT that opens player 1's slot as not joined; it was limited to the map.
- **Fix:** that EDIT in the 0x807A0DB0 copy now applies whenever player 1 chooses (`OnePlayerSelect`: game setup or the map). Verified: the screen opens with slot states `0 0 0 0` (was `3 0 0 0`), Luigi stands alone (`fm8_t31`, `fin2_t31`), and the course played as Luigi + Yellow Toad in Free Mode (`fm7_t42`) and Coin Battle (`cb3_t36`).
- **Scope:** NSMBW-specific (our player-1 selector).

## 2026-12-19 - No voice entering a course with player 1 as Luigi or a Toad (single player)

- **Symptom:** developer report: alone as Luigi or a Toad, no character voice when entering a course from the world map (Mario says his line).
- **Root cause:** the game's sound archive. The map plays the voice correctly for the character (`dWmSeManager_c` 0x801050E0 -> `SndObjctPly` 0x8019AAB0 on that character's object), but in `wii_mj2d_sound.brsar` the entries `SE_VOC_{LU,KO,KO2}_CS_COURSE_IN` and `_CS_COURSE_IN_HARD` have volume 0 (Mario's 124): the original game never had anyone but Mario alone on the map. Their `_CS_COURSE_IN_MULTI` entries are audible (64 / 84 / 64). Evidence: a temporary per-voice log in `ax_mix.cpp` showed Mario's course-in voice mixed (peak 26475) and nothing mixed for Luigi, although the game's request had started a sound.
- **Fix:** `projects/nsmbw/native/nsmbw_map_voice.cpp`, a structural copy of 0x801050E0: for a character other than Mario, VOICE_CS_COURSE_IN (5) and _HARD (7) are played as VOICE_CS_COURSE_IN_MULTI (6). Verified in the mixer: Luigi's voice mixed (peak 13355), Blue Toad's (peak 11242); `NSMBW_LOG_P1_CHARACTER=1` logs each substitution. Not checked by ear.
- **Scope:** NSMBW-specific (game data that assumes Mario is player 1). Same archive, also volume 0 for Luigi and both Toads: `PLAYER_DECIDE` (the Start Game voice our 0x807A1B60 copy plays for player 1's character), `GAME_OVER`; and `CLEAR_HELPED` for the Toads. Not changed.

## 2026-12-19 - Course list: the mouse's cursor lagged behind, page arrows not clickable

- **Symptom:** developer report: on the Free Mode / Coin Battle course list the cursor didn't keep up with the mouse, and the left / right page arrows weren't clickable.
- **Root cause:** the list had no jump, so the driver moved one card per d-pad step (7-19 frames each, up to 88 frames corner to corner). The arrows were not in the menu table. Two more found while fixing: the driver targeted cards without a course (their `N_courseInfo_00` stays shown; the game's own test is the card's panes at +584 / +588), and the page-turn press right after a jump was dropped by the menu's key-repeat state.
- **Fix:** jump EDITs in copies of 0x8079AF70 / 0x8079B1C0 (`nsmbw_mouse_course_list*.cpp`); `nsmbw_menu_mouse.cpp` computes the card index from the grid, skips cards the game won't select, and handles arrow clicks (jump to the row's end card, then press that way, resent until the page changes). Verified: corner to corner in 4 frames; four arrow clicks turned four pages.
- **Scope:** NSMBW-specific (this menu's code and layout).

## 2026-12-19 - Options menu and HUD overlay art ignored a mid-game HD textures switch

- **Symptom:** found by reading the code (developer question, does our UI change with HD textures off?): switching HD textures in F10 changed the game's textures at once, but the options menu's frames, cursor and fonts, the level timer's clock icon and the HUD-style digits kept the version first drawn until a restart.
- **Root cause:** `nsmbw_menu_art.cpp`'s `Tinted` cached each texture by image and tint only, and `HdVersion` cached the pack lookup per image, so the HD-or-disc choice made at the first draw stayed for the session.
- **Fix:** `Tinted`'s cache key includes the current switch (`aurora_get_texture_replacements_enabled`), and the pack lookup is made only while it is on. Both versions stay cached. `NSMBW_LOG_MENU_ART=1` logs each texture built and its source; run `hdlive2` showed the clock 136x136 / font 256x4096 from the pack before the switch and 34x34 / 64x1024 from the disc after it, the menu rebuilt while still open.
- **Scope:** NSMBW-specific (our overlay art).

## 2026-12-19 - Regenerating the button glyphs deleted the options menu's style picker code

- **Symptom:** found while starting custom glyph packs: running `gen_button_glyphs.py` rewrote `runtime/src/product/nsmbw_button_glyphs.cpp` without `ChoiceCount` / `ChoiceLabel` / `ChoiceIndex` / `SetChoice` (35 lines), which `nsmbw_options_menu.cpp` calls, so the next build would have failed to link.
- **Root cause:** commit `31d39f4` added those functions to the generated `.cpp` directly instead of to its template `projects/nsmbw/tools/nsmbw_button_glyphs.cpp.in`, so the template was stale.
- **Fix:** the template was rebuilt from the current `.cpp` (arrays and table swapped back for `@ARRAYS@` / `@TABLE@`); regenerating then reproduced the `.cpp` with only line-ending differences (`git diff -w` empty) before any other change.
- **Scope:** NSMBW-specific (our code generator). The class is general: a generated file edited by hand loses the edit at the next regeneration.

## 2026-12-19 - USA build crashed on reaching the world map (missing_target 0x80105AB0)

- **Symptom:** a fresh USA (E1) translation and build crashed the first time the world map played a voice: `missing_target - guest address 0x80105ab0 was called but is not translated or registered (caller LR=0x8090a004)`. PAL ran normally.
- **Root cause:** the map-voice override (`nsmbw_map_voice.cpp`, a structural copy of 0x801050E0, added in `82ef4d5`) calls the map-voice-to-VOICE_e function 0x80105BC0 (USA 0x80105AB0) with `InvokeDirectCpu`. The translator doesn't read native code, and once 0x801050E0 is overridden nothing it translates calls 0x80105BC0 any more, so a fresh translation leaves it out. PAL only had it because `build/nsmbw` was last translated on 2026-11-06, before the override existed; a fresh PAL translation (e.g. the Linux build-from-disc) would have crashed the same way. The class is the one in CLAUDE.md ("only called from native C++ ... has to be added to function_map.txt").
- **Fix:** `projects/nsmbw/function_map.txt` seeds `80105BC0 func_80105BC0`; E1's function map, tables, translation and shards regenerated. A check of every `InvokeDirectCpu` / `InvokeIndirectCpu` target in `projects/nsmbw/native` against the translated functions now finds none missing for P1 or E1 (103 targets). Verified: the USA self-test reaches title, world map, 1-1 and back to the map with no crash, and the course HUD is found in 1-1; PAL reaches 1-1 with the new HUD (screenshot `p1smoke_t50`).
- **Scope:** NSMBW-specific (one missing seed); the class is general to structural-copy overrides.

## 2026-12-20 - Death counter: a gap between players' entries, tags in the wrong colours

- **Symptom:** developer screenshot (2 players, Infinite lives + Death counter, Yellow Toad and Luigi): a wide empty space between the two skull entries, and player 1's tag red although player 1 was Yellow Toad.
- **Root cause:** each entry was placed at one of the game's lives-row slots (`kLivesIconInset`, 73 units apart), which are spaced for the game's "head x 05" entries; a skull and one digit are ~30 units wide. The tag colour was indexed by player number, not by character (`daPyMng_c::mPlayerType`).
- **Fix:** `runtime/src/product/nsmbw_death_counter.cpp`: entries are packed left to right, each skull 12 units after the previous number (using the width `Canvas::Text` returns); the tag colour is looked up by `mPlayerType[player]` (0 Mario red, 1 Luigi green, 2 Blue Toad blue, 3 Yellow Toad yellow). Verified: `build_nsmbw\shots\dc2p_0.png` / `dc2p_zoom.png` (`portable_hud`, 2 players, player 1 set to Yellow Toad with `NSMBW_DEBUG_P1_CHARACTER=3`): yellow "1" tag, green "2" tag, second skull right after the first count.
- **Scope:** NSMBW-specific (our HUD overlay). Later entries shift right as a count gains a digit; checked with `NSMBW_DEBUG_DEATH_COUNTS=12,3` and `123,45` (`shots\death_counter_layouts*.png`), kept by the developer's choice over reserving two digits. Not seen: 3-4 players.

## 2026-12-20 - Death counter skull right of the coin column at 16:9

- **Symptom:** developer screenshot of a 16:9 test run (1-2): the skull sat about 9 px (9 units) right of the coin icon below it. At 21:9 (the developer's own screenshot earlier the same day) it lined up.
- **Root cause:** the skull's x was a fixed inset from the picture's left edge (`kLeftIconInset` + `kCoinIconDx` = 44 units), measured from a 21:9 screenshot on 2026-12-19. The game's HUD layout is 608 units across the whole picture at every aspect and its left group is squeezed horizontally for wider pictures, so the coin's inset differs by aspect: logged `P_coin_00` global x -268.46 at 16:9 and -270.26 at 21:9, which is 35.5 and 44.3 canvas units from the left edge.
- **Fix:** `nsmbw_hud_live.cpp` reads the coin icon's global matrix (`mGlbMtx` at pane +0x84) every frame (`NsmbwHudCoinIconX`); `nsmbw_hud_slots::CoinIconX` turns it into canvas units (x HalfWidthUnits / 304) and the death counter centres its skull on it. Verified: `shots\fix169_0.png`, `fix219_0.png` (zooms `skull_align.png`, `skull_align219.png`) and `nocoin169_0.png` with coins hidden: skull centred over the coin / Star Coin column in all three.
- **Scope:** NSMBW-specific (our HUD overlay). The class is general: a screen position measured at one aspect ratio is not a constant when the game's layout squeezes for others. The game's 4:3 mode still uses the old inset (its canvas is the 16:9 area); not re-checked. `NSMBW_LOG_HUD_PANES=1` logs the value used.

## 2026-12-20 - Our HUD additions stayed on screen through scene wipes

- **Symptom:** developer report: on scene changes the death counter, level timer and (new) map rows did not come in or go out with the game's own HUD.
- **Root cause:** they are drawn by ImGui after the game's frame, so the game's fader (`mFader_c::mFader`, 0x8042A720), drawn by the game, never covers them.
- **Fix:** `nsmbw_hud_slots::FaderVisibility` / `FaderFadingOut` (`nsmbw_level_timer.cpp`) read `mFaderBase_c::mStatus` (+4) and time the fade in VI ticks against `mFrameCount` (+10; `mCurrFrame` stays 0 for the wipes the game uses); `AlphaScope` fades what each element draws. Verified frame by frame: `shots\trmap_sheet.png`, `trout_sheet.png`, `trlvl_sheet.png`.
- **Scope:** General for any overlay drawn over the game (the class), the fader address NSMBW-specific. The timing is an approximation of the circle wipe, not its real progress.

## 2026-12-22 - Setup accepted discs the release can't play ("NSMBWCompiled-E2.dll is missing", GitHub issue 36)

- **Symptom:** 0.4.0 with a USA revision 2 disc: every start ends in "The game file ...NSMBWCompiled-E2.dll is missing. Re-extract the whole zip." The file was never in the zip, so re-extracting can't help.
- **Root cause:** the launcher's list of accepted discs (`runtime/include/nsmbw_disc_revision.h`) gained six experimental versions with PRs #28-#33, and `CheckDisc` accepted anything in the list. The release zip only has the P1 and E1 DLLs. 0.3.1 listed only those two and refused the rest with a clear message.
- **Fix:** Tacitts' pull request 39: `CheckDisc` (`runtime/src/product/nsmbw_launcher_setup.cpp`) accepts a version only when its DLL (fast or compat) is next to the exe, and lists only those as supported. With no game DLL at all it says to re-extract the zip. The Linux launcher already did this. (Our own fix of 2026-12-22 used the same rule and was dropped for the pull request.)
- **Verified:** portable folders with stub game DLLs and made-up disc headers. The 0.4.0 launcher accepts USA rev 2, PAL rev 2 and Japan rev 1 and ends in the "missing" error; the 0.4.1 launcher, given the same saved config, refuses each one and names the two supported discs. PAL and USA rev 1 start (every 0.4.1 test run). Not run: a real revision 2 disc, the setup window on screen.
- **Scope:** General (any launcher whose list of known versions is wider than what it ships).

## 2026-12-24 - CI fails at "dotnet restore" on every pull request (NU1903, YamlDotNet)

- **Symptom:** the "Translator (build + test)" check fails on PRs 39, 40 and 41 before anything is compiled. No PR touches the translator.
- **Root cause:** YamlDotNet 15.1.2 got a security advisory (GHSA-r5w3-c3gf-w53h). NuGet reports it as warning NU1903, and `Translator.Cli.csproj` treats warnings as errors. Reproduced locally with `dotnet restore --force --no-cache`.
- **Fix:** YamlDotNet 18.1.2, the first patched version. Verified: restore, build, 570/570 tests, and all 200 PAL shards regenerated byte-identical (only the paths in `shards.cmake` differ).
- **Scope:** General.

## 2026-12-24 - PR 40's pipeline cache: draws that vanish, and a first launch that never finishes compiling

- **Symptom:** none seen in play; both found by reading PR 40 before merging it.
- **Root cause:** (1) it deleted pipelines unused for 60 s once more than 640 were loaded, but `cached_pipeline_state` (`command_processor.cpp`) keeps a pipeline's reference and never asks for it again, so its draws would be skipped for the rest of the session (or abort with `skip_unready_pipelines` off). (2) It compiled 384 recipes first and the rest only if fewer than half of those were already cached. Closing the game in between left the rest uncompiled for good.
- **Fix:** both mechanisms removed (`aurora-main/lib/gfx/pipeline_cache.cpp`). PR 41 cuts the recipes from 1,954 to 582, so all are compiled at boot and stay loaded. Kept from PR 40: fewer compile threads, shader modules freed after the prewarm. Verified: killed 2.5 s into a first launch, the next start compiled all 585. (1) is fixed by construction (nothing erases a live pipeline); no long session was run.
- **Scope:** General.

## 2026-12-30 - A mod that lacks a screen file, or changes game code, crashed the game with no explanation (GitHub issue 42)

- **Symptom:** the game closed with nothing on screen, and the log ended in "Missing indirect jump target 0x0". RecompLauncher's report holds only the end of the log, so the mod named at its start was missed and the report was read as a crash of the plain game (issue 37).
- **Root cause:** the game does not check whether a layout was found in its archive. With a mod's archive that lacks it, the screen has no root pane, and the next virtual call jumps to address 0. The runtime knew the mods and the missing name but told nobody.
- **Fix:** it still stops (the game can't go on without the file), but now says why. `nsmbw_missing_file_note.cpp` (override of `ArcResourceAccessor::GetResource`, 0x802B6860) remembers the last file not found; `nsmbw_crash_summary.cpp` shows a window on every crash path (what went wrong, where, the enabled mods, what to try, a button to the log) and ends the log with the same facts. A file is blamed only when it was missed within the last second. Before the game starts, a mod with skipped code parts gets a warning, once per set of mods.
- **Verified:** 0.4.1 release builds in portable copies. A test mod whose `corseClear.arc` holds another screen gives the same crash type as issue 42 (jump to 0 while a course loads); the window names `corseClear_EngEU_00.brlyt` and the mod. Same with a broken title screen, an uncaught exception (PAL, USA) and a native fault (PAL compat). The summary is the last thing in the log. Healthy runs (PAL compat, USA, USA compat; title, map, 1-1) look up no missing file. The mod warning: Cancel quits, OK starts, and the next start doesn't ask again.
- **Scope:** General (window, summary); the 0x802B6860 binding is NSMBW-specific. That issue 42 itself was a missing `corseClear` layout stays likely, not proven: we don't have that mod.

## 2026-12-30 - Dolphin button-icon packs in `glyphs\` did nothing (GitHub issue 18)

- **Symptom:** a Dolphin texture pack with button icons, put in the `glyphs` folder, was not offered under Button prompts.
- **Root cause:** the loader read only `<control>.png` files directly in a pack's folder; Dolphin packs hold `tex1_<size>_<hash>_<format>.png` files several folders deep.
- **Fix:** `nsmbw_custom_glyphs.cpp` searches the folder for those names, and `nsmbw_button_glyphs.cpp.in` hands each to aurora as a patch over the whole texture. From the picture-font sheet only the button characters are copied, so an HD pack's map icons stay; `AuroraTexturePatch` got a source rectangle for that.
- **Verified:** the developer's Switch UI pack (28 files) on the PAL release: its A, Y, + and - icons show on the World 1 map. Not checked: the shake bubble, a course message, and the pack together with an HD pack.
- **Scope:** General (loader, source rectangle); the picture-font cells are NSMBW-specific.

## 2026-12-30 - A damaged game file crashed the game at every start, and looked like a bug (GitHub issue 47)

- **Symptom:** one player's 0.4.0 PAL game crashed while loading the title at every start, with half-overwritten registers: r1 = 0xFDA8FD98, r2 = 0x80438043.
- **Root cause:** a wrong bit in the player's `NSMBWCompiled-P1.dll`, on disk or as loaded into memory. Those values are the 4-byte store of 0x8043FDA8 landing 2 bytes too far. The store is the end of `func_8008E560`, `44 89 7E 04` (`mov [rsi+4], r15d`); with one bit flipped its last byte is `06`. The published 0.4.0 DLL with only that bit changed (file offset 0x34146CF) crashes at the same place with the same values; the untouched one reaches the title.
- **Fix:** the file can only be replaced by the player. `package_nsmbw.ps1` now writes `checksums.txt` (SHA-256 of every program file), and after a crash `nsmbw_file_check.cpp` compares the files with it. The crash window and the log then name the damaged file.
- **Verified:** 0.4.1 PAL release, two portable copies crashed on purpose: with one byte changed in the DLL the window and log name it, without that they show the normal text. Not checked: that the player's file really is damaged (their answer is pending). A bit that goes wrong only in memory is not found, since the check reads the file.
- **Scope:** General.

## 2026-12-30 - Blocks and some textures drew as hard squares at high resolution (GitHub issue 45)

- **Symptom:** without an HD pack, ? blocks, bricks and other textures look blocky at 4x.
- **Root cause:** those textures ask the GPU for "nearest" sampling (one texel per pixel, no blending). At 480 lines nobody sees it; at 4x each texel is a square of several pixels.
- **Fix:** F10 > Graphics > Game textures. *Original* is the old picture. *Smooth* samples every texture linearly (`gx.cpp`, `TextureBind::get_descriptor`). *Upscaled* also enlarges each texture 4x (2x above 512x512 texels) on the GPU as it loads, with a filter that blends along edges instead of across them (`texture_upscale.cpp`, our own). Textures the cache cannot keep, or whose memory changes every few frames, are left alone, or they would be enlarged again each time. HD-pack textures go first. Live, saved as `[video] texture_filter`.
- **Verified:** the same frame of 1-1 and of the World 1 map saved at 4x in each mode: blocks have hard squares in Original, none in Smooth, and clean curved edges in Upscaled. The filter can't add detail, so it does not replace an HD pack.
- **Scope:** General.

## 2026-12-30 - No anti-aliasing (GitHub issue 44)

- **Symptom:** stair-steps on the edges of 3D models at lower resolutions.
- **Root cause:** aurora can render with MSAA (several samples per pixel at polygon edges) but NSMBW never asked for it, and it stopped the game at the first copy or read of the depth buffer, which the game does.
- **Fix:** F10 > Graphics > Anti-aliasing (Off / 4x, after a restart; `[video] anti_aliasing`). A small pass turns the multisampled depth buffer into a normal one before those copies (`depth_resolve` in `texture_upscale.cpp`, used by `common.cpp` and `depth_peek.cpp`), and the prepared shaders are also built for 4 samples (`pipeline_cache.cpp`). 2x and 8x are not offered: WebGPU only guarantees 4.
- **Verified:** PAL, title, map and 1-1 at 4x: right picture, smooth outlines on the sign and the mushroom house. Edges inside a texture (blocks, sprites with cut-outs) are not polygon edges, so MSAA does not change them.
- **Scope:** General.

## 2026-12-30 - The mouse pointer stayed over the picture while playing (GitHub issue 43)

- **Symptom:** the pointer showed over the game for 5 s after any movement, also in a course.
- **Root cause:** it was hidden only by a timer, whatever the game was doing.
- **Fix:** in a course (not paused, F10 closed) it is hidden even while the mouse moves; elsewhere after 3 s, because the menus use the mouse (`settings_overlay.cpp` `UpdateCursorAutoHide`).
- **Verified:** PAL, with the mouse treated as always moving (`NSMBW_LOG_CURSOR=moving`): shown on the title and map, hidden when 1-1 starts, shown when F10 opens, hidden when it closes. Checked in the log, not by eye.
- **Scope:** General timer; the "in a course" test is NSMBW-specific.

## Open / unconfirmed items

Not fixed, or fixed by a guess. Listed so the scope split later does not miss them.

- HD pack text only in English (2026-11-29, developer report; left as is by the developer's call). The pack's text art matches the English fonts (`EU/EngEU/Font`). Each language has its own fonts with different glyph sheets: the message font is 8 sheets of 1024x32 in English, 18 of 32x512 in French and 282 of 32x32 in German, and the Mario font file differs per language. So no other language's text matches the pack, in the game's menus and in F10. Fixing it needs HD sheets per language in the pack. For F10 only, the English HD glyphs could be used for every letter English has.


- Compat exe (2026-11-14): never run on a pre-AVX2 CPU. The ~700 above-v2 instructions in the prebuilt Dawn/DXC DLLs are assumed to be CPU-dispatched, not proven (Intel SDE `-snb` would settle it). Speed on old hardware is unmeasured. Packaged since 2026-11-15 as compat DLLs for PAL and USA, chosen by the launcher.

- `crorc` computed as `~a | b` instead of `a | ~b` in `runtime/include/isa/ppc_isa_cr.h` (`PpcCrLogicalResident` case 6); fixed upstream in WiiCompiled #420, not ported. NSMBW's translated code does not call it (2026-11-18 grep), so nothing is known to be affected. docs/futureplans.md 7c.
- Render-scale cap at 4x in `ResetPersistentStateForCleanRun` may read config before it is loaded (2026-09-26 entry); untested with 8x saved.
- Blurred background pipes on the title screen show visible texel blocks at 4x (2026-09-26); not investigated.

- Sky above water darker than hardware after the `GXSetDither` binding (2026-09-23 entry); A/B switch `NSMBW_DITHER_LEGACY` in place, cause unconfirmed. Two suspects (0x8000A3D0, 0x802D32D0) stopped inlining the guest `GXSetDither` on 2026-11-05; the sky has not been re-checked since.
- Full re-translation (2026-11-06): `build/` replaced after static checks of the 359 functions it drops: one was still reachable and is now seeded (see the 2026-11-06 entry); 24 were in the old build but only called by overrides or by each other; 334 were not in the old build. Played by the developer on 2026-11-07, pause-menu Continue included, with no problems. Nothing yet fails the build when native code calls a guest address that is missing.
- `MKW_KNOWN_TYPED_NATIVE(0x8016EAB0u, GX__DrawDone_8016eab0)` in `native_cpu_calls.inc` is not guarded for NSMBW, where that address is `saveCurrentHeap`. A direct call there would run Mario Kart's GX code. No such call exists today: every caller inlines it (2026-11-06).
- Item boxes untextured (2026-09-23 report): cause found and fixed 2026-09-26 (native-readback blit clamp, only above 1x). World 2 map ground black: fixed 2026-09-27 (palette objects).
- (superseded) Regressions since `2688f2c` (developer, 2026-09-23): item boxes have no texture in every level incl. 1-1 (textured before), and the World 2 map draws with no ground - objects float over black (other worlds fine). Unconfirmed cause. First suspect: the strided-copy rule in `GXCopyTex` (`texCopyDstWidth > copied rectangle width`) also catches ordinary copies whose destination width is padded, shrinking the GPU copy so `copy_ref_matches_texobj` no longer matches the texture that samples it. Check with `NSMBW_LOG_TEXFMT` (NSMBW_TEXCOPY lines: dst vs src width) on the W2 map. Second suspect: the `GXSetDither` binding (`NSMBW_DITHER_LEGACY=1`).
- `NsmbwBootStub_00000060` — unknown low-memory routine, log-and-return.
- `func_801AF900` no-op (colour/curve table), `func_801AC980` / `func_801AD620` / `func_801AD9E0` abort stubs; second cause for their non-translation undiagnosed.
- `func_801A9CE0` decode bug worked around by override; not fixed in the translator.
- OSAlarm HLE unbound for NSMBW (`os_internal.h`).
- `EXIProbe` always "not found"; `nsmbw_disk_id_check_sync.cpp` skips 0x801D2D60's own bookkeeping.
- Strap screen never auto-advances without input (decomp's 1200-frame `mAutoAdvanceTimer` path). Hidden since 2026-09-27: the boot screens are skipped (`nsmbw_skip_boot_screens.cpp`), and `NSMBW_SHOW_BOOT_SCREENS=1` brings them back for investigating it.
- NSMBW's save path has no `data/` (`/title/00010004/534d4e50/wiimj2d.sav`) although `NANDInit_HLE` writes `.../data` to the home-directory global at 0x80346D20; whether that address is NSMBW's real `NANDHomeDir` was not checked (2026-11-30). Moving the save would need a migration of every player's file.
- Game crashes at start from a folder whose path has a non-ASCII character (2026-12-09): `libc++abi: ... std::runtime_error: locale not supported`, right after the graphics device is set up, seen in a folder named `rl tést`; the same files run from an ASCII path. v0.3.1 does it too. Cause not found.
- aurora viewport offset 340 vs hardware 342.
- Leftover `[debug]` print for target 0x60 in `Program.cs` discovery loop.
- `*_diag.cpp` overrides whose areas are now stable (each removal needs the shard manifest regenerated).
- 180 FPS at 4x: fixed 2026-09-28 except 1-7 late frames per 2 s on the world map (EFB-probe downloads in the seal).
- aurora `command_processor.cpp` BP 0x65 (LOADTLUT1) uses the TMEM-address bits as a TLUT slot index; display-list palette loads would be dropped. Not hit by NSMBW so far (2026-09-27).
- First-run setup problems a tester hit (2026-09-27), not yet fixed:
  - (Fixed 2026-10-11) The DVD-root error and the Config.toml template said "Mario Kart Wii"; release builds also no longer need dvd_root typed by hand (disc picker).
  - (Fixed 2026-11-26 Windows, 2026-12-01 Linux by LeRatierBretonnien) A Config.toml TOML parse error made the runtime silently fall back to defaults. Both launchers now show the error and offer a reset.
  - (Not an NSMBW problem, 2026-11-26) The template's `nand_root` example is only in the Mario Kart branch of `EnsureConfigFile`, and is valid TOML as written there.
  - (Fixed 2026-09-29, `bb9c79b`) `ResetPersistentStateForCleanRun` reset the window/video keys to 640x480 windowed on every launch; now only for test runs (`NSMBW_AUTO_PRESS_SELFTEST` or `NSMBW_RESET_WINDOW=1`).
  - `PLAYING.txt` documents all four; each should be fixed in code before a release.
- (Resolved 2026-10-31) Multiplayer (2026-10-11, `7dc53c3`): two controllers tested by the developer.
- Glyph downscaling and keycap icons (2026-10-12, `812ad7d`): not re-checked on screen.
- Tilt direction: flipped after the developer found it reversed on a platform (2026-09-28); the flipped direction on screen is not yet re-confirmed.
- Seed pipeline cache coverage (2026-10-16): only W1-era scenes were collected; levels in later worlds still compile some pipelines on first visit. Merge caches from longer play sessions with `merge_pipeline_cache.py`.
- Full-target resolve snapshots (2026-10-25): cropped for sampled/converted copies; MKW's depth-of-field chain, which the upstream comment says needed them, is untested with the crop (`NSMBW_FULL_RESOLVE_SNAPSHOT=1` to compare).
- GPU timer resolve alignment (2026-10-26): why Dawn reported the unaligned offset despite `skip_validation` in one run (after an injected out-of-memory error) is unexplained.
- HD-pack preload (2026-11-07): a scene's list records only files that were not already in the replacement cache, so it depends on the order scenes were visited (1-1 recorded 6 files after the title had loaded the shared ones). The first world-map visit after the title is keyed by the title demo's world (0). A 36 ms frame on world-map entry remains; it is not pack loading and was not investigated.
- `vi.cpp` `WriteGuestStateLocked` writes Mario Kart Wii addresses into NSMBW memory every retrace (initialized flag 0x80386B38, TV format, render/XFB sizes, frame-buffer pointers) and gates the post-retrace callback on MKW's `sSystem` (0x80386F60). Harmless in practice so far (NSMBW registers no post-retrace callback), but they overwrite whatever NSMBW keeps there. Mapped per version on 2026-11-14 so USA behaves as PAL; not removed.
- USA (E1) build: plays title, map and levels (2026-11-15). French/Spanish map text and the F10 menu checked 2026-11-25 (language option). Not yet checked there: the extra pause/map buttons, full save, HD pack, BCA disc check, later worlds, 180 FPS.
- DLL split and launcher setup (2026-11-14): compat DLL, the CPU-too-old message boxes, a release build of the launcher, `package_nsmbw.ps1` and the setup window at other DPI settings not yet run.
- Animated tiles at 528p (2026-11-15): ? blocks and coins copied into the tileset atlas at the render scale can't show HD-pack art at native resolution (32x32 copy). By design; HD at any higher scale.
- Presenter creep on the world map (2026-11-15): the presenter's GPU wait climbs 0.02 -> ~1.8 ms and Present 0.2 -> ~3.8 ms over ~30 s, then stays until a scene change. Not the refresh mismatch (it ramps with Match display too), not textures/caches, GPU work, GPU clock or present mode. With fixed 180 FPS it makes groups late (11 one-period slides in 240 s); with Match display there were none. Cause unknown.
- Options menu (2026-10-29): the map window's final position, the lighter outlines, the prompts inside the window and the X / Z key migration are built but not yet seen on screen.
- HUD overlay in 4:3 mode (2026-12-17): the 1.133 scale (`nsmbw_hud_slots.h` kScale43) is measured from screenshots, not traced in the game's code; untested in a 16:9 window.
- Experimental versions E2, P2, J1, J2, K, W (2026-12-12, PRs #28-#33 by HodgkinsStudios): contributor-reported as fully playable on their integrated branch; none built or run by this project (no discs). Their address maps rest on the community map plus bounded `d_basesNP` BSS corrections and per-version audits; the IPC wrapper override is left out for J/K/W on audit evidence only.
- Player 1 character (2026-11-15): not yet seen - a file saved with a non-Mario player 1 started from the title, the custom-TPL Mario portrait in the selector, and USA with the selector overrides. The selector voices (0x80771090, 0x807A1B60) are checked by log only, not by ear. (The other players' map models: fixed 2026-12-19. Free Mode / Coin Battle character select: fixed 2026-12-19.)
- Voices that are volume 0 in the sound archive for Luigi and the Toads (2026-12-19): `GAME_OVER`, `CLEAR_HELPED` (Toads) not changed. `PLAYER_DECIDE` (game setup Start Game): the 0x807A1B60 copy now plays `SE_VOC_{LU,KO,KO2}_CS_DECIDE_JOIN` (882 / 953 / 1023; volume 124 / 127 / 127, same sound file 162) instead. Verified in the mixer (temporary per-voice log): player 1 Yellow Toad, Start Game -> `decide voice 1023`, a voice mixed at peak 30735 (Mario's 803: 22428), then the world map loaded (VoiceEndWait waited on it). Not heard by ear.
- Map Add/Drop (2026-12-19): while player 1's own card is open it counts as not joined, so another player can take player 1's current character (seen: player 2 confirmed Mario, then player 1's Mario confirm was refused until it moved). The same rule the game applies between players 2-4; left as is.
- USA crash after 267 s (GitHub issue 37, 0.4.0, 2026-12-22): not reproduced, object not identified. `missing_target 0x0`, LR 0x8016596C in E1 = PAL 0x80165AAC, `m3d::anmMatClr_c::child_c::create`. **What failed:** the colour-animation resource passed in was null (a name lookup in a loaded model file found nothing). `AnmObjMatClrRes::Construct` (E1 0x80243D20) loads it into r8 and returns null at once when it is 0; the log has r8=0, and CTR still holds the allocator set-up call (0x802B9A90), so no allocation was tried. Not a full heap (the earlier guess). **When:** while the world map was loading. The scene, 0x815E74FC, is the address of the WORLD_MAP scene in our own USA log (`nsmbw_usa9`), and the stack is its execute (0x80927750) -> `dScene_c::preExecute` -> `sPhase_c::callMethod`. **Not known:** which map object. The report cuts off frames 0-9, and matching frame sizes leaves several candidates, the player model (0x800D3470, `PB_`/`PH_star_color`) among them; the map scenery helper 0x800F1660 is ruled out (it checks for null). `commonPack`, `createPack` and `fBase_make` are native here and push no guest frame. The function names printed in a USA log are PAL names at USA addresses, so they are wrong. **2026-12-30:** the full log the reporter then attached is the issue 42 run (same registers), on the same PC. It has the Riivolution mod New Horizons v1.2.0 on, which changes game code we cannot apply (next entry). A mod model file without that animation would fail this way, but whether the mod was on in this run is not known.
- USA crash after 183 s with a mod (GitHub issue 42, 0.4.0, read 2026-12-30): not reproduced (we don't have the mod). `missing_jump_target 0x0` while a course loads: `N_marioClear_00` is looked up in the course-clear layout (E1 0x80779A80 -> `LytBase_c::NPaneRegister`, LR 0x800C8D98) and the layout has no root pane. The stack still holds the file name asked for, `corseClear_EngUS_00.brly..`; the US disc's own archive has it. The log says New Horizons v1.2.0 replaced 12 disc files by filename, and 6 of its 22 memory patches change game code and were skipped. Likely, not proven: the mod's `corseClear.arc` has no `EngUS_00` layout (one made for another region or language, or one its skipped code would have handled). Check by listing that archive. Ours to fix either way: warn before starting a mod whose code patches are skipped.
