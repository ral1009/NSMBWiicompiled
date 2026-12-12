#!/usr/bin/env python3
"""Independent P1/J2 REL evidence; no executable data emitted."""
import argparse
from pathlib import Path
import struct
from audit_e2_code import BASES_BSS_ANCHORS, relocated_bss_address, require, section_at
from audit_reference_revisions import fast_map, read_revision, compare
from nsmbw_address_map import AddressMap, BASES_BSS_P1, BASES_BSS_J2
from map_function_map import Image, read_init_registers, SDA

J2_LAYOUT = (
    ('d_profileNP', 0x80768500, 0x807685E0, 0x4F84, 14992),
    ('d_basesNP', 0x8076D6C0, 0x8076D7B0, 0x222A50, 2311668),
    ('d_enemiesNP', 0x809A25C0, 0x809A26B0, 0x16E780, 1546520),
    ('d_en_bossNP', 0x80B1C240, 0x80B1C330, 0x6D170, 463140),
)

def audit_j2_reference(pal, japan, amap):
    """Require exact BSS relocation correspondence, verified layout and 13 anchors."""
    amap = amap.with_j2_bases_bss_correction()
    dol = (japan / 'main.dol').read_bytes()
    img = Image(); img.add_dol(dol)
    require(struct.unpack_from('>I', dol, 0xE0)[0] == 0x80004050 and read_init_registers(img) == SDA['J2'], 'J2 entry/SDA mismatch')
    pmods, pwrites, _ = read_revision(pal, fast_map(amap, 'P1'))
    jmods, jwrites, sections = read_revision(japan, fast_map(amap, 'J2'))
    for m, facts in zip(jmods, J2_LAYOUT):
        require((m.label,m.base,m.prolog,struct.unpack_from('>I',m.data,0x48)[0],m.resident_end-m.base)==facts, 'J2 REL geometry mismatch: '+m.label)
    pb = next(m for m in pmods if m.label=='d_basesNP')
    jb = next(m for m in jmods if m.label=='d_basesNP')
    for m,bounds in ((pb,BASES_BSS_P1),(jb,BASES_BSS_J2)):
        b=m.sections[6]
        require(b.file_offset is None and (b.address,b.address+b.size-1)==bounds,'BSS bounds mismatch')
    _, bss = compare(pwrites,jwrites,fast_map(amap,'J2'),BASES_BSS_P1)
    require(bss == {'match':4583}, 'J2 BSS relocation correspondence failed')
    # The existing E2 anchor table supplies instruction sites, NOT J2 values.
    # Reverse those code sites to PAL and independently inspect both original RELs.
    e2map=amap.with_e2_bases_bss_correction()
    for target,hi,lo,reg,op in BASES_BSS_ANCHORS:
        ph,pl=(e2map.convert(a,'E2','P1') for a in (hi,lo))
        require(ph is not None and pl is not None,'unmapped PAL anchor site')
        jh,jl=(amap.convert(a,'P1','J2') for a in (ph,pl))
        require(jh is not None and jl is not None,'unmapped J2 anchor site')
        ptarget=relocated_bss_address(pb,pwrites,ph,pl,reg,op)
        jtarget=relocated_bss_address(jb,jwrites,jh,jl,reg,op)
        require(ptarget==target and jtarget==amap.convert(target,'P1','J2'),'J2 native anchor mismatch')
        print(f'anchor {ptarget:08X} -> {jtarget:08X}')
    # Validate executable locations of every mapped project-specific hook/call.
    from gen_version_tables import HOOK_TOKEN, FUNC_TOKEN
    native = Path(__file__).resolve().parents[1] / 'native'
    count = 0
    for path in native.iterdir():
        if not path.is_file(): continue
        for pattern in (HOOK_TOKEN, FUNC_TOKEN):
            for match in pattern.finditer(path.read_text(errors='replace')):
                address = int(match[1], 16)
                if address < 0x80000000: continue
                mapped = amap.convert(address,'P1','J2')
                sec = section_at(sections,mapped,4) if mapped is not None else None
                require(sec is not None and sec.executable and mapped % 4 == 0,
                        f'J2 non-executable hook {address:08X} in {path.name}')
                count += 1
    # Check constructor targets from original relocated tables, not assumed addresses.
    seeds = {amap.convert(int(line.split()[0],16),'P1','J2') for line in
             (native.parent / 'function_map.txt').read_text().splitlines() if line.strip()}
    start,end = (amap.convert(a,'P1','J2') for a in (0x802EDCE0,0x802EDFC0))
    require(start is not None and end is not None and end > start,'J2 ctor bounds')
    sec = section_at(sections,start,end-start)
    require(sec is not None and sec.file_offset is not None and not sec.executable,'J2 DOL ctor table')
    tables = [('DOL',dol,start,end-start,sec.file_offset+start-sec.address)]
    for m in jmods:
        require(m.prolog in seeds,'J2 missing REL prolog seed: '+m.label)
        sec = m.sections[2]
        require(sec.file_offset is not None and not sec.executable,'J2 REL ctor table: '+m.label)
        tables.append((m.label,m.data,sec.address,sec.size,sec.file_offset))
    ctors = 0
    for label,data,start,size,off in tables:
        require(size % 4 == 0,'J2 ctor table size: '+label)
        for i in range(0,size,4):
            relocation = jwrites.get(start+i)
            if relocation is not None:
                require(relocation[0] == 1,'J2 ctor relocation kind: '+label)
                target = relocation[1]
            else:
                target = struct.unpack_from('>I',data,off+i)[0]
            if target in (0,0xffffffff): continue
            sec = section_at(sections,target,4)
            require(sec is not None and sec.executable and target % 4 == 0 and target in seeds,
                    f'J2 missing/invalid ctor seed {target:08X}: {label}')
            ctors += 1
    print(f'J2 audit: 4583/4583 BSS references, 13/13 anchors, {count} executable hook/call occurrences, {ctors} ctor seeds and 4 REL prologs; no semantic or gameplay certification')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('pal',type=Path); p.add_argument('japan',type=Path);p.add_argument('map',type=Path)
    a=p.parse_args();audit_j2_reference(a.pal,a.japan,AddressMap.load(a.map))
