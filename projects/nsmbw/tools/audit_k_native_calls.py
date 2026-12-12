#!/usr/bin/env python3
"""Verify copied native direct call targets against original P1 and K operands.

Only a source LR/call pair matching an actual P1 linked branch is compared;
inserted calls are reported separately. This is structural call evidence, not
an audit of all instructions or proof of semantic equivalence.
"""
import argparse
from collections import Counter
from pathlib import Path
import re
from audit_e2_code import require
from audit_k_code import validate_k_layout
from audit_reference_revisions import read_revision, fast_map
from k_address_map import build_overlay
from map_function_map import Image
from nsmbw_address_map import AddressMap

PATTERN = re.compile(r'ctx->lr\s*=\s*NSMBW_VA\(0x([a-fA-F0-9]+)u?\);(?:(?!ctx->lr\s*=|InvokeDirectCpu).){0,1800}?InvokeDirectCpu<NSMBW_VA\(0x([a-fA-F0-9]+)u?\)>', re.S)


def branch_target(site, relocs, img):
    if site in relocs:
        kind, dest = relocs[site]
        return dest if kind == 10 else None
    word = img.word(site)
    if word is None or word >> 26 != 18 or not (word & 1):
        return None
    displacement = word & 0x03fffffc
    if displacement & 0x02000000:
        displacement -= 0x04000000
    return (displacement if word & 2 else site + displacement) & 0xffffffff


def audit(pal, p2, korean, map_path, native):
    import hashlib
    from audit_k_code import MAP_BLOB
    data = map_path.read_bytes()
    require(hashlib.sha1(f"blob {len(data)}\0".encode() + data).hexdigest() == MAP_BLOB, "Pinned map blob mismatch")
    raw = AddressMap.load(map_path)
    pm, pw, _ = read_revision(pal, fast_map(raw, 'P1'))
    km, kw, _ = validate_k_layout(korean, raw)
    _, p2w, _ = read_revision(p2, fast_map(raw.with_p2_bases_bss_correction(), 'P2'))
    lookup = fast_map(build_overlay(raw, pm, pw, p2w, km, kw), 'K')
    pi, ki = Image(), Image()
    pi.add_dol((pal / 'wiimj2d.dol').read_bytes())
    ki.add_dol((korean / 'main.dol').read_bytes())
    counts = Counter()
    for f in sorted(native.glob('*.cpp')):
        source = f.read_text()
        for match in PATTERN.finditer(source):
            site, wanted = int(match[1], 16) - 4, int(match[2], 16)
            if branch_target(site, pw, pi) != wanted:
                counts['not_original_direct_call'] += 1
                continue
            ksite = lookup(site)
            actual = branch_target(ksite, kw, ki) if ksite is not None else None
            mapped = lookup(wanted)
            if actual is not None and actual == mapped:
                counts['exact'] += 1
            else:
                counts['mismatch_or_missing'] += 1
                print(f"{f.name}:{source.count(chr(10), 0, match.start()) + 1}: P1 {site:08X}->{wanted:08X}, K site {ksite}, mapped {mapped}, original {actual}")
    print('Native copied direct call site evidence', dict(counts))
    require(counts['exact'] > 0 and not counts['mismatch_or_missing'], 'Unresolved original copied direct call differences')
    return counts


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('pal', 'p2', 'korean', 'map_path'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--native', type=Path, default=Path(__file__).resolve().parents[1] / 'native')
    args = parser.parse_args()
    audit(args.pal, args.p2, args.korean, args.map_path, args.native)
