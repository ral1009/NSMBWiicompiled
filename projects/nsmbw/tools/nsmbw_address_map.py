"""Read NSMBW-Maps/address-map.txt (NSMBW-Updated, by RoadrunnerWMC; originally Ninji and CLF78) and
convert addresses between game versions. Used by the multi-version tools (map_function_map.py, ...).

The file has one [VERSION] block per game version. Each block may "extend" another and then lists
inclusive address ranges of the parent version with a constant offset:
    [E1]
    extend P1
    80000000-800b4600: +0x0
    800b4630-800b463f: -0x20
An address of the parent version inside a range maps to address + offset in this version; an address
in no range has no counterpart (the map is strict on purpose: unmapped means "not portable").
P1 (PAL rev 1, the version this repo is written against) is the root: "80000000-*: +0x0".

    m = AddressMap.load()
    m.convert(0x801D2D60, "P1", "E1")   # -> 0x801D2C20, or None when unmapped
"""
import re
from pathlib import Path

DEFAULT_PATH = Path(__file__).resolve().parents[3] / "NSMBW-Maps" / "address-map.txt"
# The existing P1/E1 resident image sizes and 0x12484-byte BSS give these
# inclusive bounds. E2's actual section 6 is checked against its REL at build
# time. The community E1->E2 rule adds an extra 0x10 within this BSS, but
# the following REL load addresses need the original +0x20 rule.
BASES_BSS_P1 = (0x8098FF18, 0x809A239B)
BASES_BSS_E1 = (0x8098FF38, 0x809A23BB)
BASES_BSS_E2 = (0x8098FF48, 0x809A23CB)
BASES_BSS_WRONG_START_E1 = 0x80990820
BASES_BSS_P2 = (0x8098FF28, 0x809A23AB)
BASES_BSS_J1 = (0x8098F820, 0x809A1CA3)
BASES_BSS_J2 = (0x8098F830, 0x809A1CB3)

_RANGE = re.compile(r"^([0-9A-Fa-f]{8})-([0-9A-Fa-f]{8}|\*):\s*([+-])0x([0-9A-Fa-f]+)")


