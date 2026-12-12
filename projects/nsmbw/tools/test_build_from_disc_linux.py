"""Disc-free tests for the native build driver (no dotnet, SDL or game required)."""
import tempfile
from pathlib import Path
import unittest
from unittest.mock import patch

import build_from_disc_linux as build


class BuildDriverTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="nsmbw-driver-")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)

    def fixture(self, version="P1", revision=1):
        disc = self.root / "disc with spaces" / "DATA"
        (disc / "sys").mkdir(parents=True, exist_ok=True)
        (disc / "files/rels").mkdir(parents=True, exist_ok=True)
        (disc / "sys/boot.bin").write_bytes(build.IDS[version] + bytes((0, revision)))
        (disc / "sys/main.dol").write_bytes(b"fixture dol")
        for name in build.MODULES:
            # Minimal valid LZ11 stream: one literal byte, no real game code.
            (disc / "files/rels" / (name + ".rel.LZ")).write_bytes(b"\x11\x01\x00\x00\x00A")
        return disc

    def test_disc_validation_and_data_parent(self):
        disc = self.fixture()
        self.assertEqual(build.disc_root(disc, "P1"), disc)
        self.assertEqual(build.disc_root(disc.parent, "P1"), disc)
        with self.assertRaisesRegex(ValueError, "Expected E1"):
            build.disc_root(disc, "E1")
        self.fixture(revision=2)
        with self.assertRaisesRegex(ValueError, "revision 1"):
            build.disc_root(disc, "P1")

    def test_missing_code_rejected(self):
        disc = self.fixture()
        (disc / "files/rels/d_profileNP.rel.LZ").unlink()
        with self.assertRaisesRegex(ValueError, "Missing/empty game code"):
            build.disc_root(disc, "P1")

    def test_unpack_and_preserve_existing_files(self):
        disc = self.fixture()
        dest = self.root / "reference code"
        build.import_code(disc, dest, "P1")
        self.assertEqual((dest / "wiimj2d.dol").read_bytes(), b"fixture dol")
        self.assertEqual((dest / "d_profileNP.rel").read_bytes(), b"A")
        build.import_code(disc, dest, "P1")
        (dest / "d_profileNP.rel").write_bytes(b"existing different code")
        with self.assertRaisesRegex(ValueError, "Existing game code differs"):
            build.import_code(disc, dest, "P1")
        self.assertEqual((dest / "d_profileNP.rel").read_bytes(), b"existing different code")

    def check_translation(self, version, experimental_e2=False):
        calls = []
        suffix = "E2-candidate" if experimental_e2 else version
        generated = self.root / ("generated_nsmbw" if version == "P1" else f"generated_nsmbw-{suffix}")
        def fake_run(*args):
            calls.append(args)
            if "generate-nsmbw-data-init" in args:
                generated.mkdir(parents=True)
                (generated / "RuntimeConfig.h").write_text("fixture")
        with patch.object(build, "ROOT", self.root), patch.object(build, "run", fake_run):
            build.translate(version, 2, experimental_e2)
        translates = [a for a in calls if "translate-recursive" in a]
        self.assertEqual(len(translates), 5)
        self.assertEqual([a[a.index("translate-recursive") + 1] for a in translates],
                         ["0x80004050", *build.ENTRIES[version]])
        for a in translates:
            rels = a[a.index("--rel-projects") + 1].split(",")
            self.assertEqual(len(rels), 4)
            for rel, name in zip(rels, build.MODULES):
                self.assertTrue(rel.endswith(f"nsmbw-{name}.yml"))
            self.assertIn("--prune-stale", a)
            metadata = a[a.index("--output-metadata") + 1]
            self.assertIn(f"nsmbw-{suffix}" if version != "P1" else "nsmbw", str(metadata))
        if experimental_e2:
            self.assertFalse((self.root / "generated_nsmbw-E2").exists())
            self.assertTrue(all("generated_nsmbw-E2-candidate" in str(a[a.index("--project", a.index("translate-recursive")) + 1])
                                for a in translates))
        self.assertEqual((generated / "generated/RuntimeConfig.h").read_text(), "fixture")
        self.assertIn("emit-nsmbw-build-shards", calls[-1])
        self.assertEqual(calls[-1][calls[-1].index("--out") + 1], generated / "build_shards")

    def test_pal_translation_graph(self):
        self.check_translation("P1")

    def test_usa_translation_graph(self):
        self.check_translation("E1")

    def test_usa_revision_two_translation_graph(self):
        self.check_translation("E2")

    def test_experimental_usa_revision_two_uses_isolated_translation_graph(self):
        self.check_translation("E2", experimental_e2=True)

    def test_usa_revisions_are_distinct(self):
        disc = self.fixture("E2", revision=2)
        self.assertEqual(build.disc_root(disc, "E2"), disc)
        with self.assertRaisesRegex(ValueError, "Expected E1"):
            build.disc_root(disc, "E1")
        self.fixture("E1", revision=1)
        with self.assertRaisesRegex(ValueError, "Expected E2"):
            build.disc_root(disc, "E2")

    def test_p2_translation_graph(self):
        self.check_translation("P2")

    def test_pal_revisions_are_distinct(self):
        disc = self.fixture("P2", revision=2)
        self.assertEqual(build.disc_root(disc, "P2"), disc)
        with self.assertRaisesRegex(ValueError, "Expected P1"):
            build.disc_root(disc, "P1")
        self.fixture("P1", revision=1)
        with self.assertRaisesRegex(ValueError, "Expected P2"):
            build.disc_root(disc, "P2")

    def test_j2_translation_graph(self):
        self.check_translation("J2")

    def test_japanese_revision_identity(self):
        disc = self.fixture("J2", revision=2)
        self.assertEqual(build.disc_root(disc, "J2"), disc)
        with self.assertRaisesRegex(ValueError, "Expected E2"):
            build.disc_root(disc, "E2")
        self.fixture("J2", revision=1)
        with self.assertRaisesRegex(ValueError, "revision 2"):
            build.disc_root(disc, "J2")

    def test_j1_translation_graph_and_identity(self):
        self.check_translation("J1")
        disc = self.fixture("J1", revision=1)
        self.assertEqual(build.disc_root(disc, "J1"), disc)
        with self.assertRaisesRegex(ValueError, "Expected J2"):
            build.disc_root(disc, "J2")

    def test_rvz_import_uses_pinned_tool_and_validates_identity(self):
        import hashlib
        image = self.root / "disc with spaces.RVZ"
        image.write_bytes(b"RVZ\x01fixture")
        tool = self.root / "nodtool"
        tool.write_bytes(b"fixture tool"); tool.chmod(0o755)
        disc = self.fixture("J1", revision=1)
        def extract(*args):
            import shutil
            self.assertEqual(args[:4], (tool, "extract", "-q", image))
            shutil.copytree(disc, args[4], dirs_exist_ok=True)
        with patch.object(build, "NODTOOL_SHA256", hashlib.sha256(tool.read_bytes()).hexdigest()), patch.object(build, "run", extract):
            result = build.resolve_disc(image, "J1", self.root, tool)
            self.assertEqual((result / "sys/boot.bin").read_bytes(), b"SMNJ01\x00\x01")
            with self.assertRaisesRegex(ValueError, "Expected J2"):
                build.resolve_disc(image, "J2", self.root, tool)
        with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
            build.resolve_disc(image, "J1", self.root, tool)
        image.write_bytes(b"bad header")
        with self.assertRaisesRegex(ValueError, "Invalid RVZ header"):
            build.resolve_disc(image, "J1", self.root, tool)

    def test_failed_translation_stops_pipeline(self):
        import subprocess
        with patch.object(build, "ROOT", self.root), patch.object(build, "run", side_effect=subprocess.CalledProcessError(1, "dotnet")) as runner:
            with self.assertRaises(subprocess.CalledProcessError):
                build.translate("P1", 1)
        self.assertEqual(runner.call_count, 1)
        self.assertFalse((self.root / "generated_nsmbw").exists())


if __name__ == "__main__":
    unittest.main()
