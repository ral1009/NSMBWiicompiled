#!/usr/bin/env python3
"""Original-disc evidence for excluding only the legacy MKW IPCCltInit hook in K.

Reports counts and mapped addresses, not original instructions or assets. A
lack of static references is not proof of dynamic reachability or boot success.
"""
import argparse
import hashlib
from pathlib import Path
import struct

from audit_e2_code import read_dol, require
from audit_k_code import MAP_BLOB
from audit_reference_revisions import fast_map, read_revision
from nsmbw_address_map import AddressMap
from map_function_map import read_seed_entries

LEGACY_HOOK = 0x80193478
LEGACY_SDA = 0x8042F980 - 25620


def immediate_branch(word, site):
    opcode = word >> 26
    if opcode == 18:
        displacement = word & 0x03fffffc
        sign = 0x02000000
    elif opcode == 16:
        displacement = word & 0xfffc
        sign = 0x8000
    else:
        return None
    if displacement & sign:
        displacement -= sign * 2
    return ((0 if word & 2 else site) + displacement) & 0xffffffff


def original_references(dol, address, sections):
    branches = pointers = 0
    for sec in sections:
        if sec.file_offset is None:
            continue
        for off in range(0, sec.size - 3, 4):
            word = struct.unpack_from('>I', dol, sec.file_offset + off)[0]
            if sec.executable:
                branches += immediate_branch(word, sec.address + off) == address
            pointers += word == address
    return branches, pointers


def audit(pal, korean, map_path, pal_seeds, korean_seeds):
    raw = map_path.read_bytes()
    require(hashlib.sha1(f'blob {len(raw)}\0'.encode() + raw).hexdigest() == MAP_BLOB,
            'Pinned map blob mismatch')
    amap = AddressMap.load(map_path)
    mapped = amap.convert(LEGACY_HOOK, 'P1', 'K')
    require(mapped == 0x80193878, 'Unexpected K legacy IPC hook mapping')
    require(amap.convert(LEGACY_SDA, 'P1', 'K') is None, 'Legacy IPC SDA mapping changed; re-audit')
    contexts = []
    for version, directory, name, address, seed_path in (
        ('P1', pal, 'wiimj2d.dol', LEGACY_HOOK, pal_seeds),
        ('K', korean, 'main.dol', mapped, korean_seeds),
    ):
        dol = (directory / name).read_bytes()
        sections = read_dol(dol)
        sec = next(s for s in sections if s.executable and s.covers(address - 16, 40))
        off = sec.file_offset + address - sec.address
        words = struct.unpack_from('>10I', dol, off - 16)
        # Both hook sites are inside the same floating-point arithmetic sequence,
        # with a linked branch to a math helper, not at an SDK IPC function entry.
        require(all(words[i] >> 26 in (48, 50, 59, 63) for i in (0,1,2,3,4,6,7,8,9))
                and words[5] >> 26 == 18 and words[5] & 1,
                f'{version} legacy hook no longer matches floating-point context')
        contexts.append(words)
        branches, pointers = original_references(dol, address, sections)
        _, relocations, _ = read_revision(directory, fast_map(amap, version))
        rel_refs = sum(target == address for _, target in relocations.values())
        seeds = sum(seed == address for seed, _ in read_seed_entries(seed_path, version))
        print(f'{version}: legacy hook {address:08X}; DOL immediate branches={branches}, aligned DOL words={pointers}, REL relocation targets={rel_refs}, function seeds={seeds}')
        require(not (branches or pointers or rel_refs or seeds), f'{version} legacy hook gained static references; re-audit')
    require(all(a == b for i, (a,b) in enumerate(zip(*contexts)) if i != 5),
            'Legacy hook floating-point instruction contexts disagree')
    print('K legacy IPC exclusion evidence PASS (static references only; not runtime reachability proof)')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('pal', 'korean', 'map_path', 'pal_seeds', 'korean_seeds'):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    audit(args.pal, args.korean, args.map_path, args.pal_seeds, args.korean_seeds)
