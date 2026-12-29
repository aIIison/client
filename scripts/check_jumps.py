#!/usr/bin/env python3
"""Presses every switch of every screen in ui_sandbox and names what moves, appears or goes in a single frame,
and what a motion leaves out of place at its end.

usage: python scripts/check_jumps.py [text]    only the screens whose arguments contain the text

Needs a build (scripts/build.ps1). Nothing shows on the desktop. Takes about a minute.
"""
import concurrent.futures
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent

# a few at a time, so the machine stays usable.
AT_ONCE = 8

# at the fast one the switches are pressed before the last motion ends. only what is left behind counts there.
FRAME_RATE = 60
FAST_FRAME_RATE = 300
LEFT_BEHIND = "its motion left"

# what ui_sandbox shows, one screen or HUD state a line.
SCREENS = """
--practice partner takeover
--practice partner
--session cm
--session practice partner
--session practice takeover
--settings Video
--settings Audio
--settings Demos
--settings Performance
--settings General
--settings HUD
--settings Coop
--settings Viewsnaps
--settings Triggers
--settings Controls
--settings Mods
--settings Import
--cm
--cm play
--cm stats
--cm board
--cm-finish
--workshop-finish
--fullgame-menu
--fullgame-menu livesplit
--fullgame-menu board
--fullgame-menu stats
--pause
--pause chambers
--pause swap
--pause demo
--coop-lobby
--demos
--workshop
--workshop empty
--workshop offline
--workshop download
--workshop voted
--menu
--menu --invite
--menu --checklist
--menu --checklist done
--mods
--custom-actions editor
--custom-actions map
--by-place editor
--by-place maps
--viewsnaps page
--viewsnaps edit
--viewsnaps menu
--viewsnaps share
--triggers
--triggers editor
--triggers share
--triggers inputs
--sar-import
--preflight
--console
--console complete
--chat box
--loading
--loading hung
--boot
--switching
--hud-editor options
--hud-editor picker
--hud-editor share
--hud
--hud long
--hud coop
--hud coop long
--hud fullgame
--hud demo
--hud maps
--hud present
--hud takeover
--hud viewsnap
"""

# the HUD editor's options, for each element.
ELEMENTS = """
timer
attempt
status
speed
velocity
position
angles
inputs
jump_stats
strafe_sync
performance
coop_connection
viewsnap
takeover
crosshair
"""


def find_sandbox():
    for name in ("ui_sandbox.exe", "ui_sandbox"):
        for sandbox in sorted((ROOT / "build").glob(f"**/{name}")):
            if sandbox.is_file():
                return sandbox

    sys.exit("no ui_sandbox in build/: run scripts/build.ps1 first")


def copy_ui(sandbox):
    """a build copies the screens only when it links the client again."""
    for folder in ("screens", "theme"):
        shutil.copytree(ROOT / "src/ui" / folder, sandbox.parent / "ui" / folder, dirs_exist_ok=True)


def run_sandbox(sandbox, *arguments):
    """its settings are in the temporary folder: with one of its own, copies side by side don't change each other's."""
    with tempfile.TemporaryDirectory(prefix="p2sr-", ignore_cleanup_errors=True) as folder:
        own = {**os.environ, "TMP": folder, "TEMP": folder, "TMPDIR": folder}
        return subprocess.run([str(sandbox), *arguments], env=own, capture_output=True, text=True, encoding="utf-8",
                              errors="replace", timeout=120)


def check(sandbox, screen, frame_rate):
    """what the check printed for this screen, and whether nothing was wrong."""
    result = run_sandbox(sandbox, "--jumps", "--fps", str(frame_rate), *screen.split())

    jumps = [line for line in result.stdout.splitlines() if line.startswith(("after ", "    ", "jumps: ", "the UI kept"))]
    if frame_rate == FAST_FRAME_RATE and "jumps: " in result.stdout:
        jumps = [line for line in jumps if LEFT_BEHIND in line]
        return f"{screen} --fps {frame_rate}", jumps, not jumps

    return screen, jumps, result.returncode == 0


def main():
    wanted = sys.argv[1] if len(sys.argv) > 1 else ""
    screens = SCREENS.split("\n")
    screens += [f"--hud-editor options --hud-option {element} visible 1" for element in ELEMENTS.split()]
    screens = [screen for screen in screens if screen and wanted in screen]

    sandbox = find_sandbox()
    copy_ui(sandbox)

    failed = 0
    with concurrent.futures.ThreadPoolExecutor(AT_ONCE) as pool:
        checks = [pool.submit(check, sandbox, screen, rate) for screen in screens for rate in (FRAME_RATE, FAST_FRAME_RATE)]

        for finished in checks:
            screen, jumps, passed = finished.result()
            if passed:
                continue

            failed += 1
            print(f"== {screen}")
            print("\n".join(jumps) or "it didn't run")

    print(f"{len(checks)} runs of {len(screens)} screens, {failed} with jumps")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
