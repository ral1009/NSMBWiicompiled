#!/usr/bin/env python3
"""Original Japanese revision 1 REL, constructor and native anchor audit."""
import argparse
from pathlib import Path
from nsmbw_address_map import AddressMap, BASES_BSS_J1

J1_LAYOUT = (
    ('d_profileNP', 0x807684C0, 0x807685A0, 0x4F84, 14992),
    ('d_basesNP', 0x8076D680, 0x8076D770, 0x222A80, 2311716),
    ('d_enemiesNP', 0x809A25A0, 0x809A2690, 0x16E780, 1546520),
    ('d_en_bossNP', 0x80B1C220, 0x80B1C310, 0x6D170, 463140),
)

def audit_j1_reference(pal, japan, amap):
    from audit_regional_code import audit_regional_reference
    corrected = amap.with_j1_bases_bss_correction()
    audit_regional_reference(pal, japan, corrected, 'J1', J1_LAYOUT, BASES_BSS_J1)
    return corrected

if __name__ == '__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('pal',type=Path); p.add_argument('japan',type=Path); p.add_argument('map',type=Path)
    a=p.parse_args(); audit_j1_reference(a.pal,a.japan,AddressMap.load(a.map))


def audit_j1_runtime(pal, japan, corrected, native, seeds):
    """Check original operands used by the shared native implementation.

    Matching static references are not proof of dynamic reachability or complete
    semantic equivalence. The IPC exclusion requires original zero-reference
    evidence and no function-map seed for the mapped floating-point code.
    """
    from collections import Counter
    from audit_e2_code import read_dol, require
    from audit_k_scene_profiles import audit as audit_scene
    from audit_k_gx_sda import SITES, P1_SLOT, sda2_lwz_target
    from audit_k_legacy_ipc import LEGACY_HOOK, LEGACY_SDA, original_references
    from audit_k_native_calls import PATTERN, branch_target
    from audit_reference_revisions import read_revision, fast_map
    from map_function_map import Image, read_init_registers
    lookup = fast_map(corrected, 'J1')
    audit_scene(japan/'main.dol', 'J1', corrected)
    _, pw, _ = read_revision(pal, fast_map(corrected, 'P1'))
    _, jw, _ = read_revision(japan, lookup)
    pd = (pal/'wiimj2d.dol').read_bytes(); jd = (japan/'main.dol').read_bytes()
    pi, ji = Image(), Image(); pi.add_dol(pd); ji.add_dol(jd)
    _, r2 = read_init_registers(ji)
    for site in SITES:
        require(sda2_lwz_target(ji.word(lookup(site)), r2) == lookup(P1_SLOT), 'J1 GX SDA mismatch')
    require(ji.word(lookup(P1_SLOT)) == lookup(0x8038FF00), 'J1 GX initialized pointer mismatch')
    print('J1 GX: 3 original SDA2 loads and initialized pointer verified')
    legacy = lookup(LEGACY_HOOK)
    require(legacy is not None and lookup(LEGACY_SDA) is None, 'J1 legacy IPC mapping differs')
    require(all(pi.word(LEGACY_HOOK+off) == ji.word(legacy+off) for off in range(-16,24,4) if off != 4), 'J1 legacy IPC context differs')
    require(original_references(jd, legacy, read_dol(jd)) == (0,0), 'J1 legacy IPC has original DOL references')
    require(not any(target == legacy for _,target in jw.values()), 'J1 legacy IPC has REL reference')
    require(not any(int(line.split()[0],16) == legacy for line in seeds.read_text().splitlines() if line.strip()), 'J1 legacy IPC is a function seed')
    print('J1 legacy IPC: zero original immediate branches, aligned pointers, REL relocation targets or seeds; static evidence only')
    counts = Counter()
    for file in sorted(native.glob('*.cpp')):
        for match in PATTERN.finditer(file.read_text()):
            site, wanted = int(match[1],16)-4, int(match[2],16)
            if branch_target(site,pw,pi) != wanted:
                counts['not_original_direct_call'] += 1
                continue
            actual = branch_target(lookup(site),jw,ji) if lookup(site) is not None else None
            if actual is not None and actual == lookup(wanted): counts['exact'] += 1
            else:
                counts['mismatch_or_missing'] += 1
                print(f'J1 copied call mismatch {file.name}: {site:08X}->{wanted:08X}')
    print('J1 copied native call evidence:', dict(counts))
    require(counts['exact'] > 0 and not counts['mismatch_or_missing'], 'J1 copied native call target mismatch')
