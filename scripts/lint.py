#!/usr/bin/env python3
"""Shows on Windows what clang warns about, so the Linux build doesn't fail in CI.

    python scripts/lint.py [file.cpp ...]

Without files it takes every .cpp that differs from origin/main. It uses the last build's commands, so
run scripts/build.ps1 first. Needs Visual Studio's clang-tidy.
"""
import concurrent.futures
import json
import os
import pathlib
import re
import subprocess
import sys

REPO = pathlib.Path(__file__).resolve().parent.parent
BUILD = REPO / "build" / "vs2022-x86"
OUTPUT = BUILD / "lint"

CLANG_TIDY = "VC/Tools/Llvm/x64/bin/clang-tidy.exe"
NINJA = "Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe"

CHECKS = "-*,clang-diagnostic-*,bugprone-unused-raii"

# the build's commands are MSVC's; these make clang read them as it would on Linux.
CLANG_ARGUMENTS = ("-m32", "-D_CRT_USE_BUILTIN_OFFSETOF", "/W4", "-Wno-unknown-argument")


def visual_studio():
    installer = pathlib.Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio" / "Installer"
    command = [installer / "vswhere.exe", "-latest", "-property", "installationPath"]

    return pathlib.Path(subprocess.check_output(command, text=True).strip())


def git_lines(*arguments):
    return subprocess.check_output(["git", *arguments], cwd=REPO, text=True).splitlines()


def changed_files():
    base = git_lines("merge-base", "origin/main", "HEAD")[0]
    names = git_lines("diff", "--name-only", "--diff-filter=d", base)
    names += git_lines("ls-files", "--others", "--exclude-standard")

    return [REPO / name for name in names if name.endswith(".cpp")]


def same_path(path):
    return os.path.normcase(os.path.abspath(path))


def build_commands(ninja, files):
    """The build's command for each file, one per file; a file this OS doesn't build has none."""
    wanted = {same_path(file) for file in files}
    listing = subprocess.check_output([ninja, "-f", "build-Release.ninja", "-t", "compdb"], cwd=BUILD, text=True)

    commands = {}

    for command in json.loads(listing):
        path = same_path(os.path.join(command["directory"], command["file"]))

        if path in wanted:
            # clang can't read MSVC's precompiled header; it reads the header itself instead.
            arguments = re.sub(r"\s[/-](Yu|Fp)\S+", "", command["command"])
            commands.setdefault(path, {**command, "command": arguments, "file": path})

    return commands


def warnings_in(clang_tidy, path):
    command = [clang_tidy, "-p", OUTPUT, "--quiet", f"-checks={CHECKS}"]
    command += [f"--extra-arg={argument}" for argument in CLANG_ARGUMENTS]

    result = subprocess.run([*command, path], capture_output=True, text=True, errors="replace",
                            creationflags=subprocess.BELOW_NORMAL_PRIORITY_CLASS)
    found = [line for line in result.stdout.splitlines() if re.search(r": (warning|error): ", line)]

    # clang-tidy that couldn't read the file at all says so only here.
    if result.returncode != 0 and not found:
        return [f"{path}: clang-tidy failed: {result.stderr.strip()}"]

    return found


def main():
    if sys.platform != "win32":
        sys.exit("lint.py is for Windows; on Linux the build itself shows clang's warnings.")

    if not (BUILD / "build-Release.ninja").exists():
        sys.exit("Nothing is built yet: run scripts/build.ps1 first.")

    studio = visual_studio()
    commands = build_commands(studio / NINJA, sys.argv[1:] or changed_files())

    OUTPUT.mkdir(exist_ok=True)
    (OUTPUT / "compile_commands.json").write_text(json.dumps(list(commands.values())), encoding="utf-8")

    # a header's warning comes back from every file that includes it, so each line is kept once.
    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        results = pool.map(lambda path: warnings_in(studio / CLANG_TIDY, path), commands)
        found = sorted({line for lines in results for line in lines})

    print("\n".join(found + [f"{len(commands)} files, {len(found)} warnings"]))

    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
