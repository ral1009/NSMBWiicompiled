#!/usr/bin/env python3
"""Check original scene sentinel/profile operands and the native override's SDA fields."""
import argparse
import hashlib
from pathlib import Path
from audit_e2_code import read_dol, section_at, u32, require
from audit_k_code import MAP_BLOB
from map_function_map import Image, read_init_registers
from nsmbw_address_map import AddressMap

# Original instructions at the same offsets within mapped functions. Verify opcodes
# and register operands as well as the immediates; no assumption of a uniform ID shift.
OPERANDS = (
    (0x800E1ED0, 0x1C, 0x28030000, 0x2EE, 0x2F0), # createNextScene comparison
    (0x800E1ED0, 0x4C, 0x38800000, 0x2EE, 0x2F0), # clear queued scene
    (0x800E1CD0, 0x50, 0x28000000, 0x2EE, 0x2F0), # preExecute comparison
    (0x800E1BD0, 0x34, 0x38600000, 0x2ED, 0x2EF), # LASTACTOR creation
    (0x8015C600, 0x48, 0x38600000, 0x2C0, 0x2C2), # YES_NO_WINDOW unlink
    (0x8015C600, 0x60, 0x38600000, 0x2E5, 0x2E7), # CONTROLLER_INFORMATION unlink
)
FIELDS = (
    (0x0C, 0x880D0000, 0x80428A46), (0x18, 0xA06D0000, 0x80428A40),
    (0x2C, 0x808D0000, 0x8042A328), (0x40, 0xA0CD0000, 0x80428A42),
    (0x48, 0xA0AD0000, 0x80428A40), (0x50, 0xB0CD0000, 0x80428A44),
    (0x54, 0xB0AD0000, 0x80428A42), (0x58, 0xB08D0000, 0x80428A40),
    (0x5C, 0x980D0000, 0x80428A46),
)

def immediate(word, opcode):
    require(word & 0xffff0000 == opcode, 'instruction opcode/register mismatch')
    return word & 0xffff


def sda_target(word, opcode, r13):
    n = immediate(word, opcode)
    return r13 + (n - 0x10000 if n & 0x8000 else n)


def audit(disc, version, amap):
    data = disc.read_bytes(); sections = read_dol(data)
    img = Image(); img.add_dol(data); r13, _ = read_init_registers(img)
    def read(address):
        sec = section_at(sections, address, 4)
        require(sec is not None and sec.executable and sec.file_offset is not None, 'instruction outside text')
        return u32(data, sec.file_offset + address - sec.address)
    for base, offset, opcode, pal, k in OPERANDS:
        start = amap.convert(base, 'P1', version)
        actual = immediate(read(start + offset), opcode)
        require(actual == (k if version == 'K' else pal), f'{version}: profile operand mismatch at {start+offset:08X}')
    start = amap.convert(0x800E1ED0, 'P1', version)
    for offset, opcode, field in FIELDS:
        require(sda_target(read(start + offset), opcode, r13) == amap.convert(field, 'P1', version),
                f'{version}: scene SDA field mismatch at {start+offset:08X}')
    print(f'{version}: 6 profile/sentinel operands, 9 scene SDA accesses verified; r13={r13:08X}')


if __name__ == '__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('p1','p2','k','map_path'): p.add_argument(name,type=Path)
    a=p.parse_args(); raw=a.map_path.read_bytes()
    require(hashlib.sha1(f'blob {len(raw)}\0'.encode()+raw).hexdigest()==MAP_BLOB,'map blob mismatch')
    amap=AddressMap.load(a.map_path)
    for v,f in (('P1',a.p1),('P2',a.p2),('K',a.k)): audit(f,v,amap)
