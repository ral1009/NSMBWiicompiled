"""Original-disc W mapping audit. W is private research, not semantic certification."""
from pathlib import Path
import struct, hashlib
from audit_e2_code import require, section_at
from audit_k_code import MAP_BLOB, correspondences, validate_k_layout
from audit_reference_revisions import read_revision, fast_map
from k_address_map import build_overlay, replace_interval, clipped, ALIASES
from nsmbw_address_map import AddressMap
from map_function_map import Image, read_init_registers

W_SDA = (0x8043A780, 0x8043E120)
W_LAYOUT = (
    ('d_profileNP', 0x807684C0, 0x807685A0, 0x4F9C, 15000, (0x8076BD50, 0x8076BF57)),
    ('d_basesNP', 0x8076D680, 0x8076D770, 0x2280D0, 2335116, (0x80994E68, 0x809A780B)),
    ('d_enemiesNP', 0x809A8120, 0x809A8210, 0x16E850, 1546728, (0x80B16628, 0x80B21B07)),
    ('d_en_bossNP', 0x80B21E80, 0x80B21F70, 0x6D180, 463156, (0x80B8E738, 0x80B92FB3)),
)
K_BASES = (0x80994EF8, 0x809A789B)


def validate_w_layout(code, amap):
    dol = (code / 'main.dol').read_bytes()
    img = Image(); img.add_dol(dol)
    require(struct.unpack_from('>I', dol, 0xE0)[0] == 0x80004050 and read_init_registers(img) == W_SDA, 'W entry/SDA mismatch')
    mods, writes, sections = read_revision(code, fast_map(amap, 'W'))
    require(len(mods)==len(W_LAYOUT), 'W REL count mismatch')
    for m, expected in zip(mods,W_LAYOUT):
        b=m.sections[6]
        actual=(m.label,m.base,m.prolog,struct.unpack_from('>I',m.data,0x48)[0],m.resident_end-m.base,(b.address,b.address+b.size-1))
        require(b.file_offset is None and actual==expected, f'W REL geometry mismatch: {m.label}')
    return mods,writes,sections


def correct_w_child(raw, fixed_k, km, kw, wm, ww):
    require(raw._chain('W')==['W','K','P2','P1'], 'Unexpected W ancestry')
    lookup=fast_map(raw,'W','K')
    expected=(26,4633,2853,700)
    for i,(k,w) in enumerate(zip(km,wm)):
        kb,wb=k.sections[6],w.sections[6]
        bounds=(kb.address,kb.address+kb.size-1)
        delta=wb.address-kb.address
        _,bss,points,extra=correspondences(kw,ww,lookup,bounds)
        require(kb.size==wb.size and sum(bss.values())==expected[i], 'W BSS coverage mismatch')
        require(set(bss)<={'match','target-different'} and all(len(v)==1 and next(iter(v))==s+delta for s,v in points.items()), 'W BSS original operand mismatch')
        require(not any(wb.address<=ww[x][1]<wb.address+wb.size for x in extra), 'Extra W BSS references')
        require(len(set(next(iter(v)) for v in points.values()))==len(points), 'K->W BSS inverse ambiguity')
        print(f'K->W {k.label} BSS original evidence {dict(bss)}, delta {delta:+#x}')
    require(clipped(raw.ranges['W'],K_BASES)==[(K_BASES[0],0x809957DF,-0x90),(0x809957E0,K_BASES[1],-0x80)], 'Unexpected W raw bases ranges')
    child=replace_interval(raw.ranges['W'],K_BASES,[(K_BASES[0],K_BASES[1],-0x90)])
    return AddressMap(dict(fixed_k.parents),{**fixed_k.ranges,'W':child})


def verified_w_map(pal,p2,korean,asia,map_path):
    raw_bytes=Path(map_path).read_bytes()
    require(hashlib.sha1(f'blob {len(raw_bytes)}\0'.encode()+raw_bytes).hexdigest()==MAP_BLOB,'Pinned map blob mismatch')
    raw=AddressMap.load(map_path)
    pm,pw,_=read_revision(pal,fast_map(raw,'P1'))
    _,p2w,_=read_revision(p2,fast_map(raw.with_p2_bases_bss_correction(),'P2'))
    km,kw,_=validate_k_layout(korean,raw)
    wm,ww,ws=validate_w_layout(asia,raw)
    fixed=correct_w_child(raw,build_overlay(raw,pm,pw,p2w,km,kw),km,kw,wm,ww)
    # Flatten W only: the K overlay remains independently usable.
    fixed=AddressMap({**fixed.parents,'W':'P1'},{**fixed.ranges,'W':sorted(fixed.ranges_from_root('W'))})
    lookup=fast_map(fixed,'W')
    for m,w,expected in zip(pm,wm,(26,4583,2853,700)):
        b=m.sections[6]; wb=w.sections[6]; bounds=(b.address,b.address+b.size-1)
        _,counts,targets,extra=correspondences(pw,ww,lookup,bounds)
        require(counts=={'match':expected},'P1->W corrected BSS mismatch')
        for s,v in targets.items():
            require(len(v)==1 and lookup(s)==next(iter(v)),'W forward mismatch')
            require(fixed.convert(lookup(s),'W','P1')==(None if s in ALIASES or 0x80B8DA34<=s<=0x80B8DA43 else s),f'W inverse mismatch {s:08X} -> {lookup(s):08X}: {fixed.convert(lookup(s),"W","P1")}')
        require(sum(wb.address<=ww[x][1]<wb.address+wb.size for x in extra)==(50 if m.label=='d_basesNP' else 0),'W extra BSS evidence differs')
    print('W corrected BSS: 26 profile, 4583 bases, 2853 enemies, 700 boss; 50 extra bases sites retained.')
    from gen_version_tables import HOOK_TOKEN,FUNC_TOKEN
    native=Path(__file__).resolve().parents[1]/'native'; hooks=0
    for file in native.iterdir():
        if not file.is_file(): continue
        for pattern in (HOOK_TOKEN,FUNC_TOKEN):
            for match in pattern.finditer(file.read_text(errors='replace')):
                a=int(match[1],16)
                if a<0x80000000: continue
                mapped=lookup(a); sec=section_at(ws,mapped,4) if mapped is not None else None
                require(sec is not None and sec.executable and mapped%4==0,f'W invalid native hook {a:08X}')
                hooks+=1
    print(f'W {hooks} native hook locations structurally verified; semantic equivalence not certified')
    return fixed

if __name__=='__main__':
    import argparse
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('pal','p2','korean','asia','map_path'): p.add_argument(n,type=Path)
    a=p.parse_args(); verified_w_map(a.pal,a.p2,a.korean,a.asia,a.map_path)
