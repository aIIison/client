"""The game's spoken lines: which voice file says which English subtitle, read from the installed Portal 2."""

import re
import struct
import zlib
from pathlib import Path

GAME_FOLDERS = ('portal2', 'portal2_dlc1', 'portal2_dlc2')

# the names a subtitle can start with. src/features/subtitles/subtitle_text.cpp has the same ones.
SPEAKERS = ('GLaDOS', 'Wheatley', 'Defective Turret', 'Core 1', 'Core 2', 'Core 3', 'Announcer', 'Cave Johnson', 'Caroline')


def archive_entries(directory):
    """Yields (name, archive number, offset, length, first bytes) for each file in a pak01_dir.vpk."""
    data = directory.read_bytes()
    signature, version, tree_size = struct.unpack_from('<III', data)
    assert signature == 0x55AA1234, f'{directory} is not a VPK'
    at = 12 if version == 1 else 28

    def text():
        nonlocal at
        end = data.index(b'\0', at)
        value = data[at:end].decode('latin-1')
        at = end + 1
        return value

    while extension := text():
        while folder := text():
            while name := text():
                _, preload, archive, offset, length, _ = struct.unpack_from('<IHHIIH', data, at)
                at += 18
                yield f'{folder}/{name}.{extension}'.lower(), archive, offset, length, data[at:at + preload]
                at += preload


def voice_files(game):
    """Every voice file of the game: its name under sound/, and where its bytes are."""
    found = {}
    for folder in GAME_FOLDERS:
        directory = game / folder / 'pak01_dir.vpk'
        for name, archive, offset, length, first in archive_entries(directory):
            if name.startswith('sound/vo/') and name.endswith(('.wav', '.mp3')):
                found[name[len('sound/'):]] = (directory.with_name(f'pak01_{archive:03}.vpk'), offset, length, first)
    return found


def read_voice(place):
    archive, offset, length, first = place
    if not length:
        return first
    with archive.open('rb') as file:
        file.seek(offset)
        return first + file.read(length)


def subtitles(game):
    """The English subtitles by sound name; a later game folder's replace an earlier one's."""
    texts = {}
    for folder in GAME_FOLDERS:
        file = game / folder / 'resource/subtitles_english.txt'
        if file.exists():
            for name, text in re.findall(r'^\s*"([^"\n]+)"\s+"((?:[^"\\\n]|\\.)*)"', file.read_text('utf-16'), re.M):
                texts[name.lower()] = text
    return texts


def sounds_with_voice(game):
    """The voice files each sound name plays."""
    sounds = {}
    for folder in GAME_FOLDERS:
        for file in sorted((game / folder / 'scripts').glob('*sound*.txt')):
            text = file.read_text('latin-1')
            for name, body in re.findall(r'^"?([\w.\- ]+)"?\s*\r?\n\{(.*?)^\}', text, re.M | re.S):
                waves = re.findall(r'"?wave"?\s+"[^"\w]*(vo[/\\][^"]+)"', body, re.I)
                if waves:
                    sounds[name.lower()] = [wave.lower().replace('\\', '/') for wave in waves]
    return sounds


def shown_words(text):
    """A subtitle's words as they are shown: without its tags, and without the speaker's name before it."""
    text = re.sub(r'<[^>]*>', '', text).replace('\\"', '"').replace('\\n', ' ').strip()
    for speaker in SPEAKERS:
        text = text.removeprefix(f'{speaker}:')
    return text.split()


def subtitle_key(name):
    """The number a compiled subtitle file (.dat) keeps instead of the sound's name."""
    return zlib.crc32(name.lower().encode('latin-1'))


def all_lines(game):
    """(voice file, sound name, words) for each spoken line, one per voice file."""
    texts = subtitles(game)
    files = voice_files(game)
    lines = {}
    for name, waves in sorted(sounds_with_voice(game).items()):
        words = shown_words(texts.get(name, ''))
        for wave in waves:
            if words and wave in files:
                lines.setdefault(wave, (name, words))
    return [(wave, files[wave], name, words) for wave, (name, words) in sorted(lines.items())]
