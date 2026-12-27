#!/usr/bin/env python3
"""Record a real-device demo video of ARTEX Pocket on a Cardputer Zero.

Runs on the host (omarchy). Drives FogoPuter over SSH:

  1. installs the release .deb (unless --no-install)
  2. stops the APPLaunch user unit (it also owns /dev/fb0)
  3. launches /usr/bin/artex-pocket as the device user
  4. injects keys with the throwaway uinput keyboard (on-device /tmp/artexkey.py)
  5. samples /dev/fb0 at --fps while a scripted tour runs, and encodes an MP4
  6. restores APPLaunch and removes its own temp files

The tour visits: dashboard -> tasks -> task workspace (Work/Tools/Safety) ->
approvals -> approval detail -> findings -> traffic -> field mode -> back.

Output: docs/evidence/<date>/artex-pocket-demo.mp4 (plus a .gif preview).

Never prints or copies the device's JWT; it uses whatever settings already
exist on the device (the 0600 settings file saved by a prior login).

Usage:
  scripts/make-device-demo.py [--host fogo@Fogoputer] [--fps 10] [--deb dist/...deb]
                              [--seconds 45] [--out docs/evidence/2026-12-24/artex-pocket-demo.mp4]
                              [--no-install] [--keep-running]
"""
from __future__ import annotations

import argparse
import datetime as dt
import pathlib
import struct
import subprocess
import sys
import tempfile
import time

HERE = pathlib.Path(__file__).resolve().parent.parent
DEFAULT_DEB = HERE / "dist" / "artex-pocket_0.1.0_rev1_arm64.deb"
KEY_HELPER = pathlib.Path.home() / ".agents" / "cpz" / "tools" / "uinput_keyboard.py"

# Framebuffer geometry on FogoPuter: /proc/fb = "0 panel-mipi-dbid", 320x170
# RGB565 little-endian, stride 640 bytes => 108800 bytes per frame.
FB_BYTES = 320 * 170 * 2


def run(cmd: list[str], host: str | None = None, input_text: str | None = None,
        check: bool = True, timeout: int = 60) -> subprocess.CompletedProcess:
    full = ["ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=8", host] + cmd if host else cmd
    return subprocess.run(full, input=input_text, text=True, capture_output=True,
                          check=check, timeout=timeout)


def sh(host: str, script: str, check: bool = True, timeout: int = 120) -> str:
    r = run(["bash", "-s"], host=host, input_text=script, check=check, timeout=timeout)
    return r.stdout


def ensure_reachable(host: str) -> None:
    r = run(["true"], host=host, check=False, timeout=15)
    if r.returncode != 0:
        sys.exit(f"device unreachable: {host} (ssh rc={r.returncode}: {r.stderr.strip()})")


def install(host: str, deb: pathlib.Path) -> None:
    if not deb.exists():
        sys.exit(f"missing {deb}; run cpack --preset cp0-cross-deb first")
    print(f"== installing {deb.name}")
    run(["scp", "-o", "BatchMode=yes", str(deb), f"{host}:/tmp/artex-pocket.deb"], check=True)
    sh(host, "sudo -n dpkg -i /tmp/artex-pocket.deb >/dev/null && rm -f /tmp/artex-pocket.deb && echo INSTALLED")


