# builds src/ui/screens/boot/startup_title.png, the mark the engine's startup
# picture shows in place of Portal 2's logo (#1226, docs/re/boot.md): the
# boot screen (screens/boot/boot.rml) drawn by ui_sandbox 4096 px tall,
# cropped to its mark box, which is where and how large the engine draws its
# title (centred, 81.25 % down, half the height wide, an eighth tall). Run it
# again whenever boot.rml's mark changes, from the repo root:
#   python scripts/startup_picture.py build/vs2022-x86/Release/ui_sandbox.exe
import pathlib
import subprocess
import sys
import tempfile

from PIL import Image

sandbox = str(pathlib.Path(sys.argv[1]).resolve())
height = 4096
width = height // 2            # the mark box is 50vh wide: the whole capture
top = height * 8125 // 10000   # 81.25vh
bottom = top + height // 8     # 12.5vh

with tempfile.TemporaryDirectory() as folder:
    capture = pathlib.Path(folder) / 'boot.png'
    subprocess.run([sandbox, '--hidden', '--boot', 'none', '--width', str(width), '--height', str(height),
                    '--wait', '1.0', '--screenshot', str(capture)], check=True)
    mark = Image.open(capture).convert('RGBA').crop((0, top, width, bottom))
    mark.save('src/ui/screens/boot/startup_title.png', optimize=True)
