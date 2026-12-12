"""Disc-free tests for E2 structural and raw reference evidence."""
import struct
import unittest
from audit_e2_code import (Section, Module, audit_relocations, audit_constructors,
                           e2_native_call_targets, read_dol, read_rel, relocated_bss_address)
from map_function_map import Image, compare_e2_raw
from nsmbw_address_map import AddressMap

BASE = 0x80768500


def rel_fixture(kind=10, symbol=1, addend=4, delta=0, word=0x48000001, stop=True, target_id=1):
    # Synthetic REL with two sections, a relative branch to its own second instruction,
    # one import, a selector, a relocation, and an optional stop marker.
    raw = bytearray(0xA0 if stop else 0x98)
    struct.pack_into('>I', raw, 0, 1)
    struct.pack_into('>II', raw, 0xC, 2, 0x4C)
    struct.pack_into('>II', raw, 0x28, 0x80, 8)
    raw[0x30] = 1
    struct.pack_into('>I', raw, 0x44, 32)
    struct.pack_into('>II', raw, 0x54, 0x61, 16)
    struct.pack_into('>I', raw, 0x60, word)
    struct.pack_into('>II', raw, 0x80, target_id, 0x88)
    struct.pack_into('>HBBI', raw, 0x88, 0, 202, 1, 0)
    struct.pack_into('>HBBI', raw, 0x90, delta, kind, symbol, addend)
    if stop:
        struct.pack_into('>HBBI', raw, 0x98, 0, 203, 0, 0)
    return read_rel(bytes(raw), BASE, 'fixture')


