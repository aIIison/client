#!/usr/bin/env python3
"""Checks the rules of docs/style.md that a machine can judge; scripts/format.ps1 -Check runs it.

    python scripts/check_style.py [file ...]     checks these files, or the whole repository
    python scripts/check_style.py --self-test    checks this script
"""
import re
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
FOLDERS = ('src', 'sdk', 'tests', 'tools', 'examples', 'mods')

MAX_COMMENT_LINES = 3
MAX_FUNCTION_LINES = 100
MAX_FILE_LINES = 1000
MAX_TEST_FILE_LINES = 1500

# our old names for the engine's own types.
SDK_NAMES = {
    'con_command_base_t': 'ConCommandBase',
    'con_command_t': 'ConCommand',
    'con_var_t': 'ConVar',
    'key_values_t': 'KeyValues',
    'recv_prop_t': 'RecvProp',
    'recv_table_t': 'RecvTable',
    'client_class_t': 'ClientClass',
    'server_globals_t': 'CGlobalVars',
    'client_globals_t': 'CGlobalVarsBase',
    'utl_vector_t': 'CUtlVector',
    'utl_map_t': 'CUtlMap',
    'utl_linked_list_t': 'CUtlLinkedList',
    'material_sort_info_t': 'MaterialSortInfo_t',
    'cmd_alias_t': 'cmdalias_t',
    'field_type_t': 'fieldtype_t',
    'material_handle_t': 'MaterialHandle_t',
    'title_data_field_t': 'TitleDataFieldsDescription_t',
    'entity_handle_t': 'CBaseHandle',
}

# what hides code from a plain search: raw strings, strings, characters (not a digit separator) and comments.
TOKEN = re.compile(r'''R"([^()\\\s"]*)\(.*?\)\1"|"(?:[^"\\\n]|\\.)*"|(?<![0-9a-fA-F])'(?:[^'\\\n]|\\.)+'|//[^\n]*|/\*.*?\*/''', re.S)
SDK_NAME = re.compile(r'\b(' + '|'.join(SDK_NAMES) + r')\b')
BOOL_QUERY = re.compile(r'\bbool\s+(?:\w+::)*((?:is|has)_\w+)\s*\(')
# a rank in quotes ("#12") isn't one.
ISSUE_NUMBER = re.compile(r'(?<![\w&#"])#\d{2,}\b')
LAMBDA = re.compile(r'(?<![\w\])])\[[^\[\]]*\]\s*(?:\([^{};]*\)[^{};()]*)?\{')
FORCED_INLINE = re.compile(r'__forceinline|always_inline')
CONSTEXPR = re.compile(r'\b((?:(?:static|inline)\s+)*)constexpr\b((?:\s+(?:static|inline)\b)*)(?!\s*\()')
# the code before a brace that only opens a namespace, or extern "C".
NAMESPACE = re.compile(r'(?:\bnamespace\b[\w\s:]*|\bextern\s+"")\s*$')
LIMIT = re.compile(r'(?<!\( )std::numeric_limits<[^<>]*>::\w+\( \)')
AVOIDED = re.compile(r'\bNULL\b|\bdynamic_cast\b|\btypeid\b')
STANDARD_HEADER = re.compile(r'#include <[a-z_]+>$')
GUARD = re.compile(r'\t*if\(.*\)$')
LEAVES = re.compile(r'\t+(?:return\b.*|continue|break);$')
OPENS_BODY = re.compile(r'\t*(?:(?:else )?(?:if|for|while)\b.*|else) ?\{$')
CONSTANT = re.compile(r'\bconstexpr\b[^(){}=;]*?\b(\w+)\s*(?:\[[^\]]*\]\s*)*[{=]')
ENUMERATOR = re.compile(r'(?m)^\t+([A-Z][A-Z0-9_]{3,})\b\s*(?:=[^,\n]*)?,')
# the public SDK's headers that a comment names beside a value of the engine's.
SDK_HEADER = re.compile(r'\b(?:const|shareddefs|bspfile|bspflags|protocol|dt_common|in_buttons|demofile|studio|iconvar)\.h\b')

