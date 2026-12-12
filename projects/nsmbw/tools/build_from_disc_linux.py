#!/usr/bin/env python3
"""Translate a locally dumped NSMBW disc and build the existing native Linux target.

No game files are downloaded. Generated game code stays in ignored directories.
The existing translator, native overrides and build helper are used unchanged.
"""
import argparse
import hashlib
import os
from pathlib import Path
import platform
import shutil
import subprocess
import struct
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[3]
TOOLS = ROOT / "projects/nsmbw/tools"
MODULES = ("d_profileNP", "d_basesNP", "d_enemiesNP", "d_en_bossNP")
ENTRIES = {"P1": ("0x807684C0", "0x8076D680", "0x809A2CA0", "0x80B1C920"),
           "E1": ("0x807684C0", "0x8076D680", "0x809A2CC0", "0x80B1C940"),
           "E2": ("0x807685E0", "0x8076D7B0", "0x809A2DD0", "0x80B1CA50"),
           "J1": ("0x807685A0", "0x8076D770", "0x809A2690", "0x80B1C310"),
           "J2": ("0x807685E0", "0x8076D7B0", "0x809A26B0", "0x80B1C330"),
           "P2": ("0x807685E0", "0x8076D7B0", "0x809A2DB0", "0x80B1CA30"),
           "K": ("0x807685A0", "0x8076D770", "0x809A8290", "0x80B21FF0"),
           "W": ("0x807685A0", "0x8076D770", "0x809A8210", "0x80B21F70")}
IDS = {"P1": b"SMNP01", "E1": b"SMNE01", "E2": b"SMNE01", "J1": b"SMNJ01", "J2": b"SMNJ01", "P2": b"SMNP01", "K": b"SMNK01", "W": b"SMNW01"}
REVISIONS = {"P1": 1, "E1": 1, "E2": 2, "J1": 1, "J2": 2, "P2": 2, "K": 0, "W": 0}
# E2 evidence: (file load, prolog section file offset, fixed heap bytes, BSS,
# aligned resident image bytes). Unlike the REL file base, the prolog is code.
E2_LAYOUT = (
    (0x80768500, 0xE0, 0x4F84, 0x208, 14992),
    (0x8076D6C0, 0xF0, 0x223168, 0x12484, 2313484),
    (0x809A2CE0, 0xF0, 0x16E780, 0xB4E0, 1546520),
    (0x80B1C960, 0xF0, 0x6D170, 0x487C, 463140),
)


def validate_e2_code(code):
    """Check the E2 assumptions that native overrides depend upon, before translation."""
    from map_function_map import Image, read_init_registers, SDA
    dol = (code / "main.dol").read_bytes()
    img = Image()
    img.add_dol(dol)
    if struct.unpack_from(">I", dol, 0xE0)[0] != 0x80004050 or read_init_registers(img) != SDA["E2"]:
        raise ValueError("E2 DOL entry/SDA registers differ from the verified layout")
    for name, expected, entry in zip(MODULES, E2_LAYOUT, ENTRIES["E2"]):
        base, prolog, fix, bss, resident = expected
        data = (code / (name + ".rel")).read_bytes()
        if len(data) < 0x4C:
            raise ValueError(f"Truncated E2 REL header: {name}")
        count, table = struct.unpack_from(">II", data, 0x0C)
        if not count or table + count * 8 > len(data):
            raise ValueError(f"Invalid E2 REL section table: {name}")
        sections = [struct.unpack_from(">II", data, table + 8*i) for i in range(count)]
        index = data[0x30]
        if index >= count:
            raise ValueError(f"Invalid E2 REL prolog section: {name}")
        off, length = sections[index]
        rel_off = struct.unpack_from(">I", data, 0x34)[0]
        align = struct.unpack_from(">I", data, 0x44)[0] or 0x20
        if not off & 1 or rel_off + 4 > length or align & (align - 1):
            raise ValueError(f"Invalid E2 REL prolog/alignment: {name}")
        end = max(((o & ~1) + n for o, n in sections if o & ~1), default=0)
        if end > len(data):
            raise ValueError(f"Truncated E2 REL section: {name}")
        got_bss = struct.unpack_from(">I", data, 0x20)[0]
        got_fix = struct.unpack_from(">I", data, 0x48)[0]
        got_prolog = (off & ~1) + rel_off
        got_resident = ((end + align - 1) & ~(align - 1)) + got_bss
        if (got_prolog, got_fix, got_bss, got_resident) != (prolog, fix, bss, resident) or base + got_prolog != int(entry, 16):
            raise ValueError(f"E2 REL layout differs from verified assumptions: {name}")
    print("E2 DOL entry/SDA and all four REL layouts match the verified header facts")



