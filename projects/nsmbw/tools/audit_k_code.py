#!/usr/bin/env python3
"""Korean original-disc evidence, deliberately not a runtime mapping approval.

Compare independently unpacked P1, P2 and K code. Report exact observed
correspondences, including Korean-only references; do not fill unobserved gaps.
"""
import argparse
from collections import Counter, defaultdict
import hashlib
from pathlib import Path
import struct
from audit_e2_code import BASES_BSS_ANCHORS, relocated_bss_address, require, section_at
from audit_reference_revisions import fast_map, read_revision
from gen_version_tables import HOOK_TOKEN, FUNC_TOKEN
from map_function_map import Image, read_init_registers
from nsmbw_address_map import AddressMap, BASES_BSS_P1, BASES_BSS_P2

MAP_BLOB = 'e93c976f9d99ee213f64d2f271aa28d7579fccac'
K_SDA = (0x8043C380, 0x8043FD20)
K_LAYOUT = (
    ('d_profileNP', 0x807684C0, 0x807685A0, 0x4F9C, 15000, (0x8076BD50, 0x8076BF57)),
    ('d_basesNP', 0x8076D680, 0x8076D770, 0x228160, 2335260, (0x80994EF8, 0x809A789B)),
    ('d_enemiesNP', 0x809A81A0, 0x809A8290, 0x16E850, 1546728, (0x80B166A8, 0x80B21B87)),
    ('d_en_bossNP', 0x80B21F00, 0x80B21FF0, 0x6D180, 463156, (0x80B8E7B8, 0x80B93033)),
)


def correspondences(source, dest, lookup, bounds):
    counts, bss, seen = Counter(), Counter(), set()
    targets = defaultdict(Counter)
    for site, (kind, target) in source.items():
        mapped_site, mapped_target = lookup(site), lookup(target)
        actual = dest.get(mapped_site)
        if actual is not None:
            seen.add(mapped_site)
        status = ('site-unmapped' if mapped_site is None else 'site-absent' if actual is None
                  else 'kind-different' if actual[0] != kind else 'target-unmapped' if mapped_target is None
                  else 'target-different' if actual[1] != mapped_target else 'match')
        counts[status] += 1
        if bounds[0] <= target <= bounds[1]:
            bss[status] += 1
            if actual is not None and actual[0] == kind:
                targets[target][actual[1]] += 1
    return counts, bss, targets, set(dest) - seen


def exact_observed_targets(targets, bounds):
    """Return only one-to-one observed BSS target points, rejecting conflicts."""
    out = {}
    reverse = set()
    for source, candidates in sorted(targets.items()):
        require(len(candidates) == 1, f'Conflicting observed target {source:08X}')
        dest = next(iter(candidates))
        require(bounds[0] <= dest <= bounds[1], f'Target outside BSS: {dest:08X}')
        require(dest not in reverse, f'Ambiguous inverse BSS target {dest:08X}')
        out[source] = dest
        reverse.add(dest)
    return out


def validate_k_layout(code, amap):
    dol = (code / 'main.dol').read_bytes()
    img = Image(); img.add_dol(dol)
    require(struct.unpack_from('>I', dol, 0xE0)[0] == 0x80004050 and read_init_registers(img) == K_SDA,
            'K entry/SDA mismatch')
    mods, writes, sections = read_revision(code, fast_map(amap, 'K'))
    require(len(mods) == len(K_LAYOUT), 'K module count mismatch')
    for m, expected in zip(mods, K_LAYOUT):
        b = m.sections[6]
        actual = (m.label, m.base, m.prolog, struct.unpack_from('>I', m.data, 0x48)[0],
                  m.resident_end-m.base, (b.address, b.address+b.size-1))
        require(b.file_offset is None and actual == expected, f'K REL geometry mismatch: {m.label}')
    return mods, writes, sections