# where the game's functions, variables and code are described; a test has made-up ones.
GAME_FOLDERS = ('src/source_sdk/', 'src/util/memory/', 'tests/')
GAME_POINTER = re.compile(r'\b(?:method|winapi)_pointer_t\b')
GAME_DECLARATION = re.compile(
    r'\b(?:Signature|(?:Function|Method|Global|Export|ExportedMethod|ExportedGlobal|WinApi|VMT)\s*<[^;{}]*>)'
    r'\s+(\w+)\s*(?:\[\w*\]\s*)?\{')
SIGNATURE_MARK = re.compile(r'\[(?:[1-4]:)?|[\]|]')
SIGNATURE_BYTE = re.compile(r'[0-9A-F]{2}|\?')

FUNCTION = re.compile(
    r'^\t*(?!(?:namespace|struct|class|enum|union|if|for|while|switch|else|do|case|catch|return)\b)[^=;\[]*\)[^=;\[]*\{$')


def separate(text):
    """The code with its strings and comments blanked, and the comments alone, both line by line."""
    comments = {}

    def blank(match):
        token = match[0]
        if token.startswith('/'):
            first = text.count('\n', 0, match.start()) + 1
            comments.update(enumerate(token.split('\n'), first))
            return '\n' * token.count('\n')
        return '""' + '\n' * token.count('\n')

    return TOKEN.sub(blank, text).split('\n'), comments


def matching_brace(code, start):
    """Where the brace that opens at `start` closes."""
    depth = 0
    for at in range(start, len(code)):
        depth += {'{': 1, '}': -1}.get(code[at], 0)
        if depth == 0:
            return at
    return len(code)


def nested_conditions(code):
    """Where a ?: stands inside another one."""
    active = [False]
    for match in re.finditer(r'[?()\[\]{},;]', code):
        sign = match[0]
        if sign in '([{':
            active.append(False)
        elif sign in ')]}':
            if len(active) > 1:
                active.pop()
        elif sign in ',;':
            active[-1] = False
        else:
            if any(active):
                yield match.start()
            active[-1] = True


def names_function(code, start):
    """Is what is declared here, from its type on, a function? Then its parameters come first, outside any < >."""
    depth = 0
    # ( * starts a pointer to a function, which is a variable.
    for match in re.compile(r'\boperator\b|\(\s*\*|[<>({\[=;]').finditer(code, start):
        sign = match[0]
        if sign in '<>':
            depth += 1 if sign == '<' else -1
        elif depth == 0:
            return sign in ('(', 'operator')
    return False


def at_namespace_scope(code, at):
    """Is this place outside every class and function?"""
    outer = []
    for match in re.finditer(r'[{}]', code[:at]):
        if match[0] == '{':
            outer.append(bool(NAMESPACE.search(code, max(0, match.start() - 200), match.start())))
        elif outer:
            outer.pop()
    return all(outer)


def wrong_constants(code, header):
    """Where a constexpr says inline too often, or a header's constant says it too little."""
    for match in CONSTEXPR.finditer(code):
        words = (match[1] + match[2]).split()
        if names_function(code, match.end()):
            if 'inline' in words:
                yield match.start(), 'inline constexpr on a function: constexpr says inline already'
            continue

        if 'static' in words and 'inline' in words:
            yield match.start(), 'static inline constexpr: a constant is static constexpr in a class, inline constexpr in a header'
        elif header and 'inline' not in words and at_namespace_scope(code, match.start()):
            yield match.start(), 'constexpr in a header: a constant there is inline constexpr'


def long_comments(lines):
    """The first line and the length of each comment block that is too long."""
    first = None
    for number, line in enumerate([*lines, ''], 1):
        if line.lstrip().startswith('//') and 'clang-format on' not in line:
            first = first or number
            continue
        if first and number - first > MAX_COMMENT_LINES:
            yield first, number - first
        first = None


def without_tables(lines):
    """The lines with those between clang-format off and on emptied."""
    kept = []
    table = False
    for line in lines:
        if 'clang-format o' in line:
            table = 'clang-format off' in line
        kept.append('' if table else line)
    return kept


def long_functions(code_lines):
    """The first line and the length, without blank lines, of each function that is too long."""
    for index, line in enumerate(code_lines):
        if not FUNCTION.match(line):
            continue
        depth = len(line) - len(line.lstrip('\t'))
        length = 0
        for inner in code_lines[index + 1:]:
            # a parameter list of several lines ends deeper than its function.
            if inner.lstrip('\t').startswith('}') and len(inner) - len(inner.lstrip('\t')) <= depth:
                break
            length += bool(inner.strip())
        if length > MAX_FUNCTION_LINES:
            yield index + 1, length


