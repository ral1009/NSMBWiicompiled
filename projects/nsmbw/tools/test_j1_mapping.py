"""Disc-free J1 bounded map, revision and public packaging regression tests."""
import tempfile
import unittest
from pathlib import Path
from nsmbw_address_map import AddressMap, BASES_BSS_P1, BASES_BSS_J1
from audit_j1_code import J1_LAYOUT
from build_from_disc_linux import ENTRIES
from package_nsmbw_linux import stage

class J1Tests(unittest.TestCase):
    def test_bounded_overlay_and_j2_preservation(self):
        lo,hi=BASES_BSS_P1
        raw=AddressMap({'P1':None,'J1':'P1','J2':'J1'}, {
            'P1':[(0,0xffffffff,0)],
            'J1':[(lo-16,0x809907F7,-0x6F8),(0x80990800,hi+16,-0x700),(hi+32,hi+64,-0x700)],
            'J2':[(0,0xffffffff,0x10)]})
        fixed=raw.with_j1_bases_bss_correction()
        for a in range(lo-1,hi+2):
            self.assertEqual(fixed.convert(a,'P1','J1'),a-0x6f8 if lo<=a<=hi else raw.convert(a,'P1','J1'))
            self.assertEqual(fixed.convert(a,'P1','J2'),raw.convert(a,'P1','J2'))
        self.assertEqual(fixed.convert(lo,'P1','J1'),BASES_BSS_J1[0])
        self.assertEqual(fixed.convert(hi,'P1','J1'),BASES_BSS_J1[1])
        self.assertIsNone(fixed.convert(hi+20,'P1','J1'))
        self.assertEqual(fixed.ranges,fixed.with_j1_bases_bss_correction().ranges)

    def test_unexpected_map_rejected(self):
        with self.assertRaises(ValueError):
            AddressMap({'P1':None,'J1':'P1'},{'P1':[(0,0xffffffff,0)],'J1':[(0,0xffffffff,0)]}).with_j1_bases_bss_correction()

    def test_j1_geometry(self):
        self.assertEqual(tuple(int(x,16) for x in ENTRIES['J1']),tuple(x[2] for x in J1_LAYOUT))
        for a,b in zip(J1_LAYOUT,J1_LAYOUT[1:]): self.assertLessEqual(a[1]+a[4],b[1])

    def test_public_package_gate(self):
        for name in ('NSMBW_EXPERIMENTAL_J1.txt','J1_TRANSLATION_RESEARCH.txt','NSMBWCompiled-J1.so','NSMBWCompiled-J1-compat.so'):
            with tempfile.TemporaryDirectory() as d:
                p=Path(d); (p/name).touch()
                with self.assertRaisesRegex(ValueError,'J1 research outputs'):
                    stage(p,p/'AppDir')

if __name__=='__main__': unittest.main()
