"""Disc-free orchestration tests; stub toolchain, not a native game build.
Run as an ordinary user: python3 projects/nsmbw/tools/test_root_linux_builder.py
"""
import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest

SOURCE = pathlib.Path(__file__).resolve().parents[3] / 'build_nsmbw_linux.sh'

@unittest.skipIf(os.geteuid() == 0, 'run as a non-root user')
class BuilderTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix='nsmbw-builder-')
        self.addCleanup(self.tmp.cleanup)
        self.root = pathlib.Path(self.tmp.name)
        self.bin = self.root / 'mock-bin'; self.bin.mkdir()
        self.trace = self.root / 'trace.txt'
        self.env = dict(os.environ, PATH=str(self.bin)+':'+os.environ['PATH'], TRACE=str(self.trace), NSMBW_ALLOW_CROSS_ISA='1')
        shutil.copy2(SOURCE, self.root / SOURCE.name)
        for name in ('runtime/CMakeLists.txt', 'translator/src/Translator.Cli/.keep', 'aurora-main/.keep', 'NSMBW-Maps/address-map.txt'):
            self.write(name, 'fixture')
        self.write('projects/nsmbw/tools/build_from_disc_linux.py', '''from pathlib import Path
import os,sys
# --experimental-e2

def disc_root(path, version):
    assert version == 'E2'
    return path.resolve()
if __name__ == '__main__':
    with open(os.environ['TRACE'], 'a') as f: f.write('driver ' + ' '.join(sys.argv[1:]) + '\\n')
''')
        self.write('projects/nsmbw/tools/gen_version_tables.py', '''import os,sys
with open(os.environ['TRACE'], 'a') as f: f.write('version tables ' + ' '.join(sys.argv[1:]) + '\\n')
''')
        self.write('projects/nsmbw/tools/build_nsmbw_linux.sh', '''#!/bin/bash
set -e
printf 'build %s\\n' "$*" >> "$TRACE"
mkdir -p "$1"
touch "$1/NSMBW_EXPERIMENTAL_E2.txt"
printf '#!/bin/sh\\nexit 0\\n' > "$1/NSMBWCompiled"
chmod +x "$1/NSMBWCompiled"
case "$*" in *MKW_HOST_ISA=v2*) touch "$1/NSMBWCompiled-E2-compat.so";; *) touch "$1/NSMBWCompiled-E2.so";; esac
''')
        self.disc = self.root/'Disc (USA Rev 2)'; self.disc.mkdir()
        for name, code in {
            'dpkg-query':'echo "install ok installed"',
            'cmake':'echo "cmake version 3.31.0"',
            'git':'echo e93c976f9d99ee213f64d2f271aa28d7579fccac',
            'dotnet':'echo 8.0.428',
            'awk':'''if [[ "$*" == *'/proc/cpuinfo'* ]]; then echo ' pni ssse3 sse4_1 sse4_2 popcnt cx16 lahf_lm avx avx2 fma bmi1 bmi2 f16c movbe abm xsave '; else /usr/bin/awk "$@"; fi''',
            **{name:'exit 0' for name in ('clang','clang++','ld.lld','ninja','curl','file','readelf','ldd')}
        }.items():
            p = self.bin / name; p.write_text('#!/bin/bash\n'+code+'\n'); p.chmod(0o755)
    def write(self, name, content):
        p=self.root/name; p.parent.mkdir(parents=True, exist_ok=True); p.write_text(content)
    def run_builder(self, *args, stdin=''):
        return subprocess.run(['bash', str(self.root/SOURCE.name), *args], env=self.env, cwd=self.root,
                              input=stdin, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=20)
    def test_both_translate_once_vendor_pic_and_distinct_outputs(self):
        p=self.run_builder('--isa','both','--no-launch',str(self.disc)); self.assertEqual(p.returncode,0,p.stdout)
        lines=self.trace.read_text().splitlines()
        self.assertEqual(sum('--translate-only' in line for line in lines),1)
        builds=[line for line in lines if line.startswith('build ')]
        self.assertEqual(len(builds),2)
        for isa,line in zip(('v2','v3'),builds):
            for arg in (f'-DMKW_HOST_ISA={isa}', f'candidate-{isa}', '-DAURORA_SDL3_PROVIDER=vendor', '-DCMAKE_POSITION_INDEPENDENT_CODE=ON', '-DMKW_TRANSLATED_COMPILE_JOBS=1'):
                self.assertIn(arg,line)
    def test_dragged_quoted_directory_default_v2(self):
        p=self.run_builder('--no-launch',stdin=f"\n'{self.disc}' \n"); self.assertEqual(p.returncode,0,p.stdout)
        self.assertIn('MKW_HOST_ISA=v2',self.trace.read_text())
    def test_reuse_missing_fails(self):
        p=self.run_builder('--isa','v2','--reuse-translated','--no-launch',str(self.disc)); self.assertNotEqual(p.returncode,0); self.assertIn('rerun without --reuse-translated',p.stdout)
    def test_reuse_complete_skips_translation(self):
        for name in ('UNVERIFIED_CANDIDATE.txt','build_shards/shards.cmake','generated/RuntimeConfig.h','data_sections_init.cpp','guest_symbol_table.cpp'):
            self.write('generated_nsmbw-E2-candidate/'+name,'fixture')
        for name in ('main.dol','d_profileNP.rel','d_basesNP.rel','d_enemiesNP.rel','d_en_bossNP.rel','function_map.candidate.txt'):
            self.write('NSMBW-Versions/E2/'+name,'fixture')
        p=self.run_builder('--isa','v2','--reuse-translated','--no-launch',str(self.disc)); self.assertEqual(p.returncode,0,p.stdout)
        trace = self.trace.read_text()
        self.assertIn('--import-only', trace)
        self.assertIn('version tables E2 --candidate-map', trace)
        self.assertNotIn('--translate-only', trace)
    def test_invalid_target_and_path(self):
        for args in (('--isa','bad'),('--isa','v2',str(self.root/'missing')),('--isa','v2','--unexpected')):
            p=self.run_builder(*args); self.assertNotEqual(p.returncode,0,p.stdout)
        self.assertFalse(self.trace.exists())
    def test_bad_rvz_header(self):
        self.write('bad.rvz','wrong')
        p=self.run_builder('--isa','v2',str(self.root/'bad.rvz')); self.assertNotEqual(p.returncode,0); self.assertIn('Invalid RVZ header',p.stdout)
    def test_bad_wbfs_header(self):
        self.write('bad.wbfs','wrong')
        p=self.run_builder('--isa','v2',str(self.root/'bad.wbfs')); self.assertNotEqual(p.returncode,0); self.assertIn('Invalid WBFS header',p.stdout)

if __name__ == '__main__': unittest.main(verbosity=2)
