#!/usr/bin/env python3
"""Independent P1/J2 REL evidence; no executable data emitted."""
import argparse
from pathlib import Path
from nsmbw_address_map import AddressMap, BASES_BSS_J2

J2_LAYOUT = (
    ('d_profileNP', 0x80768500, 0x807685E0, 0x4F84, 14992),
    ('d_basesNP', 0x8076D6C0, 0x8076D7B0, 0x222A50, 2311668),
    ('d_enemiesNP', 0x809A25C0, 0x809A26B0, 0x16E780, 1546520),
    ('d_en_bossNP', 0x80B1C240, 0x80B1C330, 0x6D170, 463140),
)

def audit_j2_reference(pal, japan, amap):
    from audit_regional_code import audit_regional_reference
    audit_regional_reference(pal, japan, amap.with_j2_bases_bss_correction(), 'J2', J2_LAYOUT, BASES_BSS_J2)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('pal',type=Path); p.add_argument('japan',type=Path);p.add_argument('map',type=Path)
    a=p.parse_args();audit_j2_reference(a.pal,a.japan,AddressMap.load(a.map))
