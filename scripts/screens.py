#!/usr/bin/env python3
"""Photographs the client's screens in ui_sandbox, to look at a change or compare it with docs/design.md.

usage: python scripts/screens.py FOLDER [text] [--size 1280x1024] [--game "<Portal 2 folder>"]

One PNG a screen, only the screens whose arguments contain the text (check_jumps.py has the list). With --game the menu shows the
game's own pictures. Needs a build (scripts/build.ps1). Nothing shows on the desktop. Takes a few seconds.
"""
import argparse
import concurrent.futures
import pathlib
import subprocess
import sys

from check_jumps import AT_ONCE, SCREENS, copy_ui, find_sandbox

# what check_jumps.py has no switches to press on.
MORE_SCREENS = """
--in-map
--custom-actions
--viewsnaps
--chat
--toasts
"""


def photograph(sandbox, screen, folder, size, game):
    """the UI's warnings for this screen."""
    picture = folder / (screen.replace("--", "").replace(" ", "_") + ".png")
    width, height = size.split("x")

    command = [str(sandbox), *screen.split(), "--hidden", "--width", width, "--height", height, "--wait", "1.6"]
    command += ["--game", game] if game else []
    command += ["--screenshot", str(picture)]

    result = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=60)
    warnings = [line for line in result.stdout.splitlines() if line.startswith("ui: ")]

    return warnings if picture.is_file() else [*warnings, "no picture"]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("folder", type=pathlib.Path)
    parser.add_argument("text", nargs="?", default="")
    parser.add_argument("--size", default="1920x1080")
    parser.add_argument("--game", default="")
    options = parser.parse_args()

    screens = [screen for screen in (SCREENS + MORE_SCREENS).split("\n") if screen and options.text in screen]
    options.folder.mkdir(parents=True, exist_ok=True)

    sandbox = find_sandbox()
    copy_ui(sandbox)

    with concurrent.futures.ThreadPoolExecutor(AT_ONCE) as pool:
        pictures = {screen: pool.submit(photograph, sandbox, screen, options.folder.resolve(), options.size, options.game)
                    for screen in screens}

    for screen, warnings in pictures.items():
        for warning in warnings.result():
            print(f"{screen}: {warning}")

    print(f"{len(screens)} screens in {options.folder}")


if __name__ == "__main__":
    sys.exit(main())
