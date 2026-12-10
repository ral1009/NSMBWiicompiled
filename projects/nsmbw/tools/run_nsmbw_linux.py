#!/usr/bin/env python3
"""Run a native Linux build and capture the evidence a smoke test needs.

Linux counterpart of projects/nsmbw/tools/run_nsmbw.ps1: start the launcher for a
fixed number of seconds, write a combined stdout/stderr log, report scene
transitions and optionally take periodic screenshots. Screenshots are best
effort - a headless runner usually has no display, and that must not fail the
run. A run that reaches its time limit is a normal smoke run (exit 0); a launcher
that exits early passes its own exit code through, so a crash is visible in CI.

Usage:
  python3 projects/nsmbw/tools/run_nsmbw_linux.py \
      --build-dir build-linux-nsmbw --tag smoke --seconds 120 --shot-every 10 \
      --env NSMBW_LOG_STATE_CHANGES=1
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import threading
import time

PROFILES = {
    0: "BOOT", 3: "WORLD_MAP", 5: "STAGE", 6: "RESTART_CRSIN", 7: "CRSIN",
    8: "MOVIE", 10: "GAME_SETUP",
}
SCENE_LINE = re.compile(r"createRoot\(profile=0x([0-9A-Fa-f]+)\)")
# Ordered by preference. ImageMagick 7's `import -window` rejects the output
# filename ("missing an image filename"), so ffmpeg's x11grab is the X11 fallback.
SCREENSHOT_TOOLS = ("scrot", "ffmpeg", "gnome-screenshot")


def screenshot_command(tool, destination):
    if tool == "scrot":
        return [tool, "-o", str(destination)]
    if tool == "ffmpeg":
        display = os.environ.get("DISPLAY") or ":0"
        return [tool, "-loglevel", "error", "-f", "x11grab", "-i", display,
                "-frames:v", "1", "-y", str(destination)]
    return [tool, "-f", str(destination)]


def read_output(pipe, stream):
    for line in pipe:
        stream.write(line)
        match = SCENE_LINE.search(line)
        if match:
            profile = int(match.group(1), 16)
            print(f"[scene] profile=0x{profile:x} {PROFILES.get(profile, 'UNKNOWN')}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build-dir", type=Path, required=True,
                        help="directory holding NSMBWCompiled and the runtime data files")
    parser.add_argument("--tag", required=True, help="name used for the log and screenshot files")
    parser.add_argument("--seconds", type=float, default=120,
                        help="stop the launcher after this long (default: 120)")
    parser.add_argument("--shot-every", type=float, default=0,
                        help="seconds between screenshots; 0 disables them")
    parser.add_argument("--env", action="append", default=[], metavar="KEY=VALUE",
                        help="extra environment variable (repeatable)")
    parser.add_argument("--launcher", type=Path,
                        help="override the launcher path (portable copies, tests)")
    parser.add_argument("--game-args", nargs="*", default=[], help="arguments passed to the launcher")
    parser.add_argument("--no-selftest", action="store_true",
                        help="do not set NSMBW_AUTO_PRESS_SELFTEST=1")
    args = parser.parse_args()
    if args.seconds <= 0 or args.shot_every < 0:
        parser.error("--seconds must be positive and --shot-every non-negative")

    build = args.build_dir.resolve()
    launcher = (args.launcher or build / "NSMBWCompiled").resolve()
    if not launcher.is_file():
        parser.error(f"launcher not found: {launcher}")
    build.mkdir(parents=True, exist_ok=True)
    log_path = build / f"nsmbw_{args.tag}.err.log"
    shots_dir = build / "shots"

    env = os.environ.copy()
    if not args.no_selftest:
        env.setdefault("NSMBW_AUTO_PRESS_SELFTEST", "1")
    for item in args.env:
        if "=" not in item:
            parser.error(f"--env expects KEY=VALUE, got {item!r}")
        key, value = item.split("=", 1)
        env[key] = value

    tool = None
    shots_disabled = args.shot_every == 0
    if not shots_disabled:
        shots_dir.mkdir(parents=True, exist_ok=True)
        tool = next((t for t in SCREENSHOT_TOOLS if shutil.which(t)), None)
        if not tool:
            print("[shots] no scrot/import/gnome-screenshot; screenshots disabled", flush=True)
            shots_disabled = True

    command = [str(launcher), *args.game_args]
    with log_path.open("w", buffering=1) as stream:
        stream.write(f"$ {' '.join(command)}\n")
        stream.write(f"[run] log for tag {args.tag!r}, limit {args.seconds:g}s\n")
        process = subprocess.Popen(command, cwd=build, env=env, stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT, text=True, bufsize=1)
        reader = threading.Thread(target=read_output, args=(process.stdout, stream), daemon=True)
        reader.start()

        started = time.monotonic()
        next_shot = started + args.shot_every if not shots_disabled else None
        timed_out = False
        while process.poll() is None:
            now = time.monotonic()
            if now - started >= args.seconds:
                timed_out = True
                process.send_signal(signal.SIGTERM)
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                break
            if next_shot is not None and now >= next_shot:
                shot = shots_dir / f"{args.tag}_{int(now - started):04d}.png"
                detail = ""
                try:
                    result = subprocess.run(screenshot_command(tool, shot),
                                            capture_output=True, timeout=12)
                    ok = result.returncode == 0
                    detail = result.stderr.decode("utf-8", "replace").strip()[:120]
                except (subprocess.TimeoutExpired, OSError) as error:
                    ok = False
                    detail = str(error)
                if not ok:
                    print(f"[shots] {tool} failed once ({detail}); disabling screenshots", flush=True)
                    shots_disabled = True
                    next_shot = None
                else:
                    next_shot = now + args.shot_every
            time.sleep(0.2)

        process.wait()
        reader.join(timeout=2)
        elapsed = time.monotonic() - started
        stream.write(f"\n[run] exit={process.returncode} timed_out={timed_out} "
                     f"elapsed={elapsed:.1f}s\n")
    print(f"[run] log: {log_path}")
    print(f"[run] exit={process.returncode} timed_out={timed_out} elapsed={elapsed:.1f}s")
    return 0 if timed_out else (process.returncode or 0)


if __name__ == "__main__":
    sys.exit(main())
