import unittest
from collections import Counter
from audit_k_code import correspondences, exact_observed_targets
import test_build_from_disc_linux
from build_from_disc_linux import disc_root
import subprocess, sys, tempfile
from k_address_map import replace_interval, observed_forward, ALIASES
from package_nsmbw_linux import stage
from audit_k_native_calls import branch_target
from audit_k_legacy_ipc import immediate_branch, original_references
from audit_k_gx_sda import sda2_lwz_target
from audit_k_scene_profiles import immediate, sda_target
from audit_e2_code import Section
import struct
from pathlib import Path

class KoreanAuditTests(unittest.TestCase):
    def test_point_evidence_and_extra_sites(self):
        counts,bss,targets,extra = correspondences({1:(4,100),2:(6,100),3:(4,101)}, {11:(4,210),12:(6,210),13:(4,201),14:(4,209)}, lambda a:a+10 if a<100 else a+100,(100,101))
        self.assertEqual(counts, Counter({'target-different':2,'match':1}))
        self.assertEqual(bss,counts)
        self.assertEqual(exact_observed_targets(targets,(200,220)),{100:210,101:201})
        self.assertEqual(extra,{14})
    def test_conflicting_or_ambiguous_targets_rejected(self):
        for targets in ({1:{20:1,21:1}}, {1:{20:1},2:{20:1}}, {1:{30:1}}):
            with self.assertRaises(ValueError): exact_observed_targets(targets,(20,29))
    def test_exact_aliases_and_bounded_gaps(self):
        self.assertEqual(observed_forward({s:{d:2} for s,d in ALIASES.items()},(0x80999000,0x8099FFFF)),ALIASES)
        self.assertEqual(replace_interval([(1,10,2)],(4,7),[(5,5,10)]),[(1,3,2),(5,5,10),(8,10,2)])
        with self.assertRaises(ValueError): replace_interval([(1,10,2)],(4,7),[(3,5,10)])
        with self.assertRaises(ValueError): observed_forward({1:{20:1},2:{20:1}},(20,29))
    def test_original_linked_branch_decode(self):
        class Image:
            def word(self, site): return {0x1000:0x48000011, 0x1010:0x4BFFFFF1, 0x1020:0x48000010, 0x1030:0x48001003}.get(site)
        img=Image()
        self.assertEqual(branch_target(0x1000,{},img),0x1010)
        self.assertEqual(branch_target(0x1010,{},img),0x1000)
        self.assertIsNone(branch_target(0x1020,{},img))
        self.assertEqual(branch_target(0x1030,{},img),0x1000)
        self.assertEqual(branch_target(0x1000,{0x1000:(10,0x2000)},img),0x2000)
        self.assertIsNone(branch_target(0x1000,{0x1000:(4,0x2000)},img))
    def test_legacy_ipc_static_reference_scan(self):
        self.assertEqual(immediate_branch(0x48000010, 0x1000), 0x1010)
        self.assertEqual(immediate_branch(0x4bfffff1, 0x1010), 0x1000)
        self.assertEqual(immediate_branch(0x4182fffC, 0x1010), 0x100c)
        self.assertEqual(immediate_branch(0x48001003, 0x2000), 0x1000)
        self.assertIsNone(immediate_branch(0x4e800020, 0x1000))
        data = struct.pack('>IIII', 0x48000010, 0x4182000c, 0x1010, 0x48000004)
        sections = [Section(0x1000,8,True,0,'text'), Section(0x1008,8,False,8,'data')]
        self.assertEqual(original_references(data,0x1010,sections),(2,1))
        self.assertEqual(original_references(data,0x2000,sections),(0,0))
    def test_gx_sda2_load(self):
        self.assertEqual(sda2_lwz_target(0x8062b108,0x80433360),0x8042e468)
        self.assertEqual(sda2_lwz_target(0x8062b110,0x8043fd20),0x8043ae30)
        with self.assertRaises(ValueError): sda2_lwz_target(0x8063b110,0x8043fd20)
    def test_k_scene_profile_operands(self):
        self.assertEqual(immediate(0x280302f0,0x28030000),0x2f0)
        self.assertEqual(immediate(0x388002f0,0x38800000),0x2f0)
        self.assertEqual(sda_target(0xa06d9090,0xa06d0000,0x8043c380),0x80435410)
        with self.assertRaises(ValueError): immediate(0x280002f0,0x28030000)
        with self.assertRaises(ValueError): sda_target(0xa06c9090,0xa06d0000,0x8043c380)
    def test_k_packaging_guard(self):
        for name in ("K_TRANSLATION_RESEARCH.txt", "NSMBW_EXPERIMENTAL_K.txt", "NSMBWCompiled-K.so", "NSMBWCompiled-K-compat.so"):
            with tempfile.TemporaryDirectory() as tmp:
                p=Path(tmp); (p/name).touch()
                with self.assertRaisesRegex(ValueError,"K research outputs"): stage(p,p/"app")
    @unittest.skipUnless(sys.platform.startswith('linux'), 'build_from_disc_linux.py stops on non-Linux hosts before its gates')
    def test_k_translation_gate(self):
        result = subprocess.run([sys.executable,str(Path(__file__).with_name('build_from_disc_linux.py')),'unused','--version','K'],capture_output=True,text=True)
        self.assertNotEqual(result.returncode,0)
        self.assertIn('K is import/translation only',result.stderr)
    @unittest.skipUnless(sys.platform.startswith('linux'), 'build_from_disc_linux.py stops on non-Linux hosts before its gates')
    def test_private_k_gate_requires_reference(self):
        driver=str(Path(__file__).with_name("build_from_disc_linux.py"))
        for args, msg in [(["--version","K","--experimental-k"],"requires --p2-disc"),(["--version","P2","--experimental-k"],"requires K translation")]:
            result=subprocess.run([sys.executable,driver,"unused",*args],capture_output=True,text=True)
            self.assertNotEqual(result.returncode,0)
            self.assertIn(msg,result.stderr)
    def test_k_revision_identity(self):
        fixture=test_build_from_disc_linux.BuildDriverTests(); fixture.setUp()
        try:
            disc=fixture.fixture('K',0)
            self.assertEqual(disc_root(disc,'K'),disc)
            with self.assertRaises(ValueError): disc_root(disc,'P2')
            fixture.fixture('K',1)
            with self.assertRaises(ValueError): disc_root(disc,'K')
        finally: fixture.doCleanups()

if __name__=='__main__': unittest.main()