def indent(line):
    return len(line) - len(line.lstrip('\t'))


def needless_braces(code_lines, lines):
    """Where a body of one statement on one line stands in braces."""
    for index, (opening, body, closing) in enumerate(zip(code_lines, code_lines[1:], code_lines[2:])):
        if not OPENS_BODY.match(opening) or lines[index + 1].lstrip().startswith('//'):
            continue
        one_statement = body.endswith(';') and indent(body) == indent(opening) + 1
        if one_statement and closing == '\t' * indent(opening) + '}':
            yield index + 1


def cramped_guards(code_lines, lines):
    """Where the next step follows a guard clause without a blank line."""
    for index, (condition, leaving, after) in enumerate(zip(code_lines, code_lines[1:], lines[2:])):
        if not GUARD.match(condition) or not LEAVES.match(leaving) or indent(leaving) != indent(condition) + 1:
            continue
        if after.strip() and not after.lstrip().startswith(('}', 'else', 'case ', 'default:', '#')):
            yield index + 2


def unsorted_headers(lines):
    """Where a standard header stands before one that comes after it in the alphabet."""
    for index, (first, second) in enumerate(zip(lines, lines[1:])):
        if STANDARD_HEADER.match(first) and STANDARD_HEADER.match(second) and first > second:
            yield index + 2


def plain_name(name):
    """SIGNONSTATE_NEW and signon_state_new are the same name."""
    return name.replace('_', '').lower()


def engine_names():
    """The engine's constants that src/source_sdk declares."""
    names = {}
    for path in (REPO / 'src/source_sdk').rglob('*.h'):
        code = '\n'.join(separate(path.read_text(encoding='utf-8'))[0])
        for name in [*CONSTANT.findall(code), *ENUMERATOR.findall(code)]:
            if '_' in name and name == name.upper():
                names[plain_name(name)] = name
    return names


def engine_values(code_lines, comments, engine):
    """The engine's constants outside src/source_sdk: one it declares already, or one whose comment names its header."""
    for number, line in enumerate(code_lines, 1):
        constant = CONSTANT.search(line)
        if constant and plain_name(constant[1]) in engine:
            yield number, f'{constant[1]}: the engine\'s own, use sdk::{engine[plain_name(constant[1])]}'
        elif constant or 'enum ' in line:
            if any(SDK_HEADER.search(comments.get(near, '')) for near in (number, number - 1, number - 2)):
                yield number, 'a value of the engine\'s: declare it in src/source_sdk/ under the SDK\'s name'


def game_descriptions(text, code):
    """What describes the game outside src/source_sdk: where it stands, and what to do instead."""
    for match in GAME_POINTER.finditer(code):
        yield code.count('\n', 0, match.start()) + 1, f'{match[0]}: call the function that src/source_sdk/ declares, and keep no pointer to it'

    for match in GAME_DECLARATION.finditer(code):
        yield code.count('\n', 0, match.start()) + 1, f'{match[1]}: declare what the game has in src/source_sdk/, in its class'

    for match in TOKEN.finditer(text):
        if match[0][0] != '"':
            continue

        words = SIGNATURE_MARK.sub(' ', match[0][1:-1]).split()
        if len(words) >= 5 and all(map(SIGNATURE_BYTE.fullmatch, words)):
            yield text.count('\n', 0, match.start()) + 1, 'bytes of the game\'s code: they are a Signature in src/source_sdk/'


