"""Writes when each word of the game's English lines is spoken: src/ui/screens/hud/subtitle_times.txt.

Only for whoever makes that file again; the client and its build don't need it. The game has no word times, so a speech
model (wav2vec 2.0 out of torchaudio) finds each subtitle's words in its voice file.

    pip install torch torchaudio soundfile num2words
    python tools/subtitle_times/make_times.py [--game "<Portal 2 folder>"] [--report <file>] [--only <part of a name>]
"""

import argparse
import io
import re
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import soundfile
import torch
import torchaudio
from num2words import num2words

import game_lines

ROOT = Path(__file__).resolve().parents[2]
TIMES = ROOT / 'src/ui/screens/hud/subtitle_times.txt'

PROCESSES = 3
THREADS = 6

# the model names a letter this long after it begins, in seconds: measured on 270 words of Windows' own voices, which
# say where each word starts. with it taken off, 95 % of the words are within 0.05 s.
MODEL_DELAY = 0.05

# how long a word's last letter sounds after the model has named it.
LAST_LETTER = 0.12

# a line the model is less sure of than this gets no times: below it are the laughs, the screams and the garbled ones.
LEAST_SURE = 0.5

HEADING = """# when each word of the game's English lines is spoken, made by tools/subtitle_times/make_times.py: a sound's name, then
# start-end for each word of its subtitle, in hundredths of a second.
"""

model = None
letters = {}


def load_model():
    global model
    torch.set_num_threads(THREADS)
    bundle = torchaudio.pipelines.WAV2VEC2_ASR_LARGE_LV60K_960H
    model = bundle.get_model().eval()
    letters.update({letter: number for number, letter in enumerate(bundle.get_labels())})


def number_words(match):
    """A number of a subtitle as it's said: '4%' is four percent, '18th' eighteenth, '1968' nineteen sixty-eight."""
    dollar, digits, ending = match.groups()
    if ending in ('st', 'nd', 'rd', 'th'):
        return f' {num2words(int(digits), to="ordinal")} '

    is_year = len(digits) == 4 and digits.startswith('1')
    said = num2words(digits.replace(',', ''), to='year' if is_year else 'cardinal')
    return f' {said}{" dollars" if dollar else ""}{" percent" if ending else ""} '


def letters_of(word):
    """The letters of a word that the model listens for, with its mark for a space between the words of a number."""
    said = re.sub(r'(\$?)(\d{1,3}(?:,\d{3})+|\d+(?:\.\d+)?)(st|nd|rd|th|%)?', number_words, word)
    said = said if said == word else '|'.join(re.findall(r"[A-Za-z']+", said))
    return [letters[letter] for letter in said.upper().replace('’', "'") if letter in letters and letter != '-']


def is_spoken(words):
    """Which words are spoken: a [sound], a (sound), a *sound* and a dash have no letters to find."""
    inside = False
    spoken = []
    for word in words:
        opens = word[0] in '[(*' or (word[0] == '"' and word[1:2] == '[')
        inside = inside or opens
        spoken.append(not inside and re.search(r'[A-Za-z0-9]', word) is not None)
        if inside and re.search(r'[\])*]\W*$', word) and not (word == '*' and opens):
            inside = False
    return spoken


def sound_of(place):
    """A voice file as the model takes it: 16 kHz, one channel, even loudness."""
    samples, rate = soundfile.read(io.BytesIO(game_lines.read_voice(place)), dtype='float32', always_2d=True)
    wave = torchaudio.functional.resample(torch.from_numpy(samples.mean(1))[None], rate, 16000)
    return (wave - wave.mean()) / (wave.std() + 1e-7)


def find_words(line):
    """(voice file, how sure the model is, what it heard, [(start, end)] in seconds or None for a word it can't find)."""
    name, place, _, words = line
    wave = sound_of(place)
    seconds = wave.shape[1] / 16000
    with torch.inference_mode():
        chances = torch.log_softmax(model(wave)[0], -1)
    step = seconds / chances.shape[1]

    targets = []
    owners = []
    for number, (word, spoken) in enumerate(zip(words, is_spoken(words))):
        known = letters_of(word)
        if spoken and known:
            if targets:
                targets.append(letters['|'])
                owners.append(None)
            targets += known
            owners += [number] * len(known)

    names = {number: letter for letter, number in letters.items()}
    best = torch.unique_consecutive(chances[0].argmax(-1)).tolist()
    heard = ''.join(names[number] for number in best if number != 0).replace('|', ' ').strip()

    repeats = sum(a == b for a, b in zip(targets, targets[1:]))
    if not targets or len(targets) + repeats > chances.shape[1]:
        return name, seconds, 0.0, heard, [None] * len(words)

    path, scores = torchaudio.functional.forced_align(chances, torch.tensor([targets]), blank=0)
    found = [None] * len(words)
    sure = []
    for span, owner in zip(torchaudio.functional.merge_tokens(path[0], scores[0].exp()), owners):
        if owner is not None:
            start = found[owner][0] if found[owner] else max(0.0, span.start * step - MODEL_DELAY)
            found[owner] = (start, min(seconds, span.end * step - MODEL_DELAY + LAST_LETTER))
            sure.append(span.score)
    return name, seconds, sum(sure) / len(sure), heard, found


def fill_gaps(found, seconds):
    """Every word ends before the next one starts; words the model can't find share the time between their neighbours."""
    times = []
    at = 0
    before = 0.0
    while at < len(found):
        if found[at]:
            following = next((word for word in found[at + 1:] if word), None)
            end = min(found[at][1], following[0]) if following else found[at][1]
            times.append((found[at][0], max(found[at][0], end)))
            before = times[-1][1]
            at += 1
            continue

        count = 1
        while at + count < len(found) and not found[at + count]:
            count += 1
        after = found[at + count][0] if at + count < len(found) else seconds
        share = max(0.0, after - before) / count
        times += [(before + share * number, before + share * (number + 1)) for number in range(count)]
        at += count
    return times


def write_times(lines, results):
    rows = []
    for (_, _, sound, _), (_, seconds, sure, _, found) in zip(lines, results):
        if sure >= LEAST_SURE:
            times = ' '.join(f'{round(start * 100)}-{round(end * 100)}' for start, end in fill_gaps(found, seconds))
            rows.append(f'{sound} {times}\n')

    TIMES.write_text(HEADING + ''.join(sorted(rows)), encoding='utf-8', newline='\n')
    print(f'{len(rows)} of {len(lines)} lines have times')


def main():
    sys.path.insert(0, str(ROOT / 'scripts'))
    from check_signatures import installed_game

    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--game', type=Path)
    parser.add_argument('--report', type=Path, help='writes what the model heard, the least sure lines first')
    parser.add_argument('--only', default='', help='does the lines whose voice file has this in its name, and only reports')
    options = parser.parse_args()

    lines = [line for line in game_lines.all_lines(options.game or installed_game()) if options.only in line[0]]
    with ProcessPoolExecutor(PROCESSES, initializer=load_model) as workers:
        results = list(workers.map(find_words, lines, chunksize=8))

    if options.report:
        rows = sorted(zip(results, lines), key=lambda row: row[0][2])
        options.report.write_text(''.join(
            f'{sure:.3f} {name} {seconds:.2f}\n  text:  {" ".join(line[3])}\n  heard: {heard}\n  times: '
            + ' '.join(f'{start:.2f}-{end:.2f}' for start, end in fill_gaps(found, seconds)) + '\n'
            for (name, seconds, sure, heard, found), line in rows), encoding='utf-8')
    if not options.only:
        write_times(lines, results)


if __name__ == '__main__':
    main()
