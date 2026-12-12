#!/usr/bin/env python3
"""Structural preflight of locally supplied E2 code; never proves native hook semantics.

No game bytes are written to the report. The audit independently checks the REL
section/relocation geometry assumed by the existing C# translator. It does not
replace the translator, relocate an executable, or certify a game build.
"""
from collections import Counter
from dataclasses import dataclass
from pathlib import Path
import struct

from build_from_disc_linux import MODULES, E2_LAYOUT
from gen_version_tables import HOOK_TOKEN, FUNC_TOKEN
from map_function_map import E2_TEXTURE_BUFFER_CTOR_P1
from nsmbw_address_map import AddressMap, BASES_BSS_E2

RAM_START, RAM_END = 0x80000000, 0x81800000
WIDTH = {1: 4, 4: 2, 6: 2, 10: 4}


@dataclass(frozen=True)
class Section:
    address: int
    size: int
    executable: bool
    file_offset: int | None
    label: str

    def covers(self, addr, width=1):
        return self.address <= addr and addr + width <= self.address + self.size


@dataclass
class Module:
    module_id: int
    data: bytes
    base: int
    sections: list
    imports: list
    resident_end: int
    prolog: int
    label: str


def require(condition, message):
    if not condition:
        raise ValueError(message)


def u32(data, offset):
    return struct.unpack_from('>I', data, offset)[0]


def read_dol(data):
    require(len(data) >= 0x100, 'truncated DOL header')
    offsets, addresses, sizes = (struct.unpack_from('>18I', data, o) for o in (0, 0x48, 0x90))
    sections = []
    for i, (off, addr, size) in enumerate(zip(offsets, addresses, sizes)):
        if not size:
            continue
        require(off >= 0x100 and off + size <= len(data), f'DOL section {i}: file bounds')
        require(RAM_START <= addr < addr + size <= RAM_END, f'DOL section {i}: RAM bounds')
        sections.append(Section(addr, size, i < 7, off, f'DOL:{i}'))
    addr, size = struct.unpack_from('>II', data, 0xD8)
    if size:
        require(RAM_START <= addr < addr + size <= RAM_END, 'DOL BSS RAM bounds')
        sections.append(Section(addr, size, False, None, 'DOL:BSS'))
    require(any(s.executable and s.covers(u32(data, 0xE0), 4) for s in sections), 'DOL entry is not executable')
    return sections


def read_rel(data, base, label):
    require(len(data) >= 0x4C, f'{label}: truncated header')
    mid = u32(data, 0)
    count, table = struct.unpack_from('>II', data, 0x0C)
    imp, imp_size = struct.unpack_from('>II', data, 0x28)
    bss, align = u32(data, 0x20), u32(data, 0x44) or 32
    require(count > 0 and table >= 0x4C and table + 8 * count <= len(data), f'{label}: section table bounds')
    require(imp_size % 8 == 0 and imp + imp_size <= len(data), f'{label}: import table bounds')
    require(align & (align - 1) == 0, f'{label}: invalid BSS alignment')
    raw = list(struct.iter_unpack('>II', data[table:table + count * 8]))
    end = max(((off & ~1) + n for off, n in raw if off & ~1), default=0)
    require(end <= len(data), f'{label}: resident section exceeds file')
    bss_start = (end + align - 1) & ~(align - 1)
    bss_cursor = bss_start
    sections = []
    for i, (off, n) in enumerate(raw):
        exe, off = bool(off & 1), off & ~1
        if off:
            require(off >= table + 8 * count and off + n <= len(data), f'{label}:{i}: section bounds')
            section = Section(base + off, n, exe, off, f'{label}:{i}')
        else:
            require(not exe, f'{label}:{i}: executable BSS')
            section = Section(base + bss_cursor, n, False, None, f'{label}:{i}')
            bss_cursor += n
        sections.append(section)
    require(bss_cursor == bss_start + bss, f'{label}: BSS size mismatch')
    require(RAM_START <= base < base + bss_cursor <= RAM_END, f'{label}: RAM bounds')
    index = data[0x30]
    require(index < count, f'{label}: invalid prolog section')
    prolog = sections[index].address + u32(data, 0x34)
    require(prolog % 4 == 0 and sections[index].executable and sections[index].covers(prolog, 4), f'{label}: invalid prolog')
    imports = list(struct.iter_unpack('>II', data[imp:imp + imp_size]))
    return Module(mid, data, base, sections, imports, base + bss_cursor, prolog, label)


