#!/usr/bin/env python3
"""Compare original local P1/E1/E2 RELs; reports metadata only, never game bytes.

Mapped site/target and relocation-kind agreement is evidence, not semantic proof.
Input directories contain main.dol and the four unpacked RELs.
"""
import argparse
from bisect import bisect_right
from collections import Counter
from pathlib import Path
import hashlib
import struct
from audit_e2_code import (read_rel, read_dol, audit_relocations, section_at,
                            relocated_bss_address, BASES_BSS_ANCHORS, require)
from map_function_map import REL_LOAD_P1, read_seed_entries
from nsmbw_address_map import AddressMap, BASES_BSS_P1, BASES_BSS_E1, BASES_BSS_E2


def fast_map(amap, version, root='P1'):
    if version == root:
        ranges = [(0, 0xffffffff, 0)]
    elif amap.parents[version] == root:
        ranges = sorted(amap.ranges[version])
    else:
        require(root == 'P1', 'unsupported intermediate root')
        ranges = sorted(amap.ranges_from_root(version))
    require(all(a[1] < b[0] for a,b in zip(ranges,ranges[1:])), "overlapping source address ranges")
    starts = [r[0] for r in ranges]
    def lookup(addr):
        i = bisect_right(starts, addr) - 1
        if i >= 0 and addr <= ranges[i][1]:
            return addr + ranges[i][2]
        return None
    return lookup


def read_revision(directory, lookup):
    dol_path = directory / 'main.dol'
    if not dol_path.is_file(): dol_path = directory / 'wiimj2d.dol'
    dol = dol_path.read_bytes()
    sections = read_dol(dol)
    modules = {}
    for name, base in REL_LOAD_P1.items():
        data = (directory / (name + '.rel')).read_bytes()
        m = read_rel(data, lookup(base), name)
        require(m.module_id not in modules and m.module_id != 0, 'invalid module ID')
        modules[m.module_id] = m
        sections.extend(s for s in m.sections if s.size)
    ordered = sorted(modules.values(), key=lambda m: m.base)
    for a, b in zip(ordered, ordered[1:]):
        require(a.resident_end <= b.base, 'overlapping REL images')
    writes = {}
    for m in ordered:
        counts = audit_relocations(m, modules, sections)
        print(f'{m.label}: base={m.base:08X} prolog={m.prolog:08X} resident={m.resident_end-m.base} relocations={sum(counts.values())}')
        for s in m.sections:
            if s.size:
                print(f'  {s.label} {s.address:08X}-{s.address+s.size-1:08X} size={s.size} file={s.file_offset} exec={s.executable}')
        # Independently enumerate the structurally validated streams; include all kinds.
        for target_id, start in m.imports:
            current, offset = None, 0
            for pos in range(start, len(m.data)-7, 8):
                delta, kind, symbol, addend = struct.unpack_from('>HBBI', m.data, pos)
                if kind == 203: break
                if kind == 202:
                    current, offset = m.sections[symbol], 0
                    continue
                offset += delta
                if kind == 201: continue
                site = current.address + offset
                target = ((addend if addend >= 0x80000000 else 0x80000000 + addend)
                          if target_id == 0 else modules[target_id].sections[symbol].address + addend)
                require(site not in writes, f'duplicate relocation site {site:08X}')
                writes[site] = (kind, target)
    for s in read_dol(dol):
        print(f'{s.label} {s.address:08X}-{s.address+s.size-1:08X} size={s.size} file={s.file_offset} exec={s.executable}')
    for file in sorted(directory.glob('*')):
        if file.suffix in ('.dol', '.rel'):
            print(f'SHA256 {hashlib.sha256(file.read_bytes()).hexdigest()} {file.name}')
    return ordered, writes, sections


