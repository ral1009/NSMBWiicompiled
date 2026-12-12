"""Run config_paths outside the checkout and without touching real user state."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory(prefix="nsmbw-config-") as temporary:
    base = Path(temporary)
    exe = base / "config_paths"
    shutil.copy2(sys.argv[1], exe)
    subprocess.run([exe, base], cwd=base, check=True)
