#!/usr/bin/env python3
"""Looks for every signature of the client in the game's files, without starting the game: what to run after a
Portal 2 update (docs/re/README.md, "After a game update").

    python scripts/check_signatures.py                   this system's installed game
    python scripts/check_signatures.py --os linux --game <folder>     a copy, or the other system's modules
    python scripts/check_signatures.py --old <folder>    and suggests a new place for each one that broke, from the
                                                         modules of before the update
    python scripts/check_signatures.py --list            every signature with its address, not only what broke
    python scripts/check_signatures.py --accept          remembers this build as a good one, once all are found
    python scripts/check_signatures.py --self-test       checks this script

Exits with 1 when one is missing or fits more than once, or can do that at another load address. The game's folder is
only read.
"""
import argparse
import bisect
import collections
import difflib
import json
import os
import re
import struct
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / 'lib'))
from game_image import Image, Pattern
from signature_source import MODULES_HEADER, Signature, read_names_elsewhere, read_source, without_comments

REPO = Path(__file__).resolve().parent.parent
BASELINE = REPO / 'docs' / 're' / 'signatures.json'

# where the game keeps them. the mod's own folder comes first for the modules a mod brings.
ENGINE_FOLDERS = ('', 'bin', 'bin/linux32')
MOD_FOLDERS = ('portal2/bin', 'portal2/bin/linux32')
MOD_MODULES = ('client', 'server', 'matchmaking')

# the closest function: how many pieces of it are looked for, and how much of it is compared.
PIECES = 64
PIECE_SIZE = 7
COMPARED = 3000
MIN_SUGGESTED, MAX_SUGGESTED = 16, 96


# -- the game's files --

def steam_folders():
    if sys.platform != 'win32':
        return [Path.home() / '.local/share/Steam', Path.home() / '.steam/steam']

    import winreg
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r'Software\Valve\Steam') as key:
            return [Path(winreg.QueryValueEx(key, 'SteamPath')[0])]
    except OSError:
        return [Path('C:/Program Files (x86)/Steam')]


def installed_game():
    """The Portal 2 folder, looked for as scripts/lib/game_process.ps1 does."""
    if os.environ.get('P2SR_GAME_ROOT'):
        return Path(os.environ['P2SR_GAME_ROOT'])

    for steam in steam_folders():
        libraries = [steam]
        listed = steam / 'steamapps/libraryfolders.vdf'
        if listed.exists():
            text = listed.read_text(encoding='utf-8', errors='replace')
            libraries += [Path(path.replace('\\\\', '\\')) for path in re.findall(r'"path"\s+"([^"]+)"', text)]

        for library in libraries:
            game = library / 'steamapps/common/Portal 2'
            if (game / 'bin').is_dir():
                return game

    sys.exit('Portal 2 was not found in the Steam libraries; pass --game or set P2SR_GAME_ROOT.')


class Game:
    """The modules of one build, each read once it is asked for."""

    def __init__(self, folder, system, modules):
        self.folder, self.system, self.modules = Path(folder), system, modules
        self.images = {}

    def file(self, module):
        """Where a module's file is, or None."""
        name = self.modules[module][self.system]
        of_mod = MOD_FOLDERS + ENGINE_FOLDERS
        folders = of_mod if module in MOD_MODULES else ENGINE_FOLDERS + MOD_FOLDERS
        files = (self.folder / folder / name for folder in folders)

        return next((path for path in files if path.exists()), None)

    def image(self, module):
        if module not in self.images:
            path = self.file(module)
            self.images[module] = Image(path) if path else None

        return self.images[module]


# -- the check --

class Result:
    """What came of one signature: its places, and what is wrong with it (empty when nothing is)."""

    def __init__(self, signature, places, problem=''):
        self.signature, self.places, self.problem = signature, places, problem