def section_at(sections, addr, width=1):
    # DOL BSS can overlap loaded data; prefer a file-backed section when present.
    return next((s for s in sections if s.file_offset is not None and s.covers(addr, width)),
                next((s for s in sections if s.covers(addr, width)), None))


def audit_relocations(mod, modules, sections, address_writes=None, selected_writes=None):
    counts = Counter()
    for target_id, start in mod.imports:
        require(target_id == 0 or target_id in modules, f'{mod.label}: unresolved import module {target_id}')
        require(start + 8 <= len(mod.data), f'{mod.label}: relocation stream bounds')
        current, offset = None, 0
        stopped = False
        for pos in range(start, len(mod.data) - 7, 8):
            delta, kind, symbol, addend = struct.unpack_from('>HBBI', mod.data, pos)
            if kind == 203:
                stopped = True
                break
            if kind == 202:
                require(symbol < len(mod.sections), f'{mod.label}: invalid destination section')
                current, offset = mod.sections[symbol], 0
                continue
            require(current is not None, f'{mod.label}: relocation before section selector')
            offset += delta
            if kind == 201:
                require(offset <= current.size, f'{mod.label}: NOP advances beyond section')
                continue
            require(kind in WIDTH, f'{mod.label}: unsupported relocation type {kind}')
            dst = current.address + offset
            require(current.covers(dst, WIDTH[kind]), f'{mod.label}: relocation write outside section at {dst:08X}')
            # The current C# implementation reads a full word even for 16-bit writes.
            require(current.covers(dst, 4), f'{mod.label}: translator word read crosses section at {dst:08X}')
            if target_id == 0:
                target = addend if addend >= RAM_START else RAM_START + addend
            else:
                other = modules[target_id]
                require(symbol < len(other.sections), f'{mod.label}: invalid target section')
                sec = other.sections[symbol]
                require(addend < sec.size, f'{mod.label}: target addend outside section at {dst:08X}')
                target = sec.address + addend
            target_sec = section_at(sections, target)
            require(target_sec is not None, f'{mod.label}: target outside loaded sections at {dst:08X}')
            if kind == 10:
                disp = target - dst
                require(current.executable and current.file_offset is not None and dst % 4 == 0 and
                        target_sec.executable and disp % 4 == 0 and -(1 << 25) <= disp < (1 << 25),
                        f'{mod.label}: invalid REL24 branch at {dst:08X}')
                word = u32(mod.data, current.file_offset + offset)
                require(word >> 26 == 18 and not word & 2, f'{mod.label}: REL24 not relative branch at {dst:08X}')
            if kind == 1 and address_writes is not None:
                require(dst not in address_writes, f'{mod.label}: duplicate ADDR32 write at {dst:08X}')
                address_writes[dst] = target
            if selected_writes is not None and dst in selected_writes:
                require(selected_writes[dst] is None, f'{mod.label}: duplicate relocation at {dst:08X}')
                selected_writes[dst] = (kind, target)
            counts[kind] += 1
        require(stopped, f'{mod.label}: unterminated relocation stream')
    return counts


def audit_code(code, *, selected_writes=None, report=True):
    dol = (code / 'main.dol').read_bytes()
    sections = read_dol(dol)
    modules = {}
    for name, layout in zip(MODULES, E2_LAYOUT):
        mod = read_rel((code / (name + '.rel')).read_bytes(), layout[0], name)
        require(mod.module_id not in modules and mod.module_id != 0, f'{name}: duplicate/invalid module id')
        require(mod.resident_end == layout[0] + layout[4] and mod.prolog == layout[0] + layout[1],
                f'{name}: resident/prolog layout differs')
        modules[mod.module_id] = mod
        sections.extend(s for s in mod.sections if s.size)
    ordered = sorted(modules.values(), key=lambda m: m.base)
    for first, second in zip(ordered, ordered[1:]):
        require(first.resident_end <= second.base, 'overlapping REL resident images')
    address_writes = {}
    for mod in ordered:
        counts = audit_relocations(mod, modules, sections, address_writes, selected_writes)
        if report:
            print(f'{mod.label}: {sum(counts.values())} relocation writes verified structurally ' +
                  ', '.join(f'type {k}={v}' for k, v in sorted(counts.items())))
    return sections, dol, ordered, address_writes