def check(text, name='', engine={}):
    """The places in one file that break a rule: line number, and the rule with what to do instead."""
    lines = text.split('\n')
    outside_tables = without_tables(lines)
    code_lines, comments = separate(text)
    code = '\n'.join(code_lines)
    found = []

    def line_of(offset):
        return code.count('\n', 0, offset) + 1

    most = MAX_TEST_FILE_LINES if name.startswith('tests/') else MAX_FILE_LINES
    if len(lines) > most:
        found.append((1, f'file of {len(lines)} lines (at most {most}): move its second subject to a file of its own'))

    # formatted code between clang-format off and on is a table.
    tidy = [code if line else '' for code, line in zip(code_lines, outside_tables)]

    for number in needless_braces(tidy, lines):
        found.append((number, 'braces around one statement: leave them out'))

    for number in cramped_guards(tidy, lines):
        found.append((number, 'no blank line after a guard clause'))

    for number in unsorted_headers(lines):
        found.append((number, 'standard headers stand in alphabetical order'))

    if not name.startswith('src/source_sdk/'):
        found.extend(engine_values(code_lines, comments, engine))

    if not name.startswith(GAME_FOLDERS):
        found.extend(game_descriptions(text, code))

    for match in LIMIT.finditer(code):
        found.append((line_of(match.start()), f'{match[0]}: put it in parentheses, ( std::numeric_limits< int >::max )( )'))

    # C has no nullptr.
    for match in AVOIDED.finditer('' if name.endswith('.c') else code):
        found.append((line_of(match.start()), f'{match[0]}: docs/style.md, "Errors and types", says what to use instead'))

    for number, comment in comments.items():
        if match := ISSUE_NUMBER.search(comment):
            found.append((number, f'issue number {match[0]} in a comment: say the reason itself, git knows the issue'))

    # the mod API's header is the documentation mod authors read.
    for first, length in long_comments([] if name.startswith('sdk/') else outside_tables):
        found.append((first, f'comment of {length} lines (at most {MAX_COMMENT_LINES}): shorten it, or move the explanation to docs/'))

    for first, length in long_functions(tidy):
        found.append((first, f'function of {length} lines (at most {MAX_FUNCTION_LINES}): give its steps functions of their own'))

    for match in BOOL_QUERY.finditer(code):
        plain = match[1].split('_', 1)[1]
        found.append((line_of(match.start()), f'{match[1]}: a bool has no is_ or has_, name it {plain} or say what it means'))

    for match in SDK_NAME.finditer(code):
        found.append((line_of(match.start()), f'{match[1]}: the engine\'s own types have Valve\'s names, use {SDK_NAMES[match[1]]}'))

    for offset in nested_conditions(code):
        found.append((line_of(offset), '?: inside another ?: : use if and return, or name the inner result'))

    for match in FORCED_INLINE.finditer(code):
        found.append((line_of(match.start()), f'{match[0]}: nothing is force-inlined, write inline only where a header needs it'))

    for offset, message in wrong_constants(code, name.endswith('.h')):
        found.append((line_of(offset), message))

    for match in LAMBDA.finditer(code):
        body = code[match.end():matching_brace(code, match.end() - 1)]
        if body.count(';') > 1:
            found.append((line_of(match.start()), 'lambda with several steps: make it a named function'))

    return sorted(found)