def check_marks(signature, image, place):
    """What is wrong with where the signature's brackets lead."""
    for number, (offset, size) in signature.marks.items():
        start = place + offset
        target = image.leads_to(start, size)

        # an import, or a place of the module.
        if isinstance(target, str) or (target is not None and image.contains(target)):
            continue

        # a numbered part can be a number or any other bytes. what the plain brackets are around always leads on.
        if target is not None or number == 0:
            name = f'[{number}: ]' if number else '[ ]'
            return f'its {name} at {image.address(start)} leads to nothing in the module'

    return ''


def check(signature, game):
    image = game.image(signature.module)
    if not image:
        return Result(signature, [], 'its module is not in the folder')

    # a class's name is a text of the module, any other one is exported.
    if signature.is_class:
        place = image.data.find(signature.text.encode() + b'\0')
        return Result(signature, [place] if place >= 0 else [], '' if place >= 0 else 'no class has this name')

    if not signature.pattern:
        return Result(signature, [], '' if signature.text in image.exports else 'neither a signature nor exported')

    places = image.find(signature.pattern)
    if not places:
        return Result(signature, places, 'not found')

    if len(places) > 1:
        return Result(signature, places, 'fits more than once')

    if not image.fits_once(signature.pattern):
        return Result(signature, places, 'doesn\'t fit in one place at every load address')

    return Result(signature, places, check_marks(signature, image, places[0]))


def fits_in(pattern, game):
    """The modules a pattern fits in; none when the text isn't one."""
    images = [game.image(module) for module in game.modules] if pattern else []
    return sorted(image.name for image in images if image and image.find(pattern, 1))


# -- a suggestion for one that broke --