def compare(p1, other, lookup, bounds, source_label='P1'):
    counts, bss_counts, offsets = Counter(), Counter(), Counter()
    examples, other_examples = [], []
    matched_sites = set()
    for site, (kind, target) in p1.items():
        mapped_site, mapped_target = lookup(site), lookup(target)
        actual = other.get(mapped_site)
        if mapped_site is None: result = 'site-unmapped'
        elif actual is None: result = 'site-absent'
        elif actual[0] != kind: result = 'kind-different'
        elif mapped_target is None: result = 'target-unmapped'
        elif mapped_target != actual[1]: result = 'target-different'
        else: result = 'match'
        counts[result] += 1
        if actual is not None:
            matched_sites.add(mapped_site)
        if result != 'match' and len(other_examples) < 30:
            other_examples.append((result, site, kind, target, mapped_site, mapped_target, actual))
        if bounds[0] <= target <= bounds[1]:
            bss_counts[result] += 1
            if result == 'target-different':
                offsets[actual[1] - mapped_target] += 1
                if len(examples) < 30:
                    examples.append((site, target, mapped_site, mapped_target, actual[1]))
    print(f'all {source_label} relocations:', dict(counts))
    for status, site, kind, target, mapped_site, mapped_target, actual in other_examples:
        fmt = lambda a: f'{a:08X}' if a is not None else 'unmapped'
        print(f'  {status}: {source_label} {site:08X} kind={kind} target={target:08X}; mapped {fmt(mapped_site)} target={fmt(mapped_target)}; actual={None if actual is None else (actual[0],fmt(actual[1]))}')
    unmatched = set(other) - matched_sites
    print(f'Other revision relocation sites without a mapped {source_label} counterpart: {len(unmatched)}')
    for site in sorted(unmatched)[:30]:
        kind, target = other[site]
        print(f'  extra site {site:08X} kind={kind} target={target:08X}')
    print(f'{source_label} d_basesNP BSS target relocations:', dict(bss_counts))
    print('BSS target disagreement deltas:', dict(offsets))
    for row in examples: print('BSS mismatch:', ' '.join(f'{a:08X}' for a in row))
    mapped_bss = (lookup(bounds[0]), lookup(bounds[1]))
    reverse_bss_extra = [site for site in unmatched if mapped_bss[0] <= other[site][1] <= mapped_bss[1]]
    print(f"Other revision BSS-target relocations without {source_label} counterpart: {len(reverse_bss_extra)}")
    require(not reverse_bss_extra, "unmatched BSS-target relocation in reference revision")
    return counts, bss_counts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('code_root', type=Path)
    parser.add_argument('address_map', type=Path)
    parser.add_argument('--function-map', type=Path, default=Path(__file__).resolve().parents[1] / 'function_map.txt')
    args = parser.parse_args()
    amap = AddressMap.load(args.address_map).with_e2_bases_bss_correction()
    revisions = {}
    for version, bounds in zip(('P1','E1','E2'), (BASES_BSS_P1, BASES_BSS_E1, BASES_BSS_E2)):
        print('\nREVISION', version)
        modules, writes, sections = read_revision(args.code_root / version, fast_map(amap, version))
        bases = next(m for m in modules if m.label == 'd_basesNP')
        bss = bases.sections[6]
        require(bss.file_offset is None and (bss.address,bss.address+bss.size-1)==bounds, f'{version} BSS bounds disagree')
        revisions[version] = (bases, writes, sections, modules)
    print('\nP1/E1 and P1/E2 relocation comparison')
    for version in ('E1','E2'):
        print(version)
        _, bss_counts = compare(revisions['P1'][1], revisions[version][1], fast_map(amap, version), BASES_BSS_P1)
        require(bss_counts and set(bss_counts) == {'match'}, f'{version} BSS relocation comparison failed')
    print('E1 -> E2 direct comparison')
    _, bss_counts = compare(revisions['E1'][1], revisions['E2'][1], fast_map(amap, 'E2', 'E1'), BASES_BSS_E1, 'E1')
    require(bss_counts and set(bss_counts) == {'match'}, 'E1 -> E2 BSS relocation comparison failed')
    print('\n13 native BSS anchors, original relocation operands')
    for p1, hi, lo, reg, op in BASES_BSS_ANCHORS:
        row = []
        for version in ('P1','E1','E2'):
            bases, writes, _, _ = revisions[version]
            high, low = [amap.convert(a, 'E2', version) for a in (hi,lo)]
            require(high is not None and low is not None, 'anchor site unmapped')
            actual = relocated_bss_address(bases, writes, high, low, reg, op)
            require(actual == amap.convert(p1,'P1',version), f'{version} anchor {p1:08X} disagrees')
            row.append(f'{version}={actual:08X}')
        print(f'{p1:08X}: ' + ' '.join(row))
    print('13/13 anchors matched in every revision')
    print('\nE2 absent/unmapped candidate seed classification')
    seed_counts = Counter()
    for addr, parts in read_seed_entries(args.function_map, 'E2'):
        target = amap.convert(addr, 'P1', 'E2')
        if target is not None and section_at(revisions['E2'][2], target, 4) is not None:
            continue
        locations = []
        for v in ('P1','E1','E2'):
            mapped = amap.convert(addr, 'P1', v)
            if mapped is None:
                locations.append('unmapped')
                continue
            sec = section_at(revisions[v][2], mapped, 4)
            if sec is not None:
                locations.append(sec.label)
                continue
            header = next((m for m in revisions[v][3] if m.base <= mapped < min(s.address for s in m.sections if s.file_offset is not None)), None)
            locations.append(header.label + ':header' if header else 'absent')
        category = 'all-three REL headers' if all(x.endswith(':header') for x in locations) else 'unmapped E2' if target is None else 'other absent'
        seed_counts[category] += 1
        print(f'{addr:08X} {" ".join(parts[1:])}: {category}; P1/E1/E2={locations}')
    print('Seed classification:', dict(seed_counts))

if __name__ == '__main__':
    main()