def run(*args):
    command = [str(a) for a in args]
    import shlex
    print("+ " + shlex.join(command), flush=True)
    subprocess.run(command, cwd=ROOT, check=True)


def disc_root(path, version):
    path = path.resolve()
    candidates = (path, path / "DATA")
    for candidate in candidates:
        if (candidate / "sys/boot.bin").is_file():
            header = (candidate / "sys/boot.bin").read_bytes()[:8]
            if len(header) != 8 or header[:6] != IDS[version] or header[7] != REVISIONS[version]:
                raise ValueError(f"Expected {version} ({IDS[version].decode()}, revision {REVISIONS[version]}): {candidate}")
            required = [candidate / "sys/main.dol", *(
                candidate / "files/rels" / (name + ".rel.LZ") for name in MODULES)]
            for file in required:
                if not file.is_file() or not file.stat().st_size:
                    raise ValueError(f"Missing/empty game code input: {file}")
            return candidate
    raise ValueError(f"No sys/boot.bin in {path} or its DATA folder")


NODTOOL_SHA256 = "ee8345c004248eb82a86dd0c6068e0fcf3dc75baf68d18fe949bf4589822f5a5"


def resolve_disc(path, version, workspace, nodtool=None):
    """Accept an extracted partition or a local ISO/WBFS/RVZ using pinned nodtool.

    The caller owns a temporary workspace; original images are never changed.
    Disc identity and required code files are checked before importing anything.
    """
    path = path.resolve()
    if not path.is_file():
        return disc_root(path, version)
    suffix = path.suffix.lower()
    if suffix not in (".iso", ".wbfs", ".rvz"):
        raise ValueError("Expected ISO, WBFS, RVZ or an extracted disc directory")
    if suffix in (".wbfs", ".rvz"):
        with path.open("rb") as stream:
            magic = stream.read(4)
        if magic != {".wbfs": b"WBFS", ".rvz": b"RVZ\x01"}[suffix]:
            raise ValueError(f"Invalid {suffix[1:].upper()} header")
    if nodtool is None:
        directory = os.environ.get("NSMBW_OFFLINE_NODTOOL_DIR")
        nodtool = Path(directory) / "nodtool" if directory else ROOT / ".nsmbw-local/tools/nodtool/nodtool"
    nodtool = Path(nodtool).resolve()
    if not nodtool.is_file() or not os.access(nodtool, os.X_OK):
        raise ValueError("Pinned nodtool is required for disc images: pass --nodtool or set NSMBW_OFFLINE_NODTOOL_DIR")
    if hashlib.sha256(nodtool.read_bytes()).hexdigest() != NODTOOL_SHA256:
        raise ValueError("nodtool SHA-256 mismatch")
    destination = Path(tempfile.mkdtemp(prefix=f"{version}-", dir=workspace))
    run(nodtool, "extract", "-q", path, destination)
    return disc_root(destination, version)


def import_code(disc, destination, version):
    """Keep preexisting code files intact; refuse mismatched inputs before copying."""
    with tempfile.TemporaryDirectory(prefix="nsmbw-code-") as temporary:
        temp = Path(temporary)
        run(sys.executable, TOOLS / "unpack_game_code.py", disc, temp)
        pairs = [(temp / "main.dol", destination / ("wiimj2d.dol" if version == "P1" else "main.dol"))]
        pairs.extend((temp / (name + ".rel"), destination / (name + ".rel")) for name in MODULES)
        for source, target in pairs:
            if not source.is_file() or not source.stat().st_size:
                raise ValueError(f"Unpack did not produce {source.name}")
            if target.exists() and target.read_bytes() != source.read_bytes():
                raise ValueError(f"Existing game code differs; move it aside manually: {target}")
        destination.mkdir(parents=True, exist_ok=True)
        for source, target in pairs:
            if not target.exists():
                shutil.copyfile(source, target)


