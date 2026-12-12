#!/usr/bin/env python3
"""Verify original GX display-list SDA2 slot; report addresses, not game bytes."""
import argparse
from pathlib import Path
from audit_e2_code import read_dol, section_at, u32, require
from nsmbw_address_map import AddressMap
from audit_k_code import MAP_BLOB
import hashlib

P1_SLOT = 0x8042E468
P1_R2 = 0x80433360
SITES = (0x801C95C4, 0x801C96AC, 0x801C96C0)


def sda2_lwz_target(word, r2):
    require(word >> 26 == 32 and (word >> 16) & 31 == 2, 'expected lwz from r2')
    disp = word & 0xffff
    return r2 + (disp - 0x10000 if disp & 0x8000 else disp)


def audit(pal, korean, map_path):
    raw = map_path.read_bytes()
    require(hashlib.sha1(f'blob {len(raw)}\0'.encode() + raw).hexdigest() == MAP_BLOB, 'map blob mismatch')
    amap = AddressMap.load(map_path)
    for v, file in (('P1', pal), ('K', korean)):
        dol = file.read_bytes(); secs = read_dol(dol)
        r2 = amap.convert(P1_R2, 'P1', v)
        slot = amap.convert(P1_SLOT, 'P1', v)
        for p1 in SITES:
            addr = amap.convert(p1, 'P1', v); sec = section_at(secs, addr, 4)
            require(sec is not None and sec.executable and sec.file_offset is not None, 'invalid instruction site')
            require(sda2_lwz_target(u32(dol, sec.file_offset + addr - sec.address), r2) == slot, 'original SDA2 operand mismatch')
        sec = section_at(secs, slot, 4)
        require(sec is not None and not sec.executable and sec.file_offset is not None, 'GX pointer slot not initialized data')
        gd = u32(dol, sec.file_offset + slot - sec.address)
        require(gd == amap.convert(0x8038FF00, 'P1', v), 'GX data pointer mismatch')
        require(section_at(secs, gd, 0x600) is not None, 'GXData outside DOL')
        print(f'{v}: 3 original SDA2 loads agree; GX slot {slot:08X}, GXData {gd:08X}')
    for v in ('P1','P2','E1','E2','J2'):
        require(amap.convert(P1_R2,'P1',v) - 0x4ef8 == amap.convert(P1_SLOT,'P1',v), f'{v}: unexpected change to existing address')
    print('Existing five region address values unchanged; K GX SDA2 audit PASS')

if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    for arg in ('pal','korean','map_path'): p.add_argument(arg, type=Path)
    a = p.parse_args(); audit(a.pal,a.korean,a.map_path)