def audit(pal, p2, korean, map_path):
    raw = map_path.read_bytes()
    require(hashlib.sha1(f'blob {len(raw)}\0'.encode()+raw).hexdigest() == MAP_BLOB, 'Pinned map blob mismatch')
    amap = AddressMap.load(map_path)
    require(amap._chain('K') == ['K', 'P2', 'P1'], 'Unexpected K inheritance')
    _, pw, _ = read_revision(pal, fast_map(amap, 'P1'))
    _, p2w, _ = read_revision(p2, fast_map(amap.with_p2_bases_bss_correction(), 'P2'))
    km, kw, ks = validate_k_layout(korean, amap)
    lookup = fast_map(amap, 'K')
    k_bounds = K_LAYOUT[1][-1]
    for label, source, convert, bounds in [('P1', pw, lookup, BASES_BSS_P1),
            ('P2', p2w, fast_map(amap, 'K', 'P2'), BASES_BSS_P2)]:
        counts, bss, targets, extra = correspondences(source, kw, convert, bounds)
        print(label, 'raw relocation counts', dict(counts), 'BSS', dict(bss), 'extra sites', len(extra))
        print(label, 'extra K BSS sites', sum(k_bounds[0] <= kw[s][1] <= k_bounds[1] for s in extra))
        if label == 'P1':
            # Forward evidence can be unique while its inverse is ambiguous.
            # Keep this distinction visible; never approve a non-bijective map.
            observed = {}
            inverse = defaultdict(list)
            for source_point, candidates in sorted(targets.items()):
                require(len(candidates)==1, f'Conflicting forward target {source_point:08X}')
                dest_point = next(iter(candidates))
                require(k_bounds[0] <= dest_point <= k_bounds[1], 'Observed target outside K BSS')
                observed[source_point] = dest_point
                inverse[dest_point].append(source_point)
            for dest_point, sources in inverse.items():
                if len(sources)>1:
                    print(f'AMBIGUOUS inverse K BSS {dest_point:08X}: '+', '.join(f'{x:08X}' for x in sources))
            require(sum(bss.values()) == 4583 and len(observed) == 1364, 'Unexpected K BSS evidence coverage')
            print('P1 exact BSS points:', len(observed), 'raw wrong points:', sum(lookup(s)!=d for s,d in observed.items()))
            for s,d in observed.items():
                if lookup(s)!=d: print(f'Observed BSS correction {s:08X} -> {d:08X} (point only)')
    e2map = amap.with_e2_bases_bss_correction()
    anchors = 0
    for target, hi, lo, reg, op in BASES_BSS_ANCHORS:
        ph, pl = (e2map.convert(a, 'E2', 'P1') for a in (hi, lo))
        kh, kl = (lookup(a) for a in (ph, pl))
        actual = relocated_bss_address(km[1], kw, kh, kl, reg, op)
        require(observed.get(target) == actual, f'K native anchor disagrees with exact observation {target:08X}')
        anchors += 1
        print(f'K anchor {target:08X} -> {actual:08X}, raw map match={lookup(target)==actual}')
    native = Path(__file__).resolve().parents[1] / 'native'
    hooks = 0
    for path in native.iterdir():
        if not path.is_file(): continue
        for pattern in (HOOK_TOKEN, FUNC_TOKEN):
            for match in pattern.finditer(path.read_text(errors='replace')):
                addr = int(match[1], 16)
                if addr < 0x80000000: continue
                mapped = lookup(addr)
                sec = section_at(ks, mapped, 4) if mapped is not None else None
                require(sec is not None and sec.executable and mapped % 4 == 0, f'K invalid hook {addr:08X}')
                hooks += 1
    seeds, seed_counts = set(), Counter()
    for line in (native.parent/'function_map.txt').read_text().splitlines():
        if not line.strip(): continue
        source = int(line.split()[0],16)
        target = lookup(source)
        if target is None:
            seed_counts['unmapped'] += 1
            print(f'K unmapped seed {source:08X}')
            continue
        seeds.add(target)
        sec = section_at(ks,target,4)
        seed_counts['absent' if sec is None else 'executable' if sec.executable else 'data'] += 1
        if sec is None: print(f'K absent seed {source:08X} -> {target:08X}')
    print('K seed locations:', dict(seed_counts))
    for m in km: require(m.prolog in seeds, f'Missing K prolog seed {m.label}')
    dol = (korean/'main.dol').read_bytes()
    tables = [(next(s for s in ks if s.label=='DOL:9'), dol)] + [(m.sections[2],m.data) for m in km]
    missing, ctors = [], 0
    for sec, data in tables:
        for off in range(0, sec.size, 4):
            reloc = kw.get(sec.address+off)
            if reloc is not None: require(reloc[0] == 1, 'Unexpected constructor relocation kind')
            target = reloc[1] if reloc is not None else struct.unpack_from('>I', data, sec.file_offset+off)[0]
            if target in (0,0xffffffff): continue
            dest = section_at(ks,target,4)
            require(dest is not None and dest.executable and target%4==0, f'Invalid K constructor {target:08X}')
            ctors += 1
            if target not in seeds: missing.append(target)
    print(f'K structural evidence: {anchors} anchors checked against observed points, {hooks} executable hook occurrences, {ctors} constructor entries, 4 prologs')
    print('K missing constructor seeds:', ', '.join(f'{a:08X}' for a in missing))
    print('K audit is research only: no complete mapping, translation, native boot or gameplay certification.')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    for n in ('pal','p2','korean','map_path'): p.add_argument(n,type=Path)
    a = p.parse_args(); audit(a.pal,a.p2,a.korean,a.map_path)