class AddressMap:
    def __init__(self, parents, ranges):
        self.parents = parents  # version -> parent version (None for the root)
        self.ranges = ranges    # version -> [(start, end, offset)] in parent-version addresses

    @classmethod
    def load(cls, path=DEFAULT_PATH):
        parents, ranges, current = {}, {}, None
        for raw in Path(path).read_text(encoding="utf-8").splitlines():
            line = raw.split("#", 1)[0].strip()
            if not line:
                continue
            m = re.match(r"^\[(\w+)\]$", line)
            if m:
                current = m.group(1)
                parents[current] = None
                ranges[current] = []
                continue
            if line.startswith("extend "):
                parents[current] = line.split()[1]
                continue
            m = _RANGE.match(line)
            if m:
                start = int(m.group(1), 16)
                end = 0xFFFFFFFF if m.group(2) == "*" else int(m.group(2), 16)
                offset = int(m.group(4), 16) * (1 if m.group(3) == "+" else -1)
                ranges[current].append((start, end, offset))
        return cls(parents, ranges)

    def with_e2_bases_bss_correction(self):
        """Return an E2-only overlay; never modify the supplied community map.

        Split the wrong E1->E2 rule at the end of d_basesNP BSS. Accept an
        already corrected map, but fail on unexpected layouts rather than
        silently overwriting an upstream change. The original E2 REL audit
        checks section geometry and representative original relocation operands.
        """
        if self.parents.get("E1") != "P1" or self.parents.get("E2") != "E1":
            raise ValueError("E2 d_basesNP correction requires P1 -> E1 -> E2")

        def check_coverage(version, start, end, allowed):
            cursor = start
            for lo, hi, offset in sorted(self.ranges[version]):
                lo, hi = max(lo, start), min(hi, end)
                if lo > hi:
                    continue
                if lo != cursor or offset not in allowed:
                    raise ValueError(f"Unexpected {version} d_basesNP BSS mapping at {lo:08X}")
                cursor = hi + 1
            if cursor != end + 1:
                raise ValueError(f"Incomplete {version} d_basesNP BSS mapping")

        check_coverage("E1", *BASES_BSS_P1, {0x20})
        start, end = BASES_BSS_E1
        check_coverage("E2", start, BASES_BSS_WRONG_START_E1 - 1, {0x10})
        check_coverage("E2", BASES_BSS_WRONG_START_E1, end, {0x10, 0x20})
        corrected = []
        for lo, hi, offset in self.ranges["E2"]:
            first, last = max(lo, start), min(hi, end)
            if first > last:
                corrected.append((lo, hi, offset))
                continue
            if lo < first:
                corrected.append((lo, first - 1, offset))
            corrected.append((first, last, 0x10))
            if last < hi:
                corrected.append((last + 1, hi, offset))
        # Coalesce only contiguous ranges with identical offsets.
        merged = []
        for lo, hi, offset in corrected:
            if merged and merged[-1][1] + 1 == lo and merged[-1][2] == offset:
                merged[-1] = (merged[-1][0], hi, offset)
            else:
                merged.append((lo, hi, offset))
        return AddressMap(dict(self.parents), {**self.ranges, "E2": merged})

    def with_j1_bases_bss_correction(self):
        """Bounded correction verified against the original J1 section and relocations."""
        if self.parents.get("J1") != "P1":
            raise ValueError("Unexpected J1 map ancestry")
        lo, hi = BASES_BSS_P1
        delta = BASES_BSS_J1[0] - lo
        ranges = sorted(self.ranges["J1"])
        covered = [(max(a, lo), min(b, hi), d) for a,b,d in ranges if a <= hi and b >= lo]
        expected = [(lo, 0x809907F7, -0x6F8), (0x80990800, hi, -0x700)]
        if covered not in (expected, [(lo,hi,delta)]):
            raise ValueError("Unexpected J1 d_basesNP BSS rules; inspect original RELs")
        out = []
        for a,b,d in ranges:
            if b < lo or a > hi:
                out.append((a,b,d))
            else:
                if a < lo: out.append((a,lo-1,d))
                if b > hi: out.append((hi+1,b,d))
        out.append((lo,hi,delta))
        # Flatten J2 against the unmodified parent before replacing J1, so its
        # established map and separate correction are not affected.
        parents, all_ranges = dict(self.parents), dict(self.ranges)
        if parents.get("J2") == "J1":
            all_ranges["J2"] = self.ranges_from_root("J2")
            parents["J2"] = "P1"
        all_ranges["J1"] = sorted(out)
        return AddressMap(parents, all_ranges)

    def with_j2_bases_bss_correction(self):
        """J2-only P1-relative overlay from original REL section geometry.

        J1 is deliberately left unchanged until its own dump is audited. The
        pinned map has an 8-byte hole and an 8-byte excess offset inside J2 BSS.
        Fail on unexpected source rules, and preserve all non-BSS gaps.
        """
        if self._chain("J2") not in (["J2", "J1", "P1"], ["J2", "P1"]):
            raise ValueError("Unexpected J2 map ancestry")
        lo, hi = BASES_BSS_P1
        delta = BASES_BSS_J2[0] - lo
        ranges = sorted(self.ranges_from_root("J2"))
        covered = [(max(a, lo), min(b, hi), d) for a,b,d in ranges if a <= hi and b >= lo]
        expected = [(lo, 0x809907F7, -0x6E8), (0x80990800, hi, -0x6E0)]
        if covered != expected and covered != [(lo, hi, delta)]:
            raise ValueError("Unexpected J2 d_basesNP BSS rules; inspect original RELs")
        out = []
        for a,b,d in ranges:
            if b < lo or a > hi:
                out.append((a,b,d))
            else:
                if a < lo: out.append((a,lo-1,d))
                if b > hi: out.append((hi+1,b,d))
        out.append((lo,hi,delta))
        return AddressMap({**self.parents, "J2": "P1"}, {**self.ranges, "J2": sorted(out)})

    def with_p2_bases_bss_correction(self):
        """Bounded P2-only overlay, verified against both original PAL RELs."""
        if self.parents.get("P2") != "P1":
            raise ValueError("Unexpected P2 map ancestry")
        lo, hi = BASES_BSS_P1
        delta = BASES_BSS_P2[0] - lo
        ranges = sorted(self.ranges["P2"])
        covered = [(max(a, lo), min(b, hi), d) for a,b,d in ranges if a <= hi and b >= lo]
        expected = [(lo, 0x809907FF, 0x10), (0x80990800, hi, 0x20)]
        if covered != expected and covered != [(lo, hi, delta)]:
            raise ValueError("Unexpected P2 d_basesNP BSS rules; inspect original RELs")
        out = []
        for a,b,d in ranges:
            if b < lo or a > hi:
                out.append((a,b,d))
            else:
                if a < lo: out.append((a,lo-1,d))
                if b > hi: out.append((hi+1,b,d))
        out.append((lo,hi,delta))
        return AddressMap(dict(self.parents), {**self.ranges, "P2": sorted(out)})

    def _down(self, addr, version):
        """Parent-version address -> `version` address, or None."""
        for start, end, offset in self.ranges[version]:
            if start <= addr <= end:
                return addr + offset
        return None

    def _up(self, addr, version):
        """`version` address -> parent-version address, or None (inverse of _down)."""
        hits = [a - o for s, e, o in self.ranges[version] for a in [addr] if s <= a - o <= e]
        return hits[0] if len(hits) == 1 else None

    def _chain(self, version):
        chain = [version]
        while self.parents[chain[-1]] is not None:
            chain.append(self.parents[chain[-1]])
        return chain  # version, parent, ..., root

    def ranges_from_root(self, version, root="P1"):
        """Compose parent-relative ranges into root-relative ranges, preserving gaps.

        A range may split at a child boundary or move by a negative offset. Never
        fill gaps by assuming identity: an absent counterpart must stay absent.
        """
        chain = self._chain(version)
        if chain[-1] != root:
            raise ValueError(f"{version} does not descend from {root}")
        if version == root:
            return list(self.ranges[root])
        current = list(self.ranges[chain[-2]])
        for child in reversed(chain[:-2]):
            composed = []
            for start, end, offset in current:
                for cstart, cend, coffset in self.ranges[child]:
                    lo = max(start, cstart - offset)
                    hi = min(end, cend - offset)
                    if lo <= hi:
                        composed.append((lo, hi, offset + coffset))
            current = composed
        return current

    def convert(self, addr, src, dst):
        if src == dst:
            return addr
        a = addr
        for v in self._chain(src)[:-1]:  # up to the root
            a = self._up(a, v)
            if a is None:
                return None
        for v in reversed(self._chain(dst)[:-1]):  # down from the root
            a = self._down(a, v)
            if a is None:
                return None
        return a