def upload_key_helper(host: str) -> None:
    if not KEY_HELPER.exists():
        sys.exit(f"missing {KEY_HELPER}")
    run(["scp", "-o", "BatchMode=yes", str(KEY_HELPER), f"{host}:/tmp/artexkey.py"], check=True)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="fogo@Fogoputer")
    ap.add_argument("--deb", type=pathlib.Path, default=DEFAULT_DEB)
    ap.add_argument("--fps", type=int, default=10)
    ap.add_argument("--out", type=pathlib.Path, default=None)
    ap.add_argument("--no-install", action="store_true")
    ap.add_argument("--keep-running", action="store_true",
                    help="leave the app running instead of restarting APPLaunch")
    args = ap.parse_args()

    host = args.host
    ensure_reachable(host)
    stamp = dt.datetime.now().strftime("%Y-%m-%d")
    out = args.out or (HERE / "docs" / "evidence" / stamp / "artex-pocket-demo.mp4")
    out.parent.mkdir(parents=True, exist_ok=True)
    key_fifo = "/tmp/artexkeys.in"
    frames_dir = "/tmp/artexframes"
    tour_len = 40

    if not args.no_install:
        install(host, args.deb)
    upload_key_helper(host)

    # Preflight: fb geometry and app presence.
    geom = sh(host, "cat /proc/fb; wc -c < /dev/fb0 2>/dev/null || true; ls -l /usr/bin/artex-pocket")
    print(geom.strip())
    if "panel-mipi" not in geom and "st7789" not in geom:
        sys.exit(f"unexpected /proc/fb on device:\n{geom}")

    # Stop the launcher, start the app, start the virtual keyboard before the
    # app enumerates input devices.
    sh(host, f"""
systemctl --user "stop" APPLaunch.service 2>/dev/null || true
sleep 1
pkill -f '/usr/bin/artex-pocket' 2>/dev/null || true
rm -f {key_fifo}
nohup sudo -n python3 /tmp/artexkey.py {key_fifo} >/tmp/artexkey.log 2>&1 &
sleep 0.5
cd "$HOME" && nohup /usr/bin/artex-pocket >/tmp/artex-pocket.log 2>&1 &
sleep 2
pgrep -a artex-pocket || true
""")

    # The key helper reads newline-separated tokens from the FIFO; each token
    # is a KEY_* name from linux/input-event-codes.h (ESC, ENTER, F, X, Z, C, ...).
    def press(sequence: str, settle: float = 0.6) -> None:
        sh(host, f"printf '%s\\n' {sequence!r} > {key_fifo}", check=False, timeout=30)
        time.sleep(settle)

    # Sample the framebuffer into raw frames on the device.
    sh(host, f"""
rm -rf {frames_dir}; mkdir -p {frames_dir}
nohup bash -c 'i=0; while true; do dd if=/dev/fb0 of={frames_dir}/$(printf "%05d" $i).raw bs={FB_BYTES} count=1 status=none 2>/dev/null; i=$((i+1)); sleep {1.0 / args.fps:.3f}; done' >/dev/null 2>&1 &
echo $! > /tmp/artexrec.pid
""")

    # Scripted tour. Keys follow key_map.cpp: F/X/Z/C = up/down/left/right in
    # non-text mode; Enter opens; Esc pops. Each step is paced for a 40s clip.
    time.sleep(1.5)          # dashboard
    press("C", 1.0)          # cycle dashboard tile column
    press("X", 2.0)          # move down tiles
    press("ENTER", 2.5)      # open Tasks (or whatever tile is selected)
    press("X", 1.2)
    press("X", 1.2)
    press("ENTER", 2.5)      # open Task detail
    press("C", 2.0)          # Work -> Tools
    press("C", 2.0)          # Tools -> Safety
    press("C", 2.0)          # back to Work
    press("X", 1.5)
    press("X", 1.5)
    press("ESC", 1.5)        # back to tasks
    press("ESC", 1.5)        # back to dashboard
    press("X", 1.2)
    press("ENTER", 2.5)      # open Approvals
    press("ENTER", 2.0)      # approval detail
    press("X", 2.5)          # move among actions
    press("ESC", 1.5)
    press("ESC", 1.5)
    # Field mode
    press("X", 1.2)
    press("X", 1.2)
    press("X", 1.2)
    press("ENTER", 2.5)
    press("X", 1.2)
    press("ENTER", 2.5)
    press("ESC", 1.5)
    time.sleep(max(0.0, tour_len - 34))

    # Stop sampler, fetch frames, restore device state.
    sh(host, f"""
kill $(cat /tmp/artexrec.pid) 2>/dev/null || true
rm -f /tmp/artexrec.pid
printf 'QUIT\\n' > {key_fifo} 2>/dev/null || true
pkill -f /tmp/artexkey.py 2>/dev/null || true
pkill -f '/usr/bin/artex-pocket' 2>/dev/null || true
rm -f {key_fifo} /tmp/artexkey.py
ls {frames_dir} | wc -l
""")
    if not args.keep_running:
        sh(host, "systemctl --user start APPLaunch.service 2>/dev/null || true")

    # Pull the raw frames and encode.
    with tempfile.TemporaryDirectory(prefix="artex-demo-") as td:
        local = pathlib.Path(td)
        run(["scp", "-o", "BatchMode=yes", "-r", f"{host}:{frames_dir}", str(local)], check=True)
        raw_dir = local / "artexframes"
        raws = sorted(raw_dir.glob("*.raw"))
        if not raws:
            sys.exit("no frames captured from /dev/fb0")
        print(f"captured {len(raws)} frames")
        for p in raws:
            data = p.read_bytes()
            if len(data) < FB_BYTES:
                p.unlink()
                continue
            # Keep only the active frame bytes.
            p.write_bytes(data[:FB_BYTES])
        cmd = [
            "ffmpeg", "-y", "-loglevel", "error",
            "-f", "rawvideo", "-pix_fmt", "rgb565le", "-s", "320x170",
            "-r", str(args.fps), "-i", str(raw_dir / "%05d.raw"),
            "-vf", "scale=640:340:flags=neighbor",
            "-c:v", "libx264", "-pix_fmt", "yuv420p", "-movflags", "+faststart",
            str(out),
        ]
        subprocess.run(cmd, check=True)
        gif = out.with_suffix(".gif")
        gif_steps = max(1, args.fps // 2)
        subprocess.run([
            "ffmpeg", "-y", "-loglevel", "error", "-i", str(out),
            "-vf", f"fps=5,scale=480:-1:flags=neighbor,split[a][b];[a]palettegen[p];[b][p]paletteuse",
            str(gif),
        ], check=True)
        sh(host, f"rm -rf {frames_dir}")
    print(f"wrote {out} ({out.stat().st_size} bytes) and {out.with_suffix('.gif')}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
