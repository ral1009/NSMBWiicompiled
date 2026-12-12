# Regional build support

The source supports local native builds from the listed original disc revisions. Supply your own legally dumped disc; do not distribute disc images, generated game code, native game libraries or private saves. Experimental build and release-packaging safeguards remain in place.

| Target | Disc ID | Header revision | Prior independent development evidence |
| --- | --- | ---: | --- |
| P1 | SMNP01 | 1 | Existing upstream implementation |
| E1 | SMNE01 | 1 | Existing upstream implementation |
| E2 | SMNE01 | 2 | Native Linux boot, gameplay and save/reload |
| J2 | SMNJ01 | 2 | Native Linux gameplay, save/reload |
| P2 | SMNP01 | 2 | Native Linux gameplay and save creation/update |
| K | SMNK01 | 0 | Native Linux gameplay and save creation/update |
| W | SMNW01 | 0 | Native Linux gameplay, save/reload |
| J1 | SMNJ01 | 1 | Native Linux RVZ import, gameplay, save/reload and cache reuse |

The contributor reports 100% game completion, all minigames, multiplayer, working saves and reloads, correct audio/graphics and smooth gameplay for each listed revision on real Windows and Linux hardware using the integrated implementation. This is a contributor report, not independent verification of the individual contribution commits. Hardware specifications, exact tested build hashes and quantitative benchmark data have not been supplied. The independent development smoke tests used software rendering and muted/dummy audio.

For E2 see [USA revision 2](E2_SUPPORT.md). For other revisions run `python3 projects/nsmbw/tools/build_from_disc_linux.py --help` to see build options, reference-disc requirements and experimental gates. The address-map audits in `projects/nsmbw/tools/` operate on locally extracted game code and the community address map; synthetic regression tests do not require game data.

Korean and Taiwanese support uses the P1/P2/K/W mapping chain, bounded relocation-backed BSS corrections and region-specific runtime scene and GX addresses. No cross-region library or asset fallback is allowed.

RVZ input is accepted by the Linux build helper and regional driver through the pinned extractor. Existing Japanese revisions share the original save identity; back up saves before switching revisions.
