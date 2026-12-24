#!/usr/bin/env python3
"""Cuts every signature of the client to the fewest bytes that still fit in exactly one place of the game's files.

    python scripts/shorten_signatures.py                 lists the ones that can be shorter
    python scripts/shorten_signatures.py --write         and rewrites them in src/; run scripts/format.ps1 after it
    python scripts/shorten_signatures.py --self-test     checks this script
    python scripts/shorten_signatures.py --os linux --game <folder>     with copies of the other system's modules

A signature keeps everything up to its last mark. The game's folder is only read.
"""
import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / 'lib'))
from check_signatures import REPO, Game, installed_game
from game_image import Pattern
from signature_source import MARK, Signature, read_source

# fewer bytes than this could also turn up by chance in what the game writes while it runs.
MIN_BYTES = 5

# their bytes show that offsets the client uses are right, or are all replaced: none can go.
WHOLE = ('online_guest_checks', 'held_button_bits_t::code', 'host_state_worldbrush', 'shadowmgr', 'C_Paint_Input::ApplyMouse',
         'first_clear_copy', 'second_clear_copy', 'ClearAllFlashlightMaterialBuckets')

# plain signatures whose first byte is used, not only their marks.
FROM_START = ('hud_update_globals', 'S_StopAllSounds', 'viewport_commit_skip')


def text_between(signature, start, end):
    """The signature as it is written, only its bytes from start to end."""
    out, count = [], 0
    for token in MARK.finditer(signature.text):
        word = token[0].strip()
        inside = start <= count <= end if word[0] in '|[]' else start <= count < end
        if inside:
            out.append(word)
        if word[0] not in '|[]':
            count += 1

    # brackets stand right at their bytes.
    return ' '.join(out).replace('[ ', '[').replace(' ]', ']')


def shortest(signature, image):
    """The first and the end byte of the shortest part that fits only once."""
    values = signature.pattern.values
    marks = signature.marks.values()
    needed = max([signature.prologue] + [offset + size for offset, size in marks])

    # what the marks lead to stays the same from wherever the signature starts.
    moves = 0 in signature.marks or (signature.bare and signature.marks and not signature.name.endswith(FROM_START))
    last_start = min(offset for offset, _ in marks) if moves else 0

    best = (0, len(values))
    for start in range(last_start + 1):
        for end in range(max(needed, start + MIN_BYTES), min(len(values), start + best[1] - best[0] - 1) + 1):
            part = values[start:end]
            open_ends = (part[0] is None and start < last_start) or (part[-1] is None and end > needed)
            if open_ends or sum(value is not None for value in part) < MIN_BYTES:
                continue

            if len(image.find(Pattern(part))) == 1:
                best = (start, end)
                break

    return best


class RecordedCode:
    def __init__(self, code):
        self.code = bytes.fromhex(code)

    def find(self, pattern):
        def fits(at):
            return all(value in (None, self.code[at + i]) for i, value in enumerate(pattern.values))

        return [at for at in range(len(self.code) - len(pattern.values) + 1) if fits(at)]


def self_test():
    # two calls that differ only in what stands around them.
    image = RecordedCode('558bec51 e811111111 53 558bec51 e822222222 56 8bf1 c3')

    def shortened(text, bare=False):
        signature = Signature('Name', 'engine', text, 'file.h', 1)
        signature.bare = bare
        return text_between(signature, *shortest(signature, image))

    # a function keeps its start and what stands before |; one that leads somewhere else can lose its start.
    assert shortened('55 8B EC 51 E8 ? ? ? ? 56 8B F1') == '55 8B EC 51 E8 ? ? ? ? 56'
    assert shortened('53 55 8B EC 51 E8 | 22 22') == '53 55 8B EC 51 E8 |'
    assert shortened('55 8B EC 51 [E8 ? ? ? ?] 56 8B F1 C3') == '8B EC 51 [E8 ? ? ? ?] 56'
    assert shortened('55 8B EC 51 [1: E8 ? ? ? ?] 56 8B F1', bare=True) == '8B EC 51 [1: E8 ? ? ? ?] 56'

    print('ok')
    return 0


def main():
    this_system = 'windows' if sys.platform == 'win32' else 'linux'
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--os', choices=('windows', 'linux'), default=this_system)
    parser.add_argument('--game', type=Path, help='the Portal 2 folder, or one with copies of the modules')
    parser.add_argument('--write', action='store_true')
    parser.add_argument('--self-test', action='store_true')
    arguments = parser.parse_args()

    if arguments.self_test:
        return self_test()

    if arguments.os != this_system and not arguments.game:
        parser.error('--game is needed for the other system')

    signatures, _, modules = read_source(REPO / 'src', arguments.os)
    game = Game(arguments.game or installed_game(), arguments.os, modules)
    edits = {}

    for signature in signatures:
        image = game.image(signature.module)
        if not signature.pattern or not image or any(name in signature.name for name in WHOLE):
            continue

        if len(image.find(signature.pattern)) != 1:
            print(f'{signature.name}  doesn\'t fit in one place; see scripts/check_signatures.py')
            continue

        start, end = shortest(signature, image)
        size = len(signature.pattern.values)
        if end - start == size:
            continue

        text = text_between(signature, start, end)
        print(f'{signature.name}  {size} -> {end - start}  from byte {start}: {text}')
        if signature.strings:
            edits.setdefault(signature.source, []).append((signature.strings, text))
        else:
            print('    both systems share it: shorten it by hand')

    for source, changes in edits.items() if arguments.write else ():
        path = REPO / 'src' / source
        code = path.read_text(encoding='utf-8')
        for (start, end), text in sorted(changes, reverse=True):
            code = f'{code[:start]}"{text}"{code[end:]}'

        path.write_text(code, encoding='utf-8', newline='\n')

    return 0


if __name__ == '__main__':
    sys.exit(main())
