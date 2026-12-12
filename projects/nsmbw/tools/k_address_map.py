"""Original-disc-evidenced K-only map overlay (translation research, not boot approval).

The P1->K community composition must be computed before the independently
corrected P2 map is applied. K's new objects introduce a genuine many-to-one
observed forward reference: retain both proven points, make inverse ambiguous,
and never infer unobserved bytes in the suspect interval.
"""
from collections import Counter
import hashlib
from pathlib import Path
from audit_e2_code import require
from audit_k_code import MAP_BLOB, K_LAYOUT, validate_k_layout, correspondences, exact_observed_targets
from audit_reference_revisions import fast_map, read_revision
from nsmbw_address_map import AddressMap, BASES_BSS_P1, BASES_BSS_P2

# Observed transition is after the last old-offset point and at or before
# the first new-offset point. The pinned map's next rule begins 809942F8.
SUSPECT = (0x809939A1, 0x809942F7)
ALIASES = {0x80993D20: 0x80999260, 0x80993D60: 0x80999260}
UNIFORM = (
    ((0x80B110D8, 0x80B1C5B7), (0x80B166A8, 0x80B21B87), 2853,
     [(0x80B110D8,0x80B1141F,0x55D0),(0x80B11420,0x80B1C5B7,0x55E0)]),
    ((0x80B891C8, 0x80B8DA43), (0x80B8E7B8, 0x80B93033), 700,
     [(0x80B891C8,0x80B89A8F,0x55F0),(0x80B89AA0,0x80B8DA43,0x55E0)]),
)


def replace_interval(ranges, bounds, replacement):
    """Only replace the given inclusive source interval; preserve all exterior gaps."""
    lo, hi = bounds
    result = []
    for a,b,d in ranges:
        if b < lo or a > hi: result.append((a,b,d)); continue
        if a < lo: result.append((a,lo-1,d))
        if b > hi: result.append((hi+1,b,d))
    require(all(lo <= a <= b <= hi for a,b,_ in replacement), 'replacement outside bounded interval')
    result.extend(replacement); result.sort()
    require(all(a[1]<b[0] for a,b in zip(result,result[1:])), 'overlapping K overlay source ranges')
    return result


def clipped(ranges, bounds):
    lo,hi = bounds
    return [(max(a,lo),min(b,hi),d) for a,b,d in ranges if a<=hi and b>=lo]


def observed_forward(targets, bounds):
    result = {}
    for s,candidates in targets.items():
        require(len(candidates)==1, f'K forward reference ambiguous: {s:08X}')
        d = next(iter(candidates)); require(bounds[0]<=d<=bounds[1], 'K target outside BSS')
        result[s]=d
    duplicate = {s:d for s,d in result.items() if list(result.values()).count(d)>1}
    require(duplicate==ALIASES, f'Unexpected K BSS inverse ambiguity: {duplicate}')
    return result


def build_overlay(amap, pmods, pw, p2w, km, kw):
    """Build only from independently parsed original relocation operands."""
    require(amap._chain('K')==['K','P2','P1'], 'Unexpected K map ancestry')
    raw = fast_map(amap,'K'); ranges = sorted(amap.ranges_from_root('K'))
    p2map = amap.with_p2_bases_bss_correction()
    _, bss, _, _ = correspondences(pw,p2w,fast_map(p2map,'P2'),BASES_BSS_P1)
    require(bss=={'match':4583}, 'P2 reference BSS evidence differs')
    _, bss, targets, _ = correspondences(pw,kw,raw,BASES_BSS_P1)
    require(bss=={'match':4485,'target-different':98}, 'Unexpected K bases BSS evidence')
    points = observed_forward(targets,K_LAYOUT[1][-1])
    require(len(points)==1364, 'Incomplete K observed BSS points')
    lo,hi = SUSPECT
    require(all(raw(s)==d for s,d in points.items() if not lo<=s<=hi), 'K mismatch outside suspect interval')
    require(clipped(ranges,SUSPECT)==[(lo,hi,0x4FE0)], 'Unexpected raw K suspect rule')
    ranges = replace_interval(ranges,SUSPECT,[(s,s,d-s) for s,d in points.items() if lo<=s<=hi])
    for i,(bounds,kbounds,expected_count,expected_raw) in enumerate(UNIFORM,2):
        pb,kb = pmods[i].sections[6],km[i].sections[6]
        require((pb.address,pb.address+pb.size-1)==bounds and (kb.address,kb.address+kb.size-1)==kbounds and pb.size==kb.size,'K BSS geometry differs')
        _,bss,targets,extra=correspondences(pw,kw,raw,bounds)
        actual=exact_observed_targets(targets,kbounds);delta=kbounds[0]-bounds[0]
        require(sum(bss.values())==expected_count and set(bss)<={'match','target-different'}, 'K uniform BSS evidence incomplete')
        require(all(d-s==delta for s,d in actual.items()),'K uniform BSS relocation disagreement')
        require(not any(kbounds[0]<=kw[x][1]<=kbounds[1] for x in extra),'K extra uniform BSS references')
        require(clipped(ranges,bounds)==expected_raw,'Unexpected raw K uniform BSS rules')
        ranges=replace_interval(ranges,bounds,[(bounds[0],bounds[1],delta)])
    fixed=AddressMap({**p2map.parents,'K':'P1'},{**p2map.ranges,'K':ranges})
    lookup=fast_map(fixed,'K')
    for bounds,expected in [(BASES_BSS_P1,4583),*( (b,n) for b,_,n,_ in UNIFORM )]:
        _, counts,_,_=correspondences(pw,kw,lookup,bounds)
        require(counts=={'match':expected}, 'K corrected BSS correspondence failed')
    for s,d in points.items():
        require(lookup(s)==d,'K point forward disagreement')
        require(fixed.convert(d,'K','P1')==(None if s in ALIASES else s),'K point reverse disagreement')
    print('K corrected BSS correspondence: 4583 bases, 2853 enemies, 700 boss; 50 K-only bases sites preserved; two forward aliases intentionally not invertible')
    return fixed


def verified_k_map(pal, p2, korean, map_path):
    raw=Path(map_path).read_bytes()
    require(hashlib.sha1(f'blob {len(raw)}\0'.encode()+raw).hexdigest()==MAP_BLOB,'Pinned map blob mismatch')
    amap=AddressMap.load(map_path)
    pm,pw,_=read_revision(pal,fast_map(amap,'P1'))
    _,p2w,_=read_revision(p2,fast_map(amap.with_p2_bases_bss_correction(),'P2'))
    km,kw,_=validate_k_layout(korean,amap)
    return build_overlay(amap,pm,pw,p2w,km,kw)
