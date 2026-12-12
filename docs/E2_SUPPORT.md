# USA revision 2 (E2): local native builds

This contribution adds experimental `SMNE01` disc revision 2 support, without changing the default P1 build or the E1 region/revision constants. It does not enable public E2 release packaging. It requires the user's own disc, not a bundled game executable or generated translation.

## Linux

From the repository root on Ubuntu/Debian x86-64, run as your normal user:

```sh
bash build_nsmbw_linux.sh --isa v2 --no-launch /path/to/your-disc.wbfs
# On an AVX2/FMA-capable CPU, use --isa v3 or --isa both instead.
```

An ISO or extracted DATA directory can also be used. The helper checks the disc identity, pinned tools and address-map blob, audits E2, translates the DOL and all four RELs, and builds the existing runtime and launcher. `--use-installed-tools` skips apt/sudo; the documented offline cache and nodtool environment variables are optional. Run `bash build_nsmbw_linux.sh --help` for options. Omit `--no-launch` to launch after building. Never commit disc files, executable inputs, generated game code, saves, or native game libraries.

Candidate builds use separate `generated_nsmbw-E2-candidate` and `build-linux-nsmbw-E2-candidate-v2/v3` directories and an experimental marker. Release packaging refuses candidate directories. Do not remove the marker or bypass the gate. For the reference-based development path, use the existing `build_from_disc_linux.py --help` workflow with your own PAL reference and E2 disc.

## Mapping verification

The `d_basesNP` BSS mapping discrepancy is not a global REL shift: the E2 BSS section starts at `0x8098FF48`, rather than the `0x8098FF38` start in E1. Only the defined E1-to-E2 BSS interval is corrected. Source revision BSS extents were independently extracted from the original P1, E1 and E2 RELs. With the correction, all 4,583 corresponding P1 BSS relocation references match E1 and E2, including direct E1-to-E2 comparison; all 13 audited native BSS anchors match original relocation operands in all three revisions. Other relocation differences are not silently rewritten. The audit is reproducible with `projects/nsmbw/tools/audit_reference_revisions.py CODE_ROOT ADDRESS_MAP` where CODE_ROOT contains `P1`, `E1`, and `E2` subdirectories populated using `unpack_game_code.py` and ADDRESS_MAP is the pinned local map. Run `--help` for details. The E2 candidate audit is also run automatically by the build driver. The tests use synthetic fixtures and do not distribute original executable data.

## Testing and limits

This section describes the historical isolated E2 contribution, not the full integrated fork. The contributor reports full completion, all minigames, multiplayer, saves and reloads, correct audiovisual behavior and smooth gameplay for E2 on both Windows and Linux using the integrated development implementation. This is contributor-reported compatibility, not a new hardware run of this isolated patch or a quantitative performance benchmark.

Reference-mode native Linux x86-64-v2 compilation and software-rendered boot/title/initial menus/opening cutscene were verified in development. A fresh single-disc x86-64-v3 candidate root build also passed, followed by an isolated v3 rebuild with deferred performance changes excluded. Fresh tests: 570/570 translator, 12/12 isolated Linux core, 6/6 root helper fixture tests, and 23/23 production launcher fixture tests. Actual isolated software Vulkan gameplay: one-player confirmation, World 1 map, Start menu and cursor navigation, save confirmation and successful save, reload, World 1-1 entry, movement and jumping were visually confirmed. The original test save was preserved; the copied save was updated. These are local smoke results, not physical hardware performance numbers. The independent automated smoke tests did not cover full completion, multiplayer or Windows runtime; the separate contributor hardware report above covers those areas. The experimental gate remains enabled. Windows E2 recognition and local extraction support are included. A fresh isolated Windows build has not been independently reproduced here. Performance changes are excluded from that historical isolated contribution, and remain outside this contribution.