def self_test():
    """Each rule finds its mistake once, and leaves what only looks like it alone."""
    body = '\t\tstep( );\n\n'
    wrong = {
        'issue number': '// see #123.\n',
        'comment of 4': '// a\n// b\n// c\n// d\n',
        'function of 101': '\tvoid f( ) {\n' + body * 101 + '\t}\n',
        'file of': '\n' * 1001,
        'is_open': 'bool Door::is_open( );\nbool has_door{ };\n',
        'ConVar': 'con_var_t* value;\n',
        '?: inside': 'x = a ? b\n : f( c ? d : e );\n',
        'lambda': 'run( [ & ]( int a ) {\n\tstep( a );\n\tstep( a );\n} );\n',
        '__forceinline': '__forceinline int f( );\n',
        'always_inline': '__attribute__( ( always_inline ) ) int f( );\n',
        'on a function': 'inline constexpr list_t< int( ) > f( int a ) {\n\treturn { a };\n}\n',
        'static inline constexpr': 'struct a_t {\n\tstatic inline constexpr list_t< int( ) > b{ };\n};\n',
        'braces around': '\tif( a ) {\n\t\tstep( );\n\t}\n',
        'after a guard': '\tif( a )\n\t\treturn;\n\tstep( );\n',
        'alphabetical': '#include <vector>\n#include <cstdint>\n',
        'in parentheses': 'int a{ std::numeric_limits< int >::max( ) };\n',
        'NULL': 'step( NULL );\n',
        'use sdk::FL_DUCKING': 'inline constexpr int fl_ducking{ 2 };\n',
        'under the SDK': '// LIFE_ALIVE in shareddefs.h.\ninline constexpr int alive{ 0 };\n',
        'keep no pointer': 'method_pointer_t< void( int* ) > m_step{ };\n',
        'winapi_pointer_t': 'winapi_pointer_t< int( ) > m_wait{ };\n',
        'run_frame: declare': 'static inline Method< void( CMap< int >* map ) > run_frame{ engine, nullptr };\n',
        'places: declare': 'static Signature places[]{ a, b };\n',
        'code: they are': 'step( "8B 0D [1: ? ? ? ?] FF" );\n',
        'constexpr in a header': 'namespace a::b {\n\tstruct c_t {\n\t};\n\tconstexpr list_t< int( ) > d{ };\n}\n',
    }
    right = (
        '// clang-format off\n// a table\n// b\n// c\n// d\n// clang-format on\n',
        '// colour &#123;, #1 and "#142".\n// b\n// c\n',
        'const char* text = "// see #123 is /* not";\nint million = 1\'000\'000; // it\'s fine\n',
        'const char* raw = R"x(\nbool is_open( ); // #123\n)x";\n',
        '\tvoid f( ) {\n' + body * 100 + '\t}\n',
        'f( a ? b : c, d ? e : f );\nx = a ? b : c;\ny = a ? b : c;\n',
        'sort( list, [ ]( int a, int b ) {\n\treturn a < b;\n} );\n',
        'namespace a {\n\tinline constexpr int b{ };\n\ttemplate < typename t >\n\tinline constexpr int c = 1;\n\tinline constexpr bool ( *d[] )( ){ e };\n}\n',
        'constexpr int f( ) {\n\tconstexpr int a[]{ 1 };\n\treturn a[ 0 ];\n}\nstruct b_t {\n\tstatic constexpr int c = 1;\n};\n',
        '\tif( a ) {\n\t\t// why.\n\t\tstep( );\n\t}\n\n\tif( a ) {\n\t\tstep( );\n\t\tstep( );\n\t}\n',
        '\tif( a )\n\t\treturn b;\n\telse if( c )\n\t\treturn d;\n\n\tstep( );\n',
        'int a{ ( std::numeric_limits< int >::max )( ) };\n// the flags of const.h.\nint b = c;\n',
        'const auto a = &sdk::B::C;\ndecltype( &sdk::B::C ) m_c{ };\nconst Signature& d{ a };\nbool e{ b.signature( ) };\n',
        'step( "FF 00", "a 00 11 22 33 44", "2024 12 29 10 20" );\n// "8B 0D 11 22 33 44"\n',
        'int list[ 2 ]{ 1, 2 };\ncase_t cases[]{ { a, []( ) { b( ); } }, { c, []( ) { d( ); } } };\nbool history{ };\n',
    )

    engine = {'flducking': 'FL_DUCKING'}
    for expected, text in wrong.items():
        found = check(text, 'a.h', engine)
        assert len(found) == 1 and expected in found[0][1], (expected, found)
    for text in right:
        assert not check(text, 'a.h', engine), (text, check(text, 'a.h', engine))
    assert not check('constexpr int only_here{ };\n', 'a.cpp')
    assert not check('inline Method< void( int* ) > a{ engine, "8B 0D 11 22 33 44" };\n', 'src/source_sdk/a.h')
    assert check('int a;\n/* two\nlines */ con_var_t b;\n')[0][0] == 3


def files_to_check():
    names = subprocess.check_output(['git', 'ls-files', '-co', '--exclude-standard', *FOLDERS], cwd=REPO, text=True)
    return [name for name in names.splitlines() if name.endswith(('.c', '.cpp', '.h'))]


def main():
    self_test()
    if '--self-test' in sys.argv:
        return 0

    names = [Path(name).resolve().relative_to(REPO).as_posix() for name in sys.argv[1:]] or files_to_check()
    engine = engine_names()
    count = 0
    for name in names:
        path = REPO / name
        if not path.exists():
            continue
        for line, message in check(path.read_text(encoding='utf-8'), name, engine):
            print(f'{name}:{line}: {message}')
            count += 1

    if count:
        print(f'{count} places break docs/style.md')
    return 1 if count else 0


if __name__ == '__main__':
    sys.exit(main())
