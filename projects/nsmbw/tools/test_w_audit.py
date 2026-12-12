"""Disc-free W identity, gate, layout, packaging and map-overlay regressions."""
import unittest,tempfile,subprocess,sys
from pathlib import Path
from collections import Counter
from w_address_map import W_LAYOUT,W_SDA,K_BASES
from k_address_map import replace_interval
from audit_k_code import correspondences
from build_from_disc_linux import disc_root,ENTRIES
from package_nsmbw_linux import stage
import test_build_from_disc_linux

class WTests(unittest.TestCase):
    def test_w_header(self):
        f=test_build_from_disc_linux.BuildDriverTests(); f.setUp()
        try:
            d=f.fixture('W',0); self.assertEqual(disc_root(d,'W'),d)
            with self.assertRaises(ValueError): disc_root(d,'K')
            f.fixture('W',1)
            with self.assertRaises(ValueError): disc_root(d,'W')
        finally:f.doCleanups()
    def test_w_prologs(self):
        self.assertEqual(tuple(int(x,16) for x in ENTRIES['W']),tuple(x[2] for x in W_LAYOUT))
        self.assertEqual(W_SDA,(0x8043A780,0x8043E120))
        for a,b in zip(W_LAYOUT,W_LAYOUT[1:]): self.assertLessEqual(a[1]+a[4],b[1])
    @unittest.skipUnless(sys.platform.startswith('linux'), 'build_from_disc_linux.py stops on non-Linux hosts before its gates')
    def test_w_gate(self):
        driver=str(Path(__file__).with_name('build_from_disc_linux.py'))
        for args,msg in [(['--version','W'],'W is import/translation only'),(['--version','W','--experimental-w'],'requires --p2-disc and --k-disc'),(['--version','K','--experimental-w'],'requires W translation')]:
            p=subprocess.run([sys.executable,driver,'unused',*args],capture_output=True,text=True)
            self.assertNotEqual(p.returncode,0);self.assertIn(msg,p.stderr)
    def test_w_packaging(self):
        for name in ('W_TRANSLATION_RESEARCH.txt','NSMBW_EXPERIMENTAL_W.txt','NSMBWCompiled-W.so','NSMBWCompiled-W-compat.so'):
            with tempfile.TemporaryDirectory() as t:
                p=Path(t);(p/name).touch()
                with self.assertRaisesRegex(ValueError,'W research outputs'): stage(p,p/'app')
    def test_w_graph(self):
        f=test_build_from_disc_linux.BuildDriverTests(); f.setUp()
        try:f.check_translation('W')
        finally:f.doCleanups()
    def test_w_bounded_correction(self):
        lo,hi=K_BASES
        raw=[(lo-2,0x809957df,-0x90),(0x809957e0,hi+3,-0x80)]
        self.assertEqual(replace_interval(raw,K_BASES,[(lo,hi,-0x90)]),[(lo-2,lo-1,-0x90),(lo,hi,-0x90),(hi+1,hi+3,-0x80)])
        counts,bs,points,extra=correspondences({10:(1,lo),12:(1,hi)},{10:(1,lo-0x90),12:(1,hi-0x90)},lambda a:a if a<lo else a-0x90,K_BASES)
        self.assertEqual(bs,Counter({'match':2})); self.assertFalse(extra)

if __name__=='__main__':unittest.main()
