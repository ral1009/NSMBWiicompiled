"""Binary-free checks for reference comparison accounting."""
import contextlib
import io
import unittest
from audit_reference_revisions import compare, fast_map
from nsmbw_address_map import AddressMap


class ReferenceComparisonTests(unittest.TestCase):
    def test_fast_mapping_matches_composition_and_gaps(self):
        amap = AddressMap({'P1': None, 'E1': 'P1', 'E2': 'E1'}, {
            'P1': [(0, 0xffffffff, 0)], 'E1': [(0x100, 0x10f, 0x20), (0x120,0x12f,0x30)],
            'E2': [(0x120, 0x127, 0x10), (0x128,0x12f,0x20), (0x150,0x15f,0)]})
        lookup = fast_map(amap, 'E2')
        for addr in range(0xf0,0x140):
            self.assertEqual(lookup(addr), amap.convert(addr,'P1','E2'))

    def test_matching_relocations_and_unmapped_sites(self):
        with contextlib.redirect_stdout(io.StringIO()):
            counts, bss = compare({0x10:(6,0x100),0x20:(4,0x104),0x30:(10,0x200)},
                                  {0x20:(6,0x110),0x30:(4,0x114)},
                                  lambda x: None if x == 0x30 else x+0x10,(0x100,0x10f))
        self.assertEqual(counts, {'match':2,'site-unmapped':1})
        self.assertEqual(bss, {'match':2})

    def test_reject_extra_reference_bss_relocation(self):
        with contextlib.redirect_stdout(io.StringIO()), self.assertRaisesRegex(ValueError,'unmatched BSS'):
            compare({0x10:(6,0x100)}, {0x20:(6,0x110),0x40:(4,0x114)}, lambda x:x+0x10,(0x100,0x10f))

    def test_detect_wrong_target_and_kind(self):
        with contextlib.redirect_stdout(io.StringIO()):
            counts,bss=compare({0x10:(6,0x100),0x20:(4,0x104)}, {0x20:(6,0x120),0x30:(6,0x114)},lambda x:x+0x10,(0x100,0x10f))
        self.assertEqual(counts, {'target-different':1,'kind-different':1})
        self.assertEqual(bss, counts)


if __name__ == '__main__':
    unittest.main()
