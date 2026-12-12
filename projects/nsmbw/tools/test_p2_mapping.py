import tempfile
import unittest
from pathlib import Path
from nsmbw_address_map import AddressMap, BASES_BSS_P1, BASES_BSS_P2
from package_nsmbw_linux import stage

class P2Tests(unittest.TestCase):
    def test_bounded_overlay_round_trip_and_idempotence(self):
        lo, hi = BASES_BSS_P1
        old = AddressMap({'P1': None, 'P2':'P1', 'J2':'P1'}, {
            'P1': [(0,0xffffffff,0)], 'P2': [(lo-16,0x809907FF,0x10),(0x80990800,hi+16,0x20)],
            'J2': [(0,0xffffffff,-16)]})
        fixed = old.with_p2_bases_bss_correction()
        for a in range(lo-1,hi+2):
            expected = a+0x10 if lo<=a<=hi else old.convert(a,'P1','P2')
            self.assertEqual(fixed.convert(a,'P1','P2'),expected)
            self.assertEqual(fixed.convert(expected,'P2','P1'),a)
            self.assertEqual(fixed.convert(a,'P1','J2'),old.convert(a,'P1','J2'))
        self.assertEqual(fixed.convert(lo,'P1','P2'),BASES_BSS_P2[0])
        self.assertEqual(fixed.convert(hi,'P1','P2'),BASES_BSS_P2[1])
        self.assertEqual(fixed.ranges,fixed.with_p2_bases_bss_correction().ranges)
    def test_unexpected_map_rejected(self):
        with self.assertRaises(ValueError):
            AddressMap({'P1':None,'P2':'P1'}, {'P1':[(0,0xffffffff,0)],'P2':[(0,0xffffffff,0)]}).with_p2_bases_bss_correction()
    def test_public_package_gate(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d);(p/'NSMBW_EXPERIMENTAL_P2.txt').touch()
            with self.assertRaisesRegex(ValueError,'local testing only'):
                stage(p,p/'AppDir')
if __name__ == '__main__': unittest.main()
