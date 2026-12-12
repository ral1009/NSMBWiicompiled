import tempfile
import unittest
from pathlib import Path
from nsmbw_address_map import AddressMap, BASES_BSS_P1, BASES_BSS_J2
from package_nsmbw_linux import stage

class J2Tests(unittest.TestCase):
    def test_bounded_overlay_and_idempotence(self):
        # Use a directly composed fixture; preserve an unrelated map gap.
        lo,hi=BASES_BSS_P1
        old=AddressMap({'P1':None,'J1':'P1','J2':'J1'}, {
            'P1':[(0,0xffffffff,0)], 'J1':[(0,0xffffffff,0)],
            'J2':[(lo-16,0x809907F7,-0x6E8),(0x80990800,hi+16,-0x6E0),(hi+32,hi+64,-0x6E0)]})
        fixed=old.with_j2_bases_bss_correction()
        for a in range(lo-1,hi+2):
            self.assertEqual(fixed.convert(a,'P1','J2'),a-0x6e8 if lo<=a<=hi else old.convert(a,'P1','J2'))
            self.assertEqual(fixed.convert(a,'P1','J1'),old.convert(a,'P1','J1'))
        self.assertEqual(fixed.convert(lo,'P1','J2'),BASES_BSS_J2[0])
        self.assertEqual(fixed.convert(hi,'P1','J2'),BASES_BSS_J2[1])
        self.assertIsNone(fixed.convert(hi+20,'P1','J2'))
        self.assertEqual(fixed.ranges, fixed.with_j2_bases_bss_correction().ranges)

    def test_unexpected_map_rejected(self):
        with self.assertRaises(ValueError):
            AddressMap({'P1':None,'J2':'P1'},{'P1':[(0,0xffffffff,0)],'J2':[(0,0xffffffff,0)]}).with_j2_bases_bss_correction()

    def test_public_package_gate(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d);(p/'NSMBW_EXPERIMENTAL_J2.txt').touch()
            with self.assertRaisesRegex(ValueError,'local testing only'):
                stage(p,p/'AppDir')

if __name__=='__main__':unittest.main()
