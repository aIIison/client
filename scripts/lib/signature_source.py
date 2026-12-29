"""The signatures as the client's source declares them (docs/style.md, "The game's functions in one place").

scripts/check_signatures.py and scripts/shorten_signatures.py use it.
"""
import bisect
import collections
import re

from game_image import Pattern

MODULES_HEADER = 'source_sdk/game_modules.h'

STRING = r'"(?:[^"\\\n]|\\.)*"'
STRINGS = rf'{STRING}(?:\s*{STRING})*'
COMMENT = re.compile(rf'({STRING})|//[^\n]*|/\*.*?\*/', re.S)
SCOPE = re.compile(rf'{STRING}|\b(?:class|struct)\s+(\w+)(?:\s+final)?(?:\s*:[^;{{}}()]*)?\s*\{{|\{{|\}}')
MODULE_FILE = re.compile(r'(\w+)\{\s*os::linux_build\s*\?\s*"([^"]+)"\s*:\s*"([^"]+)"')
MODULE_FUNCTION = re.compile(r'inline Module (\w+)\( \) \{\s*return known\( module_files::(\w+) \)')
PATTERN_LIKE = re.compile(r'(?:(?:[0-9A-F]{2}|\?{1,2})(?![0-9A-F?])|\||\]|\[(?:[1-4]:)?|\s)+')
PATTERN_LETTERS = re.compile(r'[0-9A-F?|\[\]:\s]+')
EXPORTED = re.compile(rf'\b(?:Export|ExportedMethod|ExportedGlobal|WinApi)<[^;"]*>\s*(\w+)\{{\s*(\w+)\s*,\s*({STRINGS})\s*([,}}])')
VMT = re.compile(r'\bVMT< [\w:]+ > $')
LIST = re.compile(r'(\w+)(?:\[\w*\])?\{\s*\{')
MARK = re.compile(r'\|\s*|\[(?:([1-4]):)?|\]|[^\s|\[\]]+')


class Signature:
    """One declaration, as this system has it."""

    def __init__(self, name, module, text, source, line, is_class=False):
        self.name, self.module, self.text = name, module, text
        self.source, self.line, self.is_class = source, line, is_class
        self.marks = {}   # number, 0 for [ ] -> (offset, size)
        self.prologue = 0  # how many bytes stand before |
        self.strings = None  # where its string literals start and end in the file, when only this system has them
        self.bare = False    # a plain Signature, not a Function or a Global
        self.pattern = None

        if PATTERN_LIKE.fullmatch(text):
            self.pattern = self._read_marks()

    def _read_marks(self):
        """As parse_marks in src/util/memory/signature.h."""
        values, number, start = [], None, 0

        for token in MARK.finditer(self.text):
            word = token[0]
            if word.startswith('['):
                number, start = int(token[1] or 0), len(values)
            elif word == ']':
                self.marks[number] = (start, len(values) - start)
            elif word.startswith('|'):
                self.prologue = len(values)
            else:
                values.append(None if '?' in word else int(word, 16))

        return Pattern(values)


def without_comments(text):
    """The code with its comments blanked, everything else where it was."""
    return COMMENT.sub(lambda match: match[1] or re.sub(r'[^\n]', ' ', match[0]), text)


def joined(strings):
    """The text of string literals side by side; empty for nullptr."""
    return ''.join(part[1:-1] for part in re.findall(STRING, strings or ''))


def read_modules(source):
    """The functions of game_modules.h that name a module, each with its files on Windows and Linux."""
    text = without_comments((source / MODULES_HEADER).read_text(encoding='utf-8'))
    files = {name: {'windows': windows, 'linux': linux} for name, linux, windows in MODULE_FILE.findall(text)}

    return {function: files[name] for function, name in MODULE_FUNCTION.findall(text)}


def scopes(text):
    """Where the enclosing classes change, and their names from there on."""
    places, names, stack = [0], [''], []

    for token in SCOPE.finditer(text):
        if token[0].startswith('"'):
            continue

        if token[0] == '}':
            stack = stack[:-1]
        else:
            stack = stack + [token[1]]

        places.append(token.end())
        names.append('::'.join(name for name in stack if name))

    return places, names


def read_file(path, source, modules, system):
    """The signatures a file declares, and its patterns that name no module."""
    text = without_comments(path.read_text(encoding='utf-8'))
    relative = path.relative_to(source).as_posix()
    places, names = scopes(text)
    declaration = re.compile(
        rf'(?:\b(\w+)\s*(?:\[\s*\w*\s*\]\s*)?)?\{{\s*(?:sdk::)?({"|".join(modules)})\s*,\s*'
        rf'(?:nullptr|({STRINGS}))'
        rf'(?:\s*,\s*(nullptr|{STRINGS}))?')

    # an entry of a list goes by the list's name and its number there.
    lists = [(match.start(), match[1]) for match in LIST.finditer(text)]
    entries = collections.Counter()

    found, covered = [], []
    for match in declaration.finditer(text):
        covered.append(match.span())
        one_for_both = match[4] is None
        value = joined(match[3] if system == 'windows' or one_for_both else match[4])

        # a VMT by its class's name, as this system's compiler writes that down.
        is_class = one_for_both and bool(VMT.search(text, max(match.start() - 100, 0), match.start()))
        if is_class:
            value = f'.?AV{value}@@' if system == 'windows' else f'{len(value)}{value}'

        name = match[1]
        if not name:
            start, name = max((head for head in lists if head[0] <= match.start()), default=(0, 'unnamed'))
            entries[start] += 1
            name += f'[{entries[start] - 1}]'

        scope = names[bisect.bisect_right(places, match.start()) - 1]
        line = text.count('\n', 0, match.start()) + 1
        if value:
            name = f'{scope}::{name}' if scope else name
            signature = Signature(name, match[2], value, relative, line, is_class)
            signature.strings = None if one_for_both else match.span(3 if system == 'windows' else 4)
            signature.bare = text[:match.start()].endswith('Signature ')
            found.append(signature)

    # patterns that are looked for in a part of a module, or in more than one.
    loose = []
    for literal in re.finditer(STRINGS, text):
        inside = any(start <= literal.start() < end for start, end in covered)
        words = joined(literal[0]).split()
        if not inside and len(words) > 4 and PATTERN_LETTERS.fullmatch(' '.join(words)):
            line = text.count('\n', 0, literal.start()) + 1
            loose.append(Signature(f'{relative}:{line}', None, ' '.join(words), relative, line))

    return found, loose


def read_names_elsewhere(source, modules):
    """The exports whose declaration names no module of game_modules.h, so nobody looks them up: the systems' own, and
    CThreadMutex's, which are tier0's on Windows. What each is called here, and its name when that one is for both
    systems."""
    names = {}
    for path in sorted((source / 'source_sdk').rglob('*.h')):
        for name, module, text, after in EXPORTED.findall(without_comments(path.read_text(encoding='utf-8'))):
            if module not in modules:
                names[name] = joined(text) if after == '}' else ''

    return names


def read_source(source, system):
    """Every signature under a source folder, the patterns that name no module, and the modules."""
    modules = read_modules(source)
    signatures, loose = [], []

    for path in sorted(source.rglob('*')):
        if path.suffix not in ('.h', '.cpp') or 'util/memory' in path.relative_to(source).as_posix():
            continue

        declared, others = read_file(path, source, modules, system)
        signatures += declared
        loose += others

    return signatures, loose, modules