def closest_places(old, was, new):
    """How alike the function of the new module is that is most like the old one's, and the same place in it. a function
    can have twins, so there can be several."""
    start, end = old.function_at(was)
    values = old.masked(start, min(end, start + COMPARED))
    whole = [at for at in range(len(values) - PIECE_SIZE + 1) if None not in values[at:at + PIECE_SIZE]]
    step = max(1, len(whole) // PIECES)
    functions = new.functions()

    # which functions have pieces of it? a piece that many have says little.
    votes = collections.Counter()
    for at in whole[::step]:
        places = new.find(Pattern(values[at:at + PIECE_SIZE]), 20)
        for owner in {bisect.bisect_right(functions, place) - 1 for place in places if new.is_code(place)}:
            votes[owner] += 1 / len(places)

    best, found = 0, []
    for owner, _ in votes.most_common(5):
        if owner < 0:
            continue

        function, stop = new.function_at(functions[owner])
        other = new.masked(function, min(stop, function + COMPARED))
        matcher = difflib.SequenceMatcher(None, values, other, autojunk=False)
        if matcher.ratio() < best:
            continue

        # the same place comes after the shared bytes before it.
        before = [block for block in matcher.get_matching_blocks() if block.a <= was - start]
        place = function + (before[-1].b + was - start - before[-1].a if before else 0)
        found = found + [place] if matcher.ratio() == best else [place]
        best = matcher.ratio()

    return best, sorted(found)


def unique_signature(image, place):
    """The bytes from a place on, as many as it takes to fit nowhere else; None when that is too many."""
    values = image.masked(place, place + MAX_SUGGESTED)

    for size in range(MIN_SUGGESTED, len(values) + 1):
        pattern = Pattern(values[:size])
        if values[size - 1] is not None and image.fits_once(pattern):
            return pattern

    return None


def old_place(signature, old, baseline):
    """Where a signature was in the old module: where it fits, or where it was in the last good build if that is it."""
    places = old.find(signature.pattern)
    if len(places) == 1:
        return places[0]

    known = baseline.get('signatures', {}).get(signature.name)
    if known and baseline['modules'].get(old.name) == old.sha256:
        return int(known, 16) - old.base

    return None


def suggest(signature, old, new, baseline):
    """Lines about where a broken signature's code probably is now."""
    if not old or not new or not signature.pattern:
        return []

    was = old_place(signature, old, baseline)
    if was is None:
        return ['the old module has no single place for it either']

    start, _ = old.function_at(was)
    lines = [f'was at {old.address(was)}, in the function at {old.address(start)}']
    alike, places = closest_places(old, was, new)
    if not places:
        return lines + ['nothing in the new module is like it']

    if len(places) > 1:
        lines.append(f'{len(places)} functions are equally like it')

    for place in places:
        function, _ = new.function_at(place)
        pattern = unique_signature(new, place)
        lines.append(f'closest: {new.address(place)}, in the function at {new.address(function)}, {alike:.0%} alike')
        lines.append(f'    unique there, without marks: {pattern}' if pattern else '    no short signature is unique')

    return lines


# -- the fixed numbers --

def fixed_numbers(source, unchanged):
    """How many slots and offsets the declarations of each module have, except those of the unchanged ones."""
    counts = collections.defaultdict(list)

    for path in sorted((source / 'source_sdk').glob('*/*.h')):
        folder = path.parent.name
        if any(folder in name for name in unchanged):
            continue

        text = without_comments(path.read_text(encoding='utf-8'))
        slots = len(re.findall(r'\bVirtual<', text))
        offsets = len(re.findall(r'\boffsetof\(|\bfield<', text))
        if slots or offsets:
            counts[folder].append(f'{path.name} ({slots} slots, {offsets} offsets)')

    return counts


# -- the report --

def report(results, game, old, baseline, show_all):
    """Prints what broke, or everything. How many broke."""
    known = baseline.get('signatures', {})
    broken = 0

    for result in results:
        signature = result.signature
        if not result.problem and not show_all:
            continue

        image = game.image(signature.module)
        places = ' '.join(image.address(place) for place in result.places) if image else ''
        print(f'{signature.name}  {game.modules[signature.module][game.system]}  {places}  {result.problem}'.rstrip())
        if not result.problem:
            continue

        broken += 1
        print(f'    src/{signature.source}:{signature.line}')
        if signature.name in known:
            print(f'    {known[signature.name]} in the last good build')

        for line in suggest(signature, old and old.image(signature.module), image, baseline):
            print(f'    {line}')

    return broken


def report_loose(loose, game, baseline, show_all):
    """The same for the patterns that name no module: where one doesn't fit any more, compared with the good build."""
    known = baseline.get('compared', {})
    fits = {signature.text: fits_in(signature.pattern, game) for signature in loose}
    broken = 0

    for signature in loose:
        now = fits[signature.text]
        lost = sorted(set(known.get(signature.text, '').split()) - set(now))
        if lost or not signature.pattern:
            broken += 1
            problem = f'no longer fits in {", ".join(lost)}' if lost else 'is not written as a pattern'
            print(f'src/{signature.name}  {problem}')
        elif show_all:
            print(f'src/{signature.name}  {", ".join(now) or "in no module: the other system has it, or it broke"}')

    return broken, fits


def report_names_elsewhere(names):
    """The same for the names that aren't looked up. A C++ name is one system's: one that stands for both is two names
    without the comma between them."""
    broken = [name for name, text in names.items() if text.startswith(('?', '_Z'))]
    for name in broken:
        print(f'{name}  has one C++ name for both systems')

    return len(broken)


def report_changes(game, baseline, source, names_elsewhere):
    """Which modules aren't the last good build's, and what this script can't check in them."""
    good = baseline.get('modules', {})
    images = [image for image in game.images.values() if image]
    unchanged = [image.name for image in images if good.get(image.name) == image.sha256]
    changed = sorted(image.name for image in images if image.name not in unchanged)
    if not changed:
        print('The modules are those of the last good build.')
        return

    print(f'Not the modules of the last good build: {", ".join(changed)}')
    print('Not checked here, look at them with REA: slots, offsets and the numbers beside patches. In src/source_sdk:')
    for folder, files in fixed_numbers(source, unchanged).items():
        print(f'    {folder}: {", ".join(files)}')

    print(f'And the exports whose declaration names no module of {MODULES_HEADER}: {", ".join(names_elsewhere)}')


def accept(results, fits, game, baselines):
    """Keeps this build's hashes, and where everything is in it, as the last good ones."""
    baselines[game.system] = {
        'modules': {image.name: image.sha256 for image in game.images.values() if image},
        'signatures': {result.signature.name: game.image(result.signature.module).address(result.places[0])
                       for result in results if result.places},
        'compared': {text: ' '.join(modules) for text, modules in fits.items() if modules},
    }
    BASELINE.write_text(json.dumps(baselines, indent=1, sort_keys=True) + '\n', encoding='utf-8', newline='\n')
    print(f'Kept as the last good build in {BASELINE.relative_to(REPO).as_posix()}.')


# -- the test of this script, on made-up files --

TEST_MODULES = '''
    inline constexpr const char* engine{ os::linux_build ? "engine.so" : "engine.dll" };
    inline constexpr const char* server{ os::linux_build ? "server.so" : "server.dll" };
    inline Module engine( ) {
        return known( module_files::engine );
    }
    inline Module server( ) {
        return known( module_files::server );
    }
'''
TEST_SOURCE = '''
class CPlayer final : public Interface { // not this one: { engine, "11 22" }
    static inline Function< bool( CPlayer* player ) > Holds{ engine, "55 8B | EC "
                                                                     "[E8 ? ? ? ?]", "53 [1: ? ?] " "5B" };
    struct Hand { Signature grip{ sdk::server, "AA BB", nullptr }; };
    static constexpr const char* code{ "8B 81 90 09 00 00 C3" };
    static constexpr const char* no_blank{ "8B 81 9009 00 00 C3" };
};
Signature both{ engine, "90 90" };
Signature checks[]{ { engine, nullptr, "CC" }, { server, "DD" } };
MethodTable< CPlayer > table{ server, class_name( ".?AVCPlayer@@" ), "7CPlayer" };
MethodTable< CPlayer > on_linux{ server, class_name( nullptr ), "8CElevator" };
MethodTable< CPlayer > by_slot{ server, "EE 11", "EE 22", 5 };
'''


TEST_NAMES = '''
Exported< Free< int( int count ) > > here{ engine, "here" };
Exported< WinApi< void( ) > > Sleep{ kernel32, "Sleep" };
Exported< void( CMutex* mutex ) > Lock{ mutexes, "?Lock@CMutex@@QAEXXZ", "lock" };
Exported< void( CMutex* mutex ) > Unlock{ mutexes, "?Unlock@CMutex@@QAEXXZ" "unlock" };
'''


def made_up_pe(code):
    """A PE with one section of code at 0x1000, and no directories."""
    headers = bytearray(0x200)
    headers[:2] = b'MZ'
    struct.pack_into('<I', headers, 0x3c, 0x40)
    struct.pack_into('<IHH12xHH', headers, 0x40, 0x4550, 0x14c, 1, 0xe0, 0)
    struct.pack_into('<I', headers, 0x58 + 28, 0x10000000)
    struct.pack_into('<II', headers, 0x58 + 56, 0x1000 + len(code), len(headers))
    struct.pack_into('<IIII12xI', headers, 0x138 + 8, len(code), 0x1000, len(code), len(headers), 0x20000000)
    return bytes(headers) + code


def made_up_elf(code):
    """An ELF with one segment of code at 0x1000, and no symbols."""
    header = struct.pack('<16sHHIIIIIHHHHHH', b'\x7fELF\x01', 3, 3, 1, 0, 52, 0, 0, 52, 32, 1, 0, 0, 0)
    segment = struct.pack('<IIIIIIII', 1, 84, 0x1000, 0, len(code), len(code) + 16, 5, 0x1000)
    return header + segment + code


def test_source(folder):
    """What is read from a source folder, for each system."""
    (folder / 'source_sdk').mkdir()
    (folder / 'source_sdk/game_modules.h').write_text(TEST_MODULES, encoding='utf-8')
    (folder / 'player.h').write_text(TEST_SOURCE, encoding='utf-8')

    declared, loose, modules = read_source(folder, 'windows')
    texts = {signature.name: (signature.module, signature.text) for signature in declared}
    assert texts == {
        'CPlayer::Holds': ('engine', '55 8B | EC [E8 ? ? ? ?]'),
        'CPlayer::Hand::grip': ('server', 'AA BB'),
        'both': ('engine', '90 90'),
        'checks[1]': ('server', 'DD'),
        'table': ('server', '.?AVCPlayer@@'),
        'by_slot': ('server', 'EE 11'),
    }, texts
    assert declared[0].marks == {0: (3, 5)} and str(declared[0].pattern) == '55 8B EC E8 ? ? ? ?'
    assert [signature.text for signature in loose] == ['8B 81 90 09 00 00 C3', '8B 81 9009 00 00 C3']
    assert loose[0].pattern and not loose[1].pattern
    assert modules['server'] == {'windows': 'server.dll', 'linux': 'server.so'}

    declared, _, _ = read_source(folder, 'linux')
    texts = {signature.name: signature.text for signature in declared}
    assert texts == {
        'CPlayer::Holds': '53 [1: ? ?] 5B',
        'both': '90 90',
        'checks[0]': 'CC',
        'checks[1]': 'DD',
        'table': '7CPlayer',
        'on_linux': '8CElevator',
        'by_slot': 'EE 22',
    }, texts
    assert all(signature.is_class == (signature.name in ('table', 'on_linux')) for signature in declared)


def test_names_elsewhere(folder):
    """The exports of the systems' own modules, one of them without its comma."""
    (folder / 'source_sdk').mkdir()
    (folder / 'source_sdk/threads.h').write_text(TEST_NAMES, encoding='utf-8')
    names = read_names_elsewhere(folder, ['engine'])
    assert names == {'Sleep': 'Sleep', 'Lock': '', 'Unlock': '?Unlock@CMutex@@QAEXXZunlock'}, names


def test_search(folder):
    """What fits in both formats, and where its brackets lead."""
    call = b'\xe8' + struct.pack('<i', -8)
    for system, name, build in (('windows', 'engine.dll', made_up_pe), ('linux', 'engine.so', made_up_elf)):
        code = b'\x55\x8b\xec' + call + b'\x11\x22\x11\x11\x22\x33' + b'\xe8' + struct.pack('<i', 0x7000)
        (folder / name).write_bytes(build(code))
        game = Game(folder, system, {'engine': {system: name}})
        image = game.image('engine')
        base = 0x1000

        def places(text):
            return image.find(Signature('', 'engine', text, '', 0).pattern)

        assert places('55 8B EC') == [base] and places('55 ? EC E8') == [base] and places('55 8C') == []
        assert places('11 22') == [base + 8, base + 11] and places('11 11 22 33') == [base + 10]
        assert places('? 33 E8') == [base + 12]

        # nothing beyond the end of the file fits.
        assert places('70 00 00 11') == []

        # a call to the start, and one to outside.
        assert image.leads_to(base + 3, 5) == base
        good = Signature('good', 'engine', '55 8B EC [E8 ? ? ? ?]', '', 0)
        bad = Signature('bad', 'engine', '22 33 [E8 ? ? ? ?]', '', 0)
        assert check_marks(good, image, base) == '' and 'leads to nothing' in check_marks(bad, image, base + 12)

        # without the comma between them, two signatures are one text that fits nowhere.
        for text in ('55 8B EC11 22', '55 8B EC [E8 ? ? ? ?]11 22 33'):
            assert check(Signature('forgotten', 'engine', text, '', 0), game).problem, text


def test_load_addresses(folder):
    """Two places that differ in the file, but not once the loader has written the address in the second one."""
    first = bytes.fromhex('558bec51 53565790 0102030405060708 09')
    second = bytes.fromhex('558bec51 53560010 0102030405060708 0a')
    for system, name, build in (('windows', 'engine.dll', made_up_pe), ('linux', 'engine.so', made_up_elf)):
        (folder / name).write_bytes(build(first + second))
        game = Game(folder, system, {'engine': {system: name}})
        image = game.image('engine')
        image.relocated = {0x1000 + len(first) + 4: None}

        # only the last byte tells them apart.
        short, whole = (Signature('', 'engine', first[:size].hex(' ').upper(), '', 0) for size in (16, 17))
        assert len(image.find(short.pattern)) == 1 and 'every load address' in check(short, game).problem
        assert not check(whole, game).problem
        assert unique_signature(image, 0x1000).values == whole.pattern.values

        # with the address written out, the second one fits only where the file wants to be loaded.
        assert 'every load address' in check(Signature('', 'engine', second.hex(' ').upper(), '', 0), game).problem


def test_own_function(folder):
    """The loader writes the same distance to a function of the module itself at every start."""
    called = bytes.fromhex('e8 fcffffff 8d65f45b')
    alike = bytes.fromhex('e8 6cfeffff 8d65f45b')
    (folder / 'engine.so').write_bytes(made_up_elf(called + alike))
    image = Image(folder / 'engine.so')
    place, function = 0x1001, 0x1005 - 0x194
    image.relocated, image.symbols, image.calls = {place: None}, {place: function}, {place}

    assert image.find(Pattern([*alike[2:]])) == [0x100b] and not image.fits_once(Pattern([*alike[2:]]))


def test_suggestion(folder):
    """A function that moved and changed a byte is found again."""
    filler = bytes((index * 37 + index // 7) % 251 for index in range(0x400)).replace(b'\xe8', b'\x01')
    function = bytes((index * 91 + 13) % 229 for index in range(0x60))
    changed = function[:0x20] + b'\xf1' + function[0x21:]

    def call(target, place):
        return b'\xe8' + struct.pack('<i', target - place - 5) + b'\x90' * 11

    images = []
    for name, start, body in (('old.dll', 0x100, function), ('new.dll', 0x200, changed)):
        code = call(start, 0) + filler[0x10:start] + body + filler[start:]
        (folder / name).write_bytes(made_up_pe(code))
        images.append(Image(folder / name))

    alike, places = closest_places(images[0], 0x1130, images[1])
    assert places == [0x1230] and 0.5 < alike < 1, (alike, places)


def self_test():
    for test in (test_source, test_names_elsewhere, test_search, test_load_addresses, test_own_function,
                 test_suggestion):
        with tempfile.TemporaryDirectory() as folder:
            test(Path(folder))

    print('ok')
    return 0


def main():
    this_system = 'windows' if sys.platform == 'win32' else 'linux'
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--os', choices=('windows', 'linux'), default=this_system)
    parser.add_argument('--game', type=Path, help='the Portal 2 folder, or one with copies of the modules')
    parser.add_argument('--old', type=Path, help='the same from before the update')
    parser.add_argument('--source', type=Path, default=REPO / 'src', help='the source folder, for a copy of it')
    parser.add_argument('--list', action='store_true')
    parser.add_argument('--accept', action='store_true')
    parser.add_argument('--self-test', action='store_true')
    arguments = parser.parse_args()

    if arguments.self_test:
        return self_test()

    if arguments.os != this_system and not arguments.game:
        parser.error('--game is needed for the other system')

    signatures, loose, modules = read_source(arguments.source, arguments.os)
    game = Game(arguments.game or installed_game(), arguments.os, modules)
    old = Game(arguments.old, arguments.os, modules) if arguments.old else None
    baselines = json.loads(BASELINE.read_text(encoding='utf-8')) if BASELINE.exists() else {}
    baseline = baselines.get(arguments.os, {})

    # what fits, and what broke.
    results = [check(signature, game) for signature in signatures]
    broken = report(results, game, old, baseline, arguments.list)
    broken_loose, fits = report_loose(loose, game, baseline, arguments.list)
    names_elsewhere = read_names_elsewhere(arguments.source, modules)
    broken += broken_loose + report_names_elsewhere(names_elsewhere)

    names = sum(not signature.pattern for signature in signatures)
    print(f'{len(signatures) - names} signatures and {names} names on {arguments.os}, and {len(loose)} patterns that '
          f'name no module: {broken} broken')
    report_changes(game, baseline, arguments.source, names_elsewhere)

    if broken:
        return 1

    if arguments.accept:
        accept(results, fits, game, baselines)

    return 0


if __name__ == '__main__':
    sys.exit(main())
