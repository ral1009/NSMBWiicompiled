"""Offline tests for composed maps and E2-only package staging."""
import tempfile
import unittest
from pathlib import Path
from map_function_map import E2_TEXTURE_BUFFER_CTOR_P1, read_seed_entries
from nsmbw_address_map import (AddressMap, BASES_BSS_P1, BASES_BSS_E1,
                               BASES_BSS_E2, BASES_BSS_WRONG_START_E1)
from package_nsmbw_linux import stage, RUNTIME_FILES

class VersionTests(unittest.TestCase):
    def test_native_texture_callee_is_only_added_to_e2(self):
        with tempfile.TemporaryDirectory() as directory:
            seeds = Path(directory) / "function_map.txt"
            seeds.write_text("802D35E0 other_entry\n")
            for version in ("P1", "E1"):
                self.assertEqual([addr for addr, _ in read_seed_entries(seeds, version)], [0x802D35E0])
            ctor = E2_TEXTURE_BUFFER_CTOR_P1
            self.assertEqual([addr for addr, _ in read_seed_entries(seeds, "E2")], [0x802D35E0, ctor])
            seeds.write_text(f"{ctor:08X} texture_ctor\n")
            self.assertEqual(read_seed_entries(seeds, "E2"), [(ctor, [f"{ctor:08X}", "texture_ctor"])])

    def test_composition_matches_sequential_map(self):
        m = AddressMap({"P1": None, "E1": "P1", "E2": "E1"}, {
            "P1": [(0, 0xffffffff, 0)],
            "E1": [(100, 119, 10), (130, 150, -5), (170, 179, 100)],
            "E2": [(110, 115, -3), (119, 135, 4), (137, 150, 0), (270, 279, -10)],
        })
        ranges = m.ranges_from_root("E2")
        for addr in range(90, 190):
            mapped = next((addr+o for s,e,o in ranges if s <= addr <= e), None)
            self.assertEqual(mapped, m.convert(addr, "P1", "E2"), hex(addr))
        self.assertEqual(m.ranges_from_root("E1"), m.ranges["E1"])
        self.assertIsNone(m.convert(120, "P1", "E2"))

    def test_full_width_range_and_negative_offsets(self):
        m = AddressMap({"P1": None,"E1":"P1","E2":"E1"}, {
            "P1": [(0,0xffffffff,0)], "E1": [(0x80000000,0xffffffff,-32)],
            "E2": [(0x80000000,0xffffffff,16)]})
        self.assertEqual(m.ranges_from_root("E2"), [(0x80000020,0xffffffff,-16)])

    def bases_map(self):
        return AddressMap({"P1": None, "E1": "P1", "E2": "E1"}, {
            "P1": [(0x80000000, 0xffffffff, 0)],
            "E1": [(0x806e0000, 0x8098a43b, 0),
                   (0x8098a43c, 0x8098a473, 0x24), (0x8098a478, 0xffffffff, 0x20)],
            "E2": [(0x807684a0, 0x807aaa30, 0x40),
                   (0x807aaa6c, 0x8099081f, 0x10), (0x80990820, 0xffffffff, 0x20)],
        })

    def test_e2_bases_bss_bounded_overlay(self):
        old = self.bases_map()
        fixed = old.with_e2_bases_bss_correction()
        start, end = BASES_BSS_P1
        changed_start = BASES_BSS_WRONG_START_E1 - 0x20
        # Cover every byte of the section, not just the three original symbols.
        for address in range(start - 1, end + 2):
            target = fixed.convert(address, "P1", "E2")
            self.assertEqual(target, address + 0x30 if start <= address <= end
                             else old.convert(address, "P1", "E2"))
            self.assertEqual(fixed.convert(address, "P1", "E1"), old.convert(address, "P1", "E1"))
            self.assertEqual(fixed.convert(address, "P1", "P1"), address)
        self.assertEqual(old.convert(changed_start, "P1", "E2"), changed_start + 0x40)
        self.assertEqual(fixed.convert(changed_start, "P1", "E2"), changed_start + 0x30)
        self.assertEqual(fixed.convert(start, "P1", "E2"), BASES_BSS_E2[0])
        self.assertEqual(fixed.convert(end, "P1", "E2"), BASES_BSS_E2[1])
        for version, bounds in (("P1", BASES_BSS_P1), ("E1", BASES_BSS_E1)):
            self.assertEqual(fixed.convert(BASES_BSS_E2[0], "E2", version), bounds[0])
            self.assertEqual(fixed.convert(BASES_BSS_E2[1], "E2", version), bounds[1])
        self.assertIsNone(fixed.convert(BASES_BSS_E2[1] + 1, "E2", "E1"))
        for address in (0x8076D680, 0x807AAA30, 0x807AAA40, 0x809A2CA0, 0x80B1C920):
            self.assertEqual(fixed.convert(address, "P1", "E2"), old.convert(address, "P1", "E2"))
        for version in ("P1", "E1"):
            self.assertEqual(fixed.ranges_from_root(version), old.ranges_from_root(version))
        self.assertEqual(fixed.ranges, fixed.with_e2_bases_bss_correction().ranges)
        # Generated C++ ranges must agree with the converter across both edges.
        ranges = fixed.ranges_from_root("E2")
        for address in (start-1, start, changed_start-1, changed_start, end, end+1, 0x809A2CA0):
            self.assertEqual(next((address+o for s,e,o in ranges if s <= address <= e), None),
                             fixed.convert(address, "P1", "E2"))

    def test_e2_bases_bss_unexpected_map_is_rejected(self):
        for replacement in ((0x80990821, 0xffffffff, 0x20),
                            (0x80990820, 0xffffffff, 0x30),
                            (0x8099081f, 0xffffffff, 0x20)):
            m = self.bases_map()
            m.ranges["E2"][-1] = replacement
            with self.subTest(replacement=replacement), self.assertRaisesRegex(ValueError, "BSS mapping"):
                m.with_e2_bases_bss_correction()

    def test_package_e2_and_exclude_user_data(self):
        with tempfile.TemporaryDirectory() as t:
            build, app = Path(t)/"build", Path(t)/"app"
            build.mkdir()
            for n in ("NSMBWCompiled", "nodtool", "nodtool-LICENSE", "NSMBWCompiled-E2-compat.so", *RUNTIME_FILES):
                (build/n).write_bytes(b"test fixture")
            (build/"wii_bootstrap/shared2/wc24").mkdir(parents=True)
            (build/"disc").mkdir(); (build/"disc/private.wbfs").write_bytes(b"private fixture")
            (build/"portable.txt").touch()
            self.assertEqual([p.name for p in stage(build, app)], ["NSMBWCompiled-E2-compat.so"])
            self.assertFalse((app/"usr/bin/disc").exists())
            self.assertFalse((app/"usr/bin/portable.txt").exists())

if __name__ == "__main__":
    unittest.main()
