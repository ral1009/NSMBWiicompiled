"""Test the Linux run harness itself, with a stub launcher instead of the game."""
from pathlib import Path
import importlib.util
import os
import subprocess
import sys
import tempfile
import unittest

HARNESS = Path(__file__).with_name("run_nsmbw_linux.py")
spec = importlib.util.spec_from_file_location("run_nsmbw_linux", HARNESS)
harness = importlib.util.module_from_spec(spec)
spec.loader.exec_module(harness)

STUB = """#!/usr/bin/env python3
import os, sys, time
print("[boot] start", flush=True)
print("createRoot(profile=0x0)", flush=True)
print("createRoot(profile=0x3)", flush=True)
print("createRoot(profile=0x5)", flush=True)
print("marker=" + os.environ.get("NSMBW_TEST_MARKER", "unset"), flush=True)
print("selftest=" + os.environ.get("NSMBW_AUTO_PRESS_SELFTEST", "unset"), flush=True)
time.sleep(3)
print("should not be reached", flush=True)
"""


class HarnessTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="nsmbw run harness ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.build = self.root / "build"
        self.build.mkdir()
        self.stub = self.root / "NSMBWCompiled"
        self.stub.write_text(STUB)
        self.stub.chmod(0o755)

    def run_harness(self, *extra):
        return subprocess.run(
            [sys.executable, HARNESS, "--build-dir", self.build, "--tag", "test", *map(str, extra)],
            capture_output=True, text=True, timeout=30)

    def test_log_scene_lines_and_environment(self):
        result = self.run_harness("--launcher", self.stub, "--seconds", 1,
                                  "--env", "NSMBW_TEST_MARKER=passed", "--no-selftest")
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        log = (self.build / "nsmbw_test.err.log").read_text()
        self.assertIn("createRoot(profile=0x3)", log)
        self.assertIn("marker=passed", log)
        self.assertNotIn("should not be reached", log)
        for name in ("BOOT", "WORLD_MAP", "STAGE"):
            self.assertIn(name, result.stdout)
        self.assertIn("timed_out=True", log)

    def test_screenshots_never_abort_the_run(self):
        # A headless runner has no display: a failing tool must not kill the run.
        result = self.run_harness("--launcher", self.stub, "--seconds", 1,
                                  "--shot-every", 0.3, "--no-selftest")
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertTrue((self.build / "shots").is_dir())
        self.assertIn("createRoot(profile=0x5)", (self.build / "nsmbw_test.err.log").read_text())

    def test_launcher_exit_code_is_passed_through(self):
        failing = self.root / "failing"
        failing.write_text("#!/usr/bin/env python3\nimport sys\nsys.exit(3)\n")
        failing.chmod(0o755)
        result = self.run_harness("--launcher", failing, "--seconds", 5, "--no-selftest")
        self.assertEqual(result.returncode, 3, result.stderr + result.stdout)

    def test_missing_launcher_is_an_error(self):
        result = self.run_harness("--launcher", self.root / "absent", "--seconds", 1,
                                  "--no-selftest")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("launcher not found", result.stderr)

    def test_selftest_env_is_set_by_default(self):
        result = self.run_harness("--launcher", self.stub, "--seconds", 1)
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertIn("selftest=1", (self.build / "nsmbw_test.err.log").read_text())

    def test_ffmpeg_screenshot_command_uses_x11grab(self):
        destination = self.root / "shot.png"
        command = harness.screenshot_command("ffmpeg", destination)
        self.assertEqual(command[0], "ffmpeg")
        self.assertIn("x11grab", command)
        self.assertEqual(command[command.index("-i") + 1], os.environ.get("DISPLAY") or ":0")
        self.assertEqual(command[-1], str(destination))
        self.assertNotIn("import", harness.SCREENSHOT_TOOLS)


if __name__ == "__main__":
    unittest.main()
