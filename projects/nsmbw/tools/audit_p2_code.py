#!/usr/bin/env python3
"""Independent original P1/P2 REL evidence; no executable data emitted."""
import argparse
from pathlib import Path
from nsmbw_address_map import AddressMap, BASES_BSS_P2
from audit_regional_code import audit_regional_reference

P2_LAYOUT = (
    ('d_profileNP', 0x80768500, 0x807685E0, 0x4F84, 14992),
    ('d_basesNP', 0x8076D6C0, 0x8076D7B0, 0x223148, 2313452),
    ('d_enemiesNP', 0x809A2CC0, 0x809A2DB0, 0x16E780, 1546520),
    ('d_en_bossNP', 0x80B1C940, 0x80B1CA30, 0x6D170, 463140),
)

def audit_p2_reference(pal, candidate, amap):
    audit_regional_reference(pal, candidate, amap.with_p2_bases_bss_correction(), 'P2', P2_LAYOUT, BASES_BSS_P2)

if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('pal', type=Path); p.add_argument('candidate', type=Path); p.add_argument('map', type=Path)
    a = p.parse_args(); audit_p2_reference(a.pal, a.candidate, AddressMap.load(a.map))