class AuditTests(unittest.TestCase):
    def audit(self, **kwargs):
        mod = rel_fixture(**kwargs)
        return audit_relocations(mod, {1: mod}, mod.sections)

    def test_valid_relative_branch(self):
        self.assertEqual(self.audit(), {10: 1})

    def test_invalid_relocations_are_rejected(self):
        for kwargs, reason in [({'kind': 99}, 'unsupported'), ({'delta': 16}, 'outside section'),
                               ({'symbol': 3}, 'invalid target section'), ({'addend': 16}, 'target addend'),
                               ({'word': 0x60000000}, 'not relative branch'), ({'addend': 2}, 'invalid REL24'),
                               ({'target_id': 9}, 'unresolved import'), ({'stop': False}, 'unterminated')]:
            with self.subTest(kwargs=kwargs), self.assertRaisesRegex(ValueError, reason):
                self.audit(**kwargs)

    def test_addr32_written_target(self):
        mod = rel_fixture(kind=1)
        writes = {}
        self.assertEqual(audit_relocations(mod, {1: mod}, mod.sections, writes), {1: 1})
        self.assertEqual(writes, {BASE+0x60: BASE+0x64})

    def test_menu_state_address_requires_matching_high_and_low_relocations(self):
        high, low, state = 0x8077AE5C, 0x8077AE68, 0x80990D58
        data = struct.pack('>I8xI', 0x3C800000, 0x38840000)
        mod = Module(1, data, high, [Section(high, len(data), True, 0, 'text'),
                                   Section(state, 32, False, None, 'BSS')], [], state + 32, high, 'fixture')
        writes = {high + 2: (6, state), low + 2: (4, state)}
        self.assertEqual(relocated_bss_address(mod, writes, high, low, 4), state)
        # An object-interior pointer still falls in BSS. The two halves must
        # name the same address from the actual guest instructions.
        with self.assertRaisesRegex(ValueError, 'relocations disagree'):
            relocated_bss_address(mod, writes | {low + 2: (4, state + 16)}, high, low, 4)
        with self.assertRaisesRegex(ValueError, 'unexpected state address instruction'):
            relocated_bss_address(mod, writes, high, low, 5)

    def test_bss_pointer_load_requires_lwz_and_matching_relocations(self):
        high, low, pointer = 0x808DC334, 0x808DC338, 0x8099FE2C
        data = struct.pack('>II', 0x3C600000, 0x80630000)
        mod = Module(1, data, high, [Section(high, len(data), True, 0, 'text'),
                                    Section(pointer, 4, False, None, 'BSS')], [], pointer+4, high, 'fixture')
        writes = {high+2: (6, pointer), low+2: (4, pointer)}
        self.assertEqual(relocated_bss_address(mod, writes, high, low, 3, 32), pointer)
        with self.assertRaisesRegex(ValueError, 'unexpected state address instruction'):
            relocated_bss_address(mod, writes, high, low, 3)
        with self.assertRaisesRegex(ValueError, 'outside BSS'):
            relocated_bss_address(mod, {high+2: (6, pointer+4), low+2: (4, pointer+4)}, high, low, 3, 32)

    def test_dol_entry_must_be_executable(self):
        raw = bytearray(0x104)
        struct.pack_into('>I', raw, 0, 0x100)
        struct.pack_into('>I', raw, 0x48, 0x80004000)
        struct.pack_into('>I', raw, 0x90, 4)
        struct.pack_into('>I', raw, 0xE0, 0x80004000)
        self.assertTrue(read_dol(raw)[0].executable)
        struct.pack_into('>I', raw, 0xE0, 0x80004004)
        with self.assertRaisesRegex(ValueError, 'entry'):
            read_dol(raw)

    def test_missing_constructor_seed_rejected(self):
        start, end = 0x802EDCE0, 0x802EDFC0
        data = struct.pack('>I', 0x80004000) + bytes(end-start-4)
        sections = [Section(start, end-start, False, 0, 'ctor'),
                    Section(0x80004000, 4, True, 0, 'code')]
        amap = AddressMap({'P1': None, 'E2': 'P1'}, {'P1': [], 'E2': [(0, 0xffffffff, 0)]})
        with self.assertRaisesRegex(ValueError, 'missing constructor seed'):
            audit_constructors(amap, sections, data, [], {}, set())
        self.assertEqual(audit_constructors(amap, sections, data, [], {}, {0x80004000}), 1)

    def test_native_call_seed_requires_matching_relative_linked_branch(self):
        call, target = 0x802D34FC, 0x802D32A0
        amap = AddressMap({'P1': None, 'E2': 'P1'},
                          {'P1': [], 'E2': [(0x802D3590, 0x802D37EF, -0x2F0)]})
        sections = [Section(target, 4, True, 0, 'DOL:1'),
                    Section(call, 4, True, 4, 'DOL:1')]
        branch = 0x48000001 | ((target - call) & 0x03FFFFFC)
        data = struct.pack('>II', 0, branch)
        self.assertEqual(e2_native_call_targets(amap, sections, data), {target})
        with self.assertRaisesRegex(ValueError, 'disagrees'):
            e2_native_call_targets(amap, sections, struct.pack('>II', 0, branch ^ 1))

    def compare(self, a, b, length, ranges=None):
        src, dst = Image(), Image()
        src.spans.append((100, a)); dst.spans.append((200, b))
        amap = AddressMap({'P1': None, 'E2': 'P1'}, {'P1': [], 'E2': ranges or [(100, 199, 100)]})
        return compare_e2_raw(src, dst, 100, length, amap)

    def test_reference_evidence_not_false_identical(self):
        self.assertEqual(self.compare(b'1234', b'1234', 4), ('raw-identical', 1, 0, 0, None))
        self.assertEqual(self.compare(b'1234', b'', 4), ('incomplete', 0, 0, 1, None))
        self.assertEqual(self.compare(b'1234', b'1234', 8), ('incomplete', 1, 0, 1, None))
        self.assertEqual(self.compare(b'1234', b'1234', 3), ('incomplete', 0, 0, 1, None))
        self.assertEqual(self.compare(b'1234', b'1234', 4, [(100, 102, 100)]), ('incomplete', 0, 0, 1, None))
        # Changed lis immediate is not evidence of semantic equivalence.
        self.assertEqual(self.compare(bytes.fromhex('3c608042'), bytes.fromhex('3c608043'), 4),
                         ('changed', 0, 1, 0, 0))


if __name__ == '__main__':
    unittest.main()
