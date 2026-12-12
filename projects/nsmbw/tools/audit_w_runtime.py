#!/usr/bin/env python3
"""Original W instruction evidence for private runtime; not a gameplay certification."""
import argparse
from collections import Counter
from pathlib import Path
from audit_e2_code import require, read_dol, section_at, u32, BASES_BSS_ANCHORS, relocated_bss_address
from audit_k_scene_profiles import OPERANDS, FIELDS, immediate, sda_target
from audit_k_gx_sda import SITES, P1_SLOT, sda2_lwz_target
from audit_k_legacy_ipc import LEGACY_HOOK, LEGACY_SDA, original_references
from audit_k_native_calls import PATTERN, branch_target
from audit_reference_revisions import fast_map, read_revision
from map_function_map import Image, read_init_registers
from nsmbw_address_map import AddressMap
from w_address_map import verified_w_map, validate_w_layout


def audit(pal,p2,korean,asia,map_path,native):
    raw=AddressMap.load(map_path)
    fixed=verified_w_map(pal,p2,korean,asia,map_path)
    lookup=fast_map(fixed,'W')
    _,pw,_=read_revision(pal,fast_map(raw,'P1'))
    wm,ww,ws=validate_w_layout(asia,fixed)
    pd=(pal/'wiimj2d.dol').read_bytes(); wd=(asia/'main.dol').read_bytes()
    pi,wi=Image(),Image(); pi.add_dol(pd); wi.add_dol(wd)
    r13,r2=read_init_registers(wi)
    for base,offset,opcode,_,regional in OPERANDS:
        require(immediate(wi.word(lookup(base)+offset),opcode)==regional,'W scene profile mismatch')
    for offset,opcode,field in FIELDS:
        require(sda_target(wi.word(lookup(0x800E1ED0)+offset),opcode,r13)==lookup(field),'W scene SDA mismatch')
    for site in SITES:
        require(sda2_lwz_target(wi.word(lookup(site)),r2)==lookup(P1_SLOT),'W GX SDA mismatch')
    require(wi.word(lookup(P1_SLOT))==lookup(0x8038FF00),'W GX initialized pointer mismatch')
    print('W scene: six original profile operands and nine SDA accesses; three GX slots verified')
    legacy=lookup(LEGACY_HOOK)
    require(legacy is not None and lookup(LEGACY_SDA) is None,'W legacy IPC mapping differs')
    require(all(pi.word(LEGACY_HOOK+off)==wi.word(legacy+off) for off in range(-16,24,4) if off!=4),'W legacy IPC context differs')
    require(original_references(wd,legacy,read_dol(wd))==(0,0),'W legacy hook has original DOL references')
    require(not any(target==legacy for _,target in ww.values()),'W legacy hook has REL reference')
    require(not any(int(line.split()[0],16)==legacy for line in (asia/'function_map.txt').read_text().splitlines() if line.strip()),'W legacy hook is a function seed')
    print('W legacy IPC: no original immediate branch, aligned pointer, REL relocation or seed; static evidence only')
    anchors=0; e2map=raw.with_e2_bases_bss_correction()
    for target,hi,lo,reg,op in BASES_BSS_ANCHORS:
        ph,pl=(e2map.convert(a,'E2','P1') for a in (hi,lo))
        actual=relocated_bss_address(wm[1],ww,lookup(ph),lookup(pl),reg,op)
        require(actual==lookup(target),'W native BSS anchor mismatch');anchors+=1
    counts=Counter()
    for file in sorted(native.glob('*.cpp')):
        for m in PATTERN.finditer(file.read_text()):
            site,wanted=int(m[1],16)-4,int(m[2],16)
            if branch_target(site,pw,pi)!=wanted:
                counts['not_original_direct_call']+=1;continue
            ws=lookup(site); actual=branch_target(ws,ww,wi) if ws is not None else None
            if actual==lookup(wanted) and actual is not None: counts['exact']+=1
            else:
                counts['mismatch_or_missing']+=1
                print(f'W direct call mismatch {file.name}: {site:08X}->{wanted:08X}')
    print(f'W native BSS anchors {anchors}; copied direct-call evidence {dict(counts)}')
    require(counts['exact']>0 and not counts['mismatch_or_missing'],'W copied direct-call target mismatch')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('pal','p2','korean','asia','map_path'): p.add_argument(n,type=Path)
    p.add_argument('--native',type=Path,default=Path(__file__).resolve().parents[1]/'native')
    a=p.parse_args();audit(a.pal,a.p2,a.korean,a.asia,a.map_path,a.native)