def relocated_bss_address(mod, writes, high, low, register, low_opcode=14):
    """Read the address used by a relocated lis/addi or lis/lwz pair."""
    for address, opcode in ((high, 0x3C000000 | register << 21),
                            (low, low_opcode << 26 | register << 21 | register << 16)):
        section = section_at(mod.sections, address, 4)
        require(section is not None and section.executable and section.file_offset is not None,
                f'{mod.label}: state address load is outside code at {address:08X}')
        word = u32(mod.data, section.file_offset + address - section.address)
        require(word & 0xFFFF0000 == opcode,
                f'{mod.label}: unexpected state address instruction at {address:08X}')
    hi, lo = writes.get(high + 2), writes.get(low + 2)
    require(hi is not None and lo is not None and (hi[0], lo[0]) == (6, 4) and hi[1] == lo[1],
            f'{mod.label}: state address relocations disagree at {high:08X}/{low:08X}')
    target = hi[1]
    bss = section_at(mod.sections, target, 4)
    require(bss is not None and bss.file_offset is None and not bss.executable and target % 4 == 0,
            f'{mod.label}: relocated state address {target:08X} is outside BSS')
    return target


# PAL symbol, E2 lis, E2 low instruction, register, low opcode. These are
# original d_basesNP relocation sites for every distinct native reference in
# the previously incorrect range. The last entry is a load of a global pointer,
# not a state ID. The 8 character-selection entries replace scattered literals.
BASES_BSS_ANCHORS = (
    (0x80990D28, 0x8077AE5C, 0x8077AE68, 4, 14),
    (0x80990CC8, 0x8077B064, 0x8077B068, 31, 14),
    (0x809A1A78, 0x8092FC50, 0x8092FC54, 31, 14),
    (0x809A0BE8, 0x80918B14, 0x80918B18, 6, 14),
    (0x80993C20, 0x807A1148, 0x807A1158, 4, 14),
    (0x80993E60, 0x807A1638, 0x807A1644, 4, 14),
    (0x80993D20, 0x807A16C8, 0x807A16D4, 4, 14),
    (0x80994AA8, 0x807AC7C4, 0x807AC7C8, 31, 14),
    (0x80993DA0, 0x807A1C44, 0x807A1C50, 4, 14),
    (0x80993E20, 0x807A1D10, 0x807A1D1C, 4, 14),
    (0x809A0E78, 0x80919170, 0x8091917C, 4, 14),
    (0x809930B8, 0x80797784, 0x80797788, 4, 14),
    (0x8099FDFC, 0x808DC334, 0x808DC338, 3, 32),
)


def audit_e2_bases_bss_map(amap, code, *, report=True):
    """Fail if the bounded map disagrees with real E2 layout or relocation anchors.

    Anchor and layout evidence is not a proof of every cross-version symbol.
    In particular the original P1 and E1 RELs are needed for independent
    exhaustive correspondence checks.
    """
    writes = {address + 2: None for _, high, low, _, _ in BASES_BSS_ANCHORS
              for address in (high, low)}
    _, _, modules, _ = audit_code(code, selected_writes=writes, report=False)
    bases = next(mod for mod in modules if mod.label == 'd_basesNP')
    bss = bases.sections[6]
    require(bss.file_offset is None and not bss.executable and
            (bss.address, bss.address + bss.size - 1) == BASES_BSS_E2,
            'E2 d_basesNP BSS section geometry differs')
    remaps = {}
    for p1, high, low, register, opcode in BASES_BSS_ANCHORS:
        target = relocated_bss_address(bases, writes, high, low, register, opcode)
        require(amap.convert(p1, 'P1', 'E2') == target,
                f'E2 d_basesNP BSS map disagrees with relocation for {p1:08X}: {target:08X}')
        remaps[p1] = target
    if report:
        print(f'E2 d_basesNP BSS: {len(remaps)} native references match original relocation operands')
    return remaps


def audit_constructors(amap, sections, dol, modules, address_writes, seeds):
    """Check the actual E2 constructor targets that the runtime must call at boot.

    E2 DOL bounds use the existing runtime PAL constants mapped to E2. REL
    section 2 is the observed constructor table in these four E2 modules.
    This inspects targets only, not constructor bodies or execution.
    """
    def check(label, data, start, size, file_off):
        require(size % 4 == 0, f'{label}: invalid constructor table size')
        n = 0
        for off in range(0, size, 4):
            target = address_writes.get(start + off, u32(data, file_off + off))
            if target in (0, 0xFFFFFFFF):
                continue
            section = section_at(sections, target, 4)
            require(section is not None and section.executable and target % 4 == 0,
                    f'{label}: non-executable constructor target {target:08X}')
            require(target in seeds, f'{label}: missing constructor seed {target:08X}')
            n += 1
        print(f'{label}: {n} non-null constructor entries have executable mapped seeds')
        return n

    start = amap.convert(0x802EDCE0, "P1", "E2")
    end = amap.convert(0x802EDFC0, "P1", "E2")
    require(start is not None and end is not None and end > start, "unmapped DOL constructor table")
    section = section_at(sections, start, end - start)
    require(section is not None and section.file_offset is not None and not section.executable,
            "DOL constructor table is not file-backed data")
    count = check("DOL", dol, start, end-start, section.file_offset + start-section.address)
    for mod in modules:
        require(mod.prolog in seeds, f'{mod.label}: missing REL prolog seed')
        table = mod.sections[2]
        require(table.file_offset is not None and not table.executable, f'{mod.label}: invalid constructor section')
        count += check(mod.label, mod.data, table.address, table.size, table.file_offset)
    print(f'E2 boot coverage: {count} constructor entries and {len(modules)} REL prolog seeds; execution UNVERIFIED')
    return count


