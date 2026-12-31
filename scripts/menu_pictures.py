#!/usr/bin/env python3
"""Make the pictures behind the menus (src/features/menus/game_pictures.h) from the game's own.

    python scripts/menu_pictures.py "<Portal 2 folder>" "<model folder>" [--out out/menu_pictures.zip]

The game keeps them 1024 pixels small and strongly compressed. Kandinsky ImageSR 2.0 Flash makes them larger and keeps
their texture and lettering. Then each gets the colour grade the chambers have too (lib/picture_grade.py).

The pictures are never committed: upload the archive to the release `startup-film` under a new name, and put the name
and its SHA-256 into lib/menu_pictures.ps1, which adds them to a client folder.

Needs an Nvidia card with 12 GB, Python 3.10 or newer, PyTorch with CUDA (https://pytorch.org), and once:

    pip install git+https://github.com/kandinskylab/kandinsky-image-sr@f8119222e190be41486adda7c5153751c198ff39
    hf download kandinskylab/Kandinsky-ImageSR-2.0-Flash --revision 18fa6a871d88c80bc02c92cfe36e8d8eaf98bff6 \\
        --local-dir "<model folder>"
"""
import argparse
import io
import struct
import zipfile
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from PIL import Image

from lib import sign_text
from lib.picture_grade import graded

ROOT = Path(__file__).resolve().parent.parent

NAMES = ["background04"] + ["loadingscreen_" + name for name in (
    "a1_3", "a1_4", "a2_3", "a3_3", "a3_4", "a4_3", "coop_1", "coop_2", "coop_3", "coop_4")]

# the game keeps its wide pictures square. they get their shape back before they grow, so a round thing is round for
# the model, and stay as high as they are: the small lettering needs every line. the model wants multiples of 16.
SHAPED = (1824, 1024)
GROWTH = 2
CREATIVITY = 4           # of 8: from faithful to made up. here surfaces get their texture back and no thing changes.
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

def enlarged(model: Path, pictures: dict[str, Image.Image]) -> list[Image.Image]:
    """The pictures in the order of NAMES, each as large as the client wants it."""
    # here and not above, so the workers that grade don't load them too.
    import torch
    from kandinsky_image_sr import KandinskyImageSRPipeline

    upscaler = KandinskyImageSRPipeline.from_pretrained(model, dtype=torch.bfloat16).to("cuda")
    upscaler.enable_acceleration()

    large = []
    for name in NAMES:
        torch.manual_seed(0)
        shaped = pictures[name].resize(SHAPED, Image.LANCZOS)

        with torch.inference_mode():
            grown = upscaler(shaped, upscale_factor=GROWTH, creativity=CREATIVITY).images[0]

        large.append(grown.convert("RGB").resize(SIZE, Image.LANCZOS))

    return large


def finished(name: str, picture: Image.Image) -> bytes:
    """One picture's file: baseline JPEG, the quickest to read."""
    if name == sign_text.PICTURE:
        picture = sign_text.set_signs(picture)

    file = io.BytesIO()
    graded(picture).save(file, "JPEG", quality=QUALITY, subsampling="4:4:4", optimize=True, progressive=False)
    return file.getvalue()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("game", type=Path, help="the Portal 2 folder")
    parser.add_argument("model", type=Path, help="the folder Kandinsky ImageSR 2.0 Flash is in")
    parser.add_argument("--out", type=Path, default=ROOT / "out" / "menu_pictures.zip")
    arguments = parser.parse_args()

    large = enlarged(arguments.model, read_pictures(arguments.game))
    with ProcessPoolExecutor(WORKERS) as workers:
        files = list(workers.map(finished, NAMES, large))

    arguments.out.parent.mkdir(parents=True, exist_ok=True)

    # an entry without a time of its own, so the same pictures give the same archive.
    with zipfile.ZipFile(arguments.out, "w") as archive:
        for name, file in zip(NAMES, files):
            archive.writestr(zipfile.ZipInfo(f"{name}.jpg"), file)

    print(f"{len(files)} pictures, {arguments.out.stat().st_size / 1024 / 1024:.1f} MiB in {arguments.out}")


if __name__ == "__main__":
    main()
