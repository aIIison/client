#!/usr/bin/env python3
"""Make the pictures behind the menus (src/features/menus/game_pictures.h) from the game's own.

    python scripts/menu_pictures.py "<Portal 2 folder>" <realesrgan-ncnn-vulkan program> [--out out/menu_pictures.zip]

The game keeps them 1024 pixels small and strongly compressed. Real-ESRGAN (https://github.com/xinntao/Real-ESRGAN,
v0.2.5.0, model realesrgan-x4plus, which it brings along) makes them larger, then each gets the colour grade the
chambers have too (lib/picture_grade.py).

The pictures are never committed: upload the archive to the release `startup-film` and pin its SHA-256 in
lib/menu_pictures.ps1, which adds them to a client folder. Needs Python 3, Pillow 10.3 or newer and a Vulkan graphics card.
"""
import argparse
import io
import struct
import subprocess
import tempfile
import zipfile
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from PIL import Image

from lib.picture_grade import graded

ROOT = Path(__file__).resolve().parent.parent

NAMES = ["background04"] + ["loadingscreen_" + name for name in (
    "a1_3", "a1_4", "a2_3", "a3_3", "a3_4", "a4_3", "coop_1", "coop_2", "coop_3", "coop_4")]

# the game keeps its wide pictures square. they get their shape back before they grow, so a round thing is round for
# the model, and small enough that it doesn't take the compression's blocks for detail.
SHAPED = (1024, 576)
SIZE = (2560, 1440)

QUALITY = 90
WORKERS = 6             # pictures graded at once


# -- out of the game's archive --

def read_pictures(game: Path) -> dict[str, Image.Image]:
    """The game's own pictures by name, square as it keeps them."""
    archive = game / "portal2"
    pictures = {}

    for path, number, offset, length in files_of((archive / "pak01_dir.vpk").read_bytes()):
        name = path.rpartition("/")[2].removesuffix("_widescreen.vtf")
        if name not in NAMES or not path.startswith("materials/vgui/") or not path.endswith("_widescreen.vtf"):
            continue

        with open(archive / f"pak01_{number:03d}.vpk", "rb") as part:
            part.seek(offset)
            pictures[name] = decoded(part.read(length))

    missing = [name for name in NAMES if name not in pictures]
    if missing:
        raise SystemExit(f"not in the game's archive: {', '.join(missing)}")

    return pictures


def files_of(directory: bytes):
    """Every file of a VPK's directory: its path, and the archive, the offset and the length it has there."""
    version = struct.unpack_from("<I", directory, 4)[0]
    at = 12 if version == 1 else 28

    def text() -> str:
        nonlocal at
        end = directory.index(b"\0", at)
        read = directory[at:end].decode("latin1")
        at = end + 1
        return read

    # the files are sorted by extension, then by folder. an empty text ends each list.
    while extension := text():
        while folder := text():
            while name := text():
                _, preloaded, number, offset, length, _ = struct.unpack_from("<IHHIIH", directory, at)
                at += 18 + preloaded
                yield f"{folder}/{name}.{extension}", number, offset, length


def decoded(texture: bytes) -> Image.Image:
    """A game texture's largest picture. It is DXT1 and last in the file, and Pillow reads it with a DDS header."""
    width, height = struct.unpack_from("<HH", texture, 16)
    size = width * height // 2

    header = struct.pack("<4s7I44x", b"DDS ", 124, 0x81007, height, width, size, 0, 1)
    header += struct.pack("<2I4s5I", 32, 4, b"DXT1", 0, 0, 0, 0, 0)
    header += struct.pack("<5I", 0x1000, 0, 0, 0, 0)

    return Image.open(io.BytesIO(header + texture[-size:])).convert("RGB")


# -- larger, and graded --

def enlarge(upscaler: Path, small: Path, large: Path) -> None:
    models = upscaler.resolve().parent / "models"
    subprocess.run([upscaler, "-i", small, "-o", large, "-n", "realesrgan-x4plus", "-s", "4", "-m", models],
                   check=True, stderr=subprocess.DEVNULL)


def finished(source: Path) -> bytes:
    """One picture's file: baseline JPEG, the quickest to read."""
    with Image.open(source) as opened:
        picture = graded(opened.convert("RGB").resize(SIZE, Image.LANCZOS))

    file = io.BytesIO()
    picture.save(file, "JPEG", quality=QUALITY, subsampling="4:4:4", optimize=True, progressive=False)
    return file.getvalue()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("game", type=Path, help="the Portal 2 folder")
    parser.add_argument("upscaler", type=Path, help="realesrgan-ncnn-vulkan, with its models folder beside it")
    parser.add_argument("--out", type=Path, default=ROOT / "out" / "menu_pictures.zip")
    arguments = parser.parse_args()

    arguments.out.parent.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(dir=arguments.out.parent) as folder:
        small, large = Path(folder, "small"), Path(folder, "large")
        small.mkdir()
        large.mkdir()

        for name, picture in read_pictures(arguments.game).items():
            picture.resize(SHAPED, Image.LANCZOS).save(small / f"{name}.png")

        enlarge(arguments.upscaler, small, large)

        with ProcessPoolExecutor(WORKERS) as workers:
            files = list(workers.map(finished, [large / f"{name}.png" for name in NAMES]))

    # an entry without a time of its own, so the same pictures give the same archive.
    with zipfile.ZipFile(arguments.out, "w") as archive:
        for name, file in zip(NAMES, files):
            archive.writestr(zipfile.ZipInfo(f"{name}.jpg"), file)

    print(f"{len(files)} pictures, {arguments.out.stat().st_size / 1024 / 1024:.1f} MiB in {arguments.out}")


if __name__ == "__main__":
    main()