def e2_native_call_targets(amap, sections, dol):
    # The texture pool override calls the buffer constructor explicitly. The
    # overridden PPC caller is never walked, and upstream's map omits this target.
    call = amap.convert(0x802D37EC, 'P1', 'E2')
    target = amap.convert(E2_TEXTURE_BUFFER_CTOR_P1, 'P1', 'E2')
    caller_section = section_at(sections, call, 4) if call is not None else None
    target_section = section_at(sections, target, 4) if target is not None else None
    require(caller_section is not None and caller_section.executable and caller_section.file_offset is not None
            and caller_section.label.startswith('DOL:') and call % 4 == 0
            and target_section is not None and target_section.executable and target % 4 == 0,
            'E2 texture buffer constructor call is outside executable sections')
    instr = u32(dol, caller_section.file_offset + call - caller_section.address)
    displacement = instr & 0x03FFFFFC
    if displacement & 0x02000000:
        displacement -= 0x04000000
    require(instr >> 26 == 18 and instr & 3 == 1 and call + displacement == target,
            'E2 texture buffer constructor target disagrees with the original PPC call')
    return {target}


def candidate_map(amap, image, function_map, native_dir):
    """Preserve data symbols for name lookup; report absent/unmapped entries explicitly."""
    sections, dol, modules, address_writes = image
    rows, omitted, counts = [], [], Counter()
    destinations = {}
    for line in function_map.read_text().splitlines():
        if not line.strip() or line.lstrip().startswith('#'):
            continue
        raw = line.split(maxsplit=1)
        src = int(raw[0], 16)
        target = amap.convert(src, 'P1', 'E2')
        if target is None:
            counts['unmapped'] += 1
            omitted.append(f'{src:08X} {raw[1] if len(raw) > 1 else ""}')
            continue
        require(target not in destinations or destinations[target] == src, f'E2 map collision at {target:08X}')
        destinations[target] = src
        section = section_at(sections, target, 4)
        kind = 'absent' if section is None else 'executable' if section.executable and target % 4 == 0 else 'data/BSS'
        counts[kind] += 1
        # Keep upstream symbols even if not executable (the translator treats these as speculative seeds).
        rows.append(f'{target:08X}' + (' ' + raw[1] if len(raw) > 1 else ''))
    hooks = Counter()
    for path in sorted(native_dir.glob('*')):
        if not path.is_file():
            continue
        for pattern in (HOOK_TOKEN, FUNC_TOKEN):
            for match in pattern.finditer(path.read_text(errors='replace')):
                addr = int(match[1], 16)
                if addr < RAM_START:
                    hooks['low-memory'] += 1
                    continue
                target = amap.convert(addr, 'P1', 'E2')
                section = section_at(sections, target, 4) if target is not None else None
                require(section is not None and section.executable and target % 4 == 0,
                        f'{path.name}: E2 hook/function token {addr:08X} is not executable')
                hooks['executable'] += 1
    print('E2 candidate symbols (NOT proven functions): ' + ', '.join(f'{k}={v}' for k,v in sorted(counts.items())))
    for item in omitted:
        print('Unmapped candidate:', item)
    native_call_seeds = e2_native_call_targets(amap, sections, dol) - destinations.keys()
    for target in sorted(native_call_seeds):
        rows.append(f'{target:08X}')
        print(f'E2 candidate seed {target:08X}: verified direct call from the overridden PPC caller')
    print('Native-source hook/function occurrences: ' + ', '.join(f'{k}={v}' for k,v in sorted(hooks.items())))
    audit_constructors(amap, sections, dol, modules, address_writes, set(destinations))
    print('Native hook semantic equivalence: UNVERIFIED (requires reference and runtime tests)')
    return rows