def translate(version, threads, experimental_e2=False):
    build_version = "E2-candidate" if experimental_e2 else version
    generated = ROOT / ("generated_nsmbw" if version == "P1" else f"generated_nsmbw-{build_version}")
    manifests = ROOT / "projects/nsmbw" if version == "P1" else generated / "projects"
    native = ROOT / "projects/nsmbw/native" if version == "P1" else generated / "native_scan"
    suffix = "" if version == "P1" else f"-{build_version}"
    main = manifests / "nsmbw.yml"
    rels = [manifests / f"nsmbw-{name}.yml" for name in MODULES]
    rel_arg = ",".join(str(p.relative_to(ROOT)) for p in rels)
    cli = ROOT / "translator/src/Translator.Cli/Translator.Cli.csproj"
    run("dotnet", "build", cli, "-c", "Release")
    def invoke(*args):
        run("dotnet", "run", "--project", cli, "-c", "Release", "--no-build", "--", *args)
    for name, entry, manifest in zip(("", *MODULES), ("0x80004050", *ENTRIES[version]), (main, *rels)):
        out = ROOT / "build" / ("nsmbw" + suffix + ("-" + name if name else ""))
        invoke("translate-recursive", entry, "--project", manifest, "--rel-projects", rel_arg,
               "--outdir", out / "functions", "--output-metadata", out / "base_translation_output.json",
               "--threads", threads, "--prune-stale")
    invoke("generate-nsmbw-data-init", "--project", main, "--rel-projects", rel_arg,
           "--out", generated / "data_sections_init.cpp", "--runtime-config-out", generated / "RuntimeConfig.h")
    (generated / "generated").mkdir(parents=True, exist_ok=True)
    runtime_config = generated / "RuntimeConfig.h"
    runtime_header = generated / "generated/RuntimeConfig.h"
    if not runtime_header.is_file() or runtime_header.read_bytes() != runtime_config.read_bytes():
        shutil.copy2(runtime_config, runtime_header)
    invoke("emit-nsmbw-build-shards", "--project", main, "--modules-file", manifests / "modules.txt",
           "--native-source-dir", native, "--out", generated / "build_shards")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("disc", type=Path, help="ISO, WBFS, RVZ or extracted data partition (sys/ and files/)")
    parser.add_argument("--nodtool", type=Path, help="Path to the pinned Linux nodtool for disc images")
    parser.add_argument("--version", choices=IDS, default="P1")
    parser.add_argument("--k-disc", type=Path, help="Verified Korean extraction required for W translation")
    parser.add_argument("--p2-disc", type=Path, help="Verified PAL revision 2 extraction required for Korean translation")
    parser.add_argument("--pal-disc", type=Path, help="PAL revision 1 extraction for non-PAL address-map verification")
    parser.add_argument("--experimental-e2", action="store_true",
                        help="Translate/build E2 with structurally checked candidate mappings, for local testing only")
    parser.add_argument("--experimental-k", action="store_true", help="Private K native research build; mapping semantics remain unverified")
    parser.add_argument("--experimental-j1", action="store_true", help="Private J1 native research build; not certified")
    parser.add_argument("--experimental-w", action="store_true", help="Private W native research build; not certified")
    parser.add_argument("--isa", choices=("v2", "v3"), default="v2")
    parser.add_argument("--threads", type=int, default=min(4, os.cpu_count() or 1))
    parser.add_argument("--build-dir", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--translate-only", action="store_true")
    mode.add_argument("--prepare-e2", action="store_true", help="E2 only: audit local code and generate UNVERIFIED candidate tables without PAL or dotnet; no translation/build")
    mode.add_argument("--import-only", action="store_true", help="Stage local game code and validate E2 layout; no translation")
    args = parser.parse_args()
    workspace = tempfile.TemporaryDirectory(prefix="nsmbw-disc-")
    def resolve(path, version):
        return resolve_disc(path, version, workspace.name, args.nodtool)
    try:
        if platform.system() != "Linux" or platform.machine() != "x86_64":
            raise ValueError("Native Linux x86-64 required")
        if args.threads < 1:
            raise ValueError("--threads must be positive")
        if args.experimental_w and (args.version != "W" or args.import_only or args.prepare_e2 or args.experimental_e2 or args.experimental_k):
            raise ValueError("--experimental-w requires W translation or private W build")
        if args.experimental_e2 and (args.version != "E2" or args.pal_disc or args.prepare_e2 or args.import_only):
            raise ValueError("--experimental-e2 is for E2 translation/build without --pal-disc, --prepare-e2 or --import-only")
        if args.experimental_k and (args.version != "K" or args.import_only or args.prepare_e2 or args.experimental_e2):
            raise ValueError("--experimental-k requires K translation or private K build")
        if args.experimental_j1 and (args.version != "J1" or args.import_only or args.prepare_e2 or args.experimental_e2 or args.experimental_k or args.experimental_w):
            raise ValueError("--experimental-j1 requires J1 translation or private J1 build")
        if args.version == "J1" and not (args.import_only or args.translate_only or args.experimental_j1):
            raise ValueError("J1 translation research only; native runtime is not yet verified")
        if args.version == "K" and not (args.import_only or args.translate_only or args.experimental_k):
            raise ValueError("K is import/translation only; Korean native runtime is not yet verified")
        if args.version == "K" and not args.import_only and not args.p2_disc:
            raise ValueError("K translation requires --p2-disc for original P2 verification")
        if args.version == "W" and not (args.import_only or args.translate_only or args.experimental_w):
            raise ValueError("W is import/translation only; W native runtime is not yet verified")
        if args.version == "W" and not args.import_only and not (args.p2_disc and args.k_disc):
            raise ValueError("W translation requires --p2-disc and --k-disc for original reference verification")
        disc = resolve(args.disc, args.version)
        pal_dir = ROOT / "NSMBW-Decomp/original"
        pal_disc = None
        destination = pal_dir if args.version == "P1" else ROOT / f"NSMBW-Versions/{args.version}"
        if args.prepare_e2 and args.version != "E2":
            raise ValueError("--prepare-e2 requires --version E2")
        if args.import_only:
            import_code(disc, destination, args.version)
            if args.version == "E2":
                validate_e2_code(destination)
            print(f"Imported {args.version} game code (not translated): {destination}")
            return
        if args.version != "P1":
            if not (ROOT / "NSMBW-Maps/address-map.txt").is_file():
                raise ValueError("Non-PAL build requires the community NSMBW-Maps/address-map.txt (see docs/BUILDING.md)")
            if args.pal_disc:
                pal_disc = resolve(args.pal_disc, "P1")
            elif not (args.prepare_e2 or args.experimental_e2) and not all(
                    (pal_dir / file).is_file() for file in ("wiimj2d.dol", *(n + ".rel" for n in MODULES))):
                raise ValueError("Non-PAL build requires --pal-disc or existing PAL reference game code")
        tools = [] if args.prepare_e2 else ["dotnet"]
        if not (args.prepare_e2 or args.translate_only):
            tools.extend(("clang", "clang++", "cmake", "ninja", "bash"))
        missing = [tool for tool in tools if not shutil.which(tool)]
        if missing:
            raise ValueError("Missing build tools: " + ", ".join(missing))
        if args.version == "P1":
            import_code(disc, pal_dir, "P1")
        else:
            if pal_disc:
                import_code(pal_disc, pal_dir, "P1")
            import_code(disc, destination, args.version)
            if args.version in ("K", "W"):
                import_code(resolve(args.p2_disc, "P2"), ROOT / "NSMBW-Versions/P2", "P2")
            if args.version == "W":
                import_code(resolve(args.k_disc, "K"), ROOT / "NSMBW-Versions/K", "K")
            if args.version == "E2":
                validate_e2_code(destination)
                from audit_e2_code import audit_code, candidate_map, audit_e2_bases_bss_map
                from nsmbw_address_map import AddressMap
                amap = AddressMap.load(ROOT / "NSMBW-Maps/address-map.txt").with_e2_bases_bss_correction()
                audit_e2_bases_bss_map(amap, destination)
                rows = candidate_map(amap, audit_code(destination),
                                     ROOT / "projects/nsmbw/function_map.txt", ROOT / "projects/nsmbw/native")
            if args.prepare_e2 or args.experimental_e2:
                (destination / "function_map.candidate.txt").write_text("\n".join(rows) + "\n")
                run(sys.executable, TOOLS / "gen_version_tables.py", "E2", "--candidate-map")
                if args.prepare_e2:
                    print("Prepared E2 candidate tables only. No reference proof, translation, native build or gameplay.")
                    return
                print("Experimental E2: translating with structurally checked, reference-unverified mappings.", flush=True)
            else:
                run(sys.executable, TOOLS / "map_function_map.py", args.version, destination, destination / "function_map.txt", "--prove")
                run(sys.executable, TOOLS / "gen_version_tables.py", args.version)
        translate(args.version, args.threads, args.experimental_e2)
        if not args.translate_only:
            build_version = "E2-candidate" if args.experimental_e2 else args.version
            build = (args.build_dir or ROOT / f"build-linux-nsmbw-{build_version}-{args.isa}").resolve()
            experimental = "ON" if args.experimental_e2 else "OFF"
            run("bash", TOOLS / "build_nsmbw_linux.sh", build, f"-DNSMBW_GAME_VERSION={args.version}",
                f"-DMKW_HOST_ISA={args.isa}", f"-DNSMBW_EXPERIMENTAL_E2={experimental}",
                f"-DNSMBW_EXPERIMENTAL_K={'ON' if args.experimental_k else 'OFF'}",
                f"-DNSMBW_EXPERIMENTAL_W={'ON' if args.experimental_w else 'OFF'}",
                f"-DNSMBW_EXPERIMENTAL_J1={'ON' if args.experimental_j1 else 'OFF'}")
            library = build / f"NSMBWCompiled-{args.version}{'-compat' if args.isa == 'v2' else ''}.so"
            if not (build / "NSMBWCompiled").is_file() or not library.is_file():
                raise ValueError("Build completed but expected launcher/game library is missing")
            print(f"Native build ready: {build / 'NSMBWCompiled'}")
    except (ValueError, OSError, struct.error, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Build stopped: {error}\n")
    finally:
        workspace.cleanup()


if __name__ == "__main__":
    main()
