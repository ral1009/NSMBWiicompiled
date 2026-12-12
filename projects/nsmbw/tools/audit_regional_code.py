"""Independent reference REL audit for individually verified candidate revisions."""
from pathlib import Path
import struct
from audit_e2_code import BASES_BSS_ANCHORS, relocated_bss_address, require, section_at
from audit_reference_revisions import fast_map, read_revision, compare
from nsmbw_address_map import BASES_BSS_P1
from map_function_map import Image, read_init_registers, SDA

def audit_regional_reference(pal, candidate, amap, version, layout, bounds):
    """Require exact BSS relocation correspondence, verified layout and 13 anchors."""
    dol = (candidate / 'main.dol').read_bytes()
    img = Image(); img.add_dol(dol)
    require(struct.unpack_from('>I', dol, 0xE0)[0] == 0x80004050 and read_init_registers(img) == SDA[version], f"{version} entry/SDA mismatch")
    pmods, pwrites, _ = read_revision(pal, fast_map(amap, 'P1'))
    candidate_modules, candidate_writes, sections = read_revision(candidate, fast_map(amap, version))
    for m, facts in zip(candidate_modules, layout):
        require((m.label,m.base,m.prolog,struct.unpack_from('>I',m.data,0x48)[0],m.resident_end-m.base)==facts, f"{version} REL geometry mismatch: "+m.label)
    pb = next(m for m in pmods if m.label=='d_basesNP')
    cb = next(m for m in candidate_modules if m.label=='d_basesNP')
    for m,expected_bounds in ((pb,BASES_BSS_P1),(cb,bounds)):
        b=m.sections[6]
        require(b.file_offset is None and (b.address,b.address+b.size-1)==expected_bounds,'BSS bounds mismatch')
    _, bss = compare(pwrites,candidate_writes,fast_map(amap,version),BASES_BSS_P1)
    require(bss == {'match':4583}, f"{version} BSS relocation correspondence failed")
    # The existing E2 anchor table supplies instruction sites, NOT candidate revision values.
    # Reverse those code sites to PAL and independently inspect both original RELs.
    e2map=amap.with_e2_bases_bss_correction()
    for target,hi,lo,reg,op in BASES_BSS_ANCHORS:
        ph,pl=(e2map.convert(a,'E2','P1') for a in (hi,lo))
        require(ph is not None and pl is not None,'unmapped PAL anchor site')
        jh,jl=(amap.convert(a,'P1',version) for a in (ph,pl))
        require(jh is not None and jl is not None,f"unmapped {version} anchor site")
        ptarget=relocated_bss_address(pb,pwrites,ph,pl,reg,op)
        jtarget=relocated_bss_address(cb,candidate_writes,jh,jl,reg,op)
        require(ptarget==target and jtarget==amap.convert(target,'P1',version),f"{version} native anchor mismatch")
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
                mapped = amap.convert(address,'P1',version)
                sec = section_at(sections,mapped,4) if mapped is not None else None
                require(sec is not None and sec.executable and mapped % 4 == 0,
                        f'{version} non-executable hook {address:08X} in {path.name}')
                count += 1
    # Check constructor targets from original relocated tables, not assumed addresses.
    seeds = {amap.convert(int(line.split()[0],16),'P1',version) for line in
             (native.parent / 'function_map.txt').read_text().splitlines() if line.strip()}
    start,end = (amap.convert(a,'P1',version) for a in (0x802EDCE0,0x802EDFC0))
    require(start is not None and end is not None and end > start,f"{version} ctor bounds")
    sec = section_at(sections,start,end-start)
    require(sec is not None and sec.file_offset is not None and not sec.executable,f"{version} DOL ctor table")
    tables = [('DOL',dol,start,end-start,sec.file_offset+start-sec.address)]
    for m in candidate_modules:
        require(m.prolog in seeds,f"{version} missing REL prolog seed: "+m.label)
        sec = m.sections[2]
        require(sec.file_offset is not None and not sec.executable,f"{version} REL ctor table: "+m.label)
        tables.append((m.label,m.data,sec.address,sec.size,sec.file_offset))
    ctors = 0
    for label,data,start,size,off in tables:
        require(size % 4 == 0,f"{version} ctor table size: "+label)
        for i in range(0,size,4):
            relocation = candidate_writes.get(start+i)
            if relocation is not None:
                require(relocation[0] == 1,'J2 ctor relocation kind: '+label)
                target = relocation[1]
            else:
                target = struct.unpack_from('>I',data,off+i)[0]
            if target in (0,0xffffffff): continue
            sec = section_at(sections,target,4)
            require(sec is not None and sec.executable and target % 4 == 0 and target in seeds,
                    f'{version} missing/invalid ctor seed {target:08X}: {label}')
            ctors += 1
    print(f'{version} audit: 4583/4583 BSS references, 13/13 anchors, {count} executable hook/call occurrences, {ctors} ctor seeds and 4 REL prologs; no semantic or gameplay certification')
