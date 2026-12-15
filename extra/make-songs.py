#!/usr/bin/env python3
# Writes MIDI files of public domain tunes, arranged here: music/Graded, a folder
# for each level of how hard songs are (Playability) from First steps to Medium,
# and songs of any level in other folders of music, such as Holiday.
# tests/music/song-levels.txt lists how hard each one is meant to be, and a test
# checks that the game finds it so; with
# PRINT_GRADES=1 it says how hard each one is:
#   python3 extra/make-songs.py && PRINT_GRADES=1 meson test -C build "library 1280x720" --verbose

import os
import re
import shutil
import struct

HERE = os.path.dirname(os.path.abspath(__file__))
MUSIC = os.path.join(HERE, '..', 'music')
ROOT = os.path.join(MUSIC, 'Graded')
LIST = os.path.join(HERE, '..', 'tests', 'music', 'song-levels.txt')
# What was written, as paths in music, and the levels from 0 for First steps
written = []
LEVELS = ['0_-_First_Steps', '1_-_Very_Easy', '2_-_Easy', '3_-_Medium']
PPQ = 480
LENGTHS = {'w': 4 * PPQ, 'h': 2 * PPQ, 'q': PPQ, 'e': PPQ // 2, 's': PPQ // 4}
NAMES = {'C': 0, 'D': 2, 'E': 4, 'F': 5, 'G': 7, 'A': 9, 'B': 11}


def varlen(n):
    out = [n & 0x7F]
    while n > 0x7F:
        n >>= 7
        out.insert(0, (n & 0x7F) | 0x80)
    return bytes(out)


def meta(kind, data):
    return bytes([0xFF, kind]) + varlen(len(data)) + data


def track(events):
    body, now = b'', 0
    for when, _, data in sorted(events, key=lambda e: (e[0], e[1])):
        body += varlen(when - now) + data
        now = when
    body += varlen(0) + meta(0x2F, b'')
    return b'MTrk' + struct.pack('>I', len(body)) + body


def pitch(name):
    """C4 is middle C, 60. Also C#4, Bb3."""
    m = re.fullmatch(r'([A-G])([#b]?)(-?\d)', name)
    assert m, name
    return 12 * (int(m.group(3)) + 1) + NAMES[m.group(1)] + {'#': 1, 'b': -1, '': 0}[m.group(2)]


def parse(tune, bar):
    """Notes like "E4q D4q C4h | ...": a pitch or R for a rest, a length, and a dot for half
    as long again. ~ after one ties it to the next, which has the same pitch. Each bar
    between | must be as long as a bar. [(start, length, pitch or None)]"""
    notes, now, tied = [], 0, False
    for number, measure in enumerate(tune.split('|')):
        start = now
        for token in measure.split():
            m = re.fullmatch(r'(R\d?|[A-G][#b]?-?\d)([whqes])(\.?)(~?)', token)
            assert m, token
            length = LENGTHS[m.group(2)] * (3 if m.group(3) else 2) // 2
            p = None if m.group(1)[0] == 'R' else pitch(m.group(1))
            if tied:
                assert notes[-1][2] == p, 'a tie to another pitch: ' + token
                notes[-1] = (notes[-1][0], notes[-1][1] + length, p)
            else:
                notes.append((now, length, p))
            tied = bool(m.group(4))
            now += length
        assert now - start == bar, 'bar %d of "%s..." is %d long, not %d' % (number + 1, tune[:30], now - start, bar)
    return notes


# From the root: major, minor, seventh
QUALITIES = {'': [0, 4, 7], 'm': [0, 3, 7], '7': [0, 4, 7, 10]}


def chord(name):
    """The root, from C3 to B3, and the steps of the chord above it"""
    m = re.fullmatch(r'([A-G][#b]?)(m|7|)', name)
    assert m, name
    root = pitch(m.group(1) + '3')
    return root, QUALITIES[m.group(2)]


def left_hand(chords, bar, beats, style):
    """The accompaniment, of a chord or two in each bar: [(start, length, [pitches])]"""
    out = []
    for number, names in enumerate(chords.split('|')):
        names = names.split()
        if not names:
            continue
        # Two chords share the bar, the first one longer in 3/4
        if len(names) == beats:
            # One on each beat
            parts = [(b * bar // beats, bar // beats) for b in range(beats)]
        else:
            # Two share it, the first one longer in 3/4
            assert len(names) <= 2, names
            second = bar // beats * (beats // 2)
            parts = [(0, bar)] if len(names) == 1 else [(0, bar - second), (bar - second, second)]
        for name, (offset, length) in zip(names, parts):
            root, steps = chord(name)
            third, fifth = root + steps[1], root + steps[2]
            at = number * bar + offset
            if style == 'roots':
                out.append((at, length, [root]))
            elif style == 'fifths':
                # The root and the fifth together, on the strong beats
                beat = bar // beats
                half = length if beats == 3 or length <= beat else length // 2
                out.append((at, half, [root, fifth]))
                if half < length:
                    out.append((at + half, length - half, [root, fifth]))
            elif style == 'waltz':
                # Root, then the third and fifth together
                beat = bar // beats
                out.append((at, beat, [root]))
                for b in range(1, length // beat):
                    out.append((at + b * beat, beat, [third + 12 if third < root + 12 else third, fifth]))
            elif style == 'broken':
                # Root, fifth, third, fifth, in quarters, low enough to stay below the melody
                if root >= pitch('F3'):
                    root, third, fifth = root - 12, third - 12, fifth - 12
                beat = bar // beats
                cycle = [root, fifth, third + 12, fifth]
                for b in range(length // beat):
                    out.append((at + b * beat, beat, [cycle[b % 4]]))
            else:
                raise ValueError(style)
    return out


def thirds(notes, key):
    """A third below the melody's longer notes, in the key's scale"""
    scale = [(key + s) % 12 for s in [0, 2, 4, 5, 7, 9, 11]]
    out = []
    for start, length, p in notes:
        if p is None or length < 2 * PPQ:
            continue
        below = [q for q in range(p - 4, p - 2) if q % 12 in scale]
        if below:
            out.append((start, length, [below[0]]))
    return out


def write(path, title, tempo, meter, right, left):
    beats, unit = meter
    events0 = [(0, 0, meta(0x03, title.encode())),
               (0, 0, meta(0x51, struct.pack('>I', 60000000 // tempo)[1:])),
               (0, 0, meta(0x58, bytes([beats, {4: 2, 8: 3}[unit], 24, 8])))]
    tracks = [events0]
    for name, channel, notes in (('Right Hand', 0, right), ('Left Hand', 1, left)):
        if not notes:
            continue
        events = [(0, 0, meta(0x03, name.encode())), (0, 0, bytes([0xC0 | channel, 0]))]
        for start, length, pitches in notes:
            for p in pitches:
                events.append((start, 1, bytes([0x90 | channel, p, 72 if channel else 84])))
                # Let go a little before the next one
                events.append((start + length - PPQ // 16, 0, bytes([0x80 | channel, p, 0])))
        tracks.append(events)
    with open(path, 'wb') as f:
        f.write(b'MThd' + struct.pack('>IHHH', 6, 1, len(tracks), PPQ))
        for t in tracks:
            f.write(track(t))


def song(level, title, tempo, meter, tune, chords='', style=None, key=0, harmony=False, folder=None):
    """In Graded, in the folder of its level, or in another folder of music"""
    beats, unit = meter
    # A bar of 6/8 is two dotted quarters, counted here as three quarters
    bar = beats * PPQ * 4 // unit
    melody = parse(tune, bar)
    right = [(s, l, [p]) for s, l, p in melody if p is not None]
    if harmony:
        right += thirds(melody, key)
    # 6/8 has two beats in a bar, of a dotted quarter
    left = left_hand(chords, bar, beats if unit == 4 else beats // 3, style) if style else []
    relative = os.path.join(folder or os.path.join('Graded', LEVELS[level]),
                            title.replace(' ', '_').replace("'", '_') + '.mid')
    os.makedirs(os.path.dirname(os.path.join(MUSIC, relative)), exist_ok=True)
    write(os.path.join(MUSIC, relative), title, tempo, meter, right, left)
    written.append((relative, level))


def first_steps():
    """The right hand alone, in five-finger position"""
    song(0, 'Hot Cross Buns', 96, (4, 4),
         'E4q D4q C4h | E4q D4q C4h | C4e C4e C4e C4e D4e D4e D4e D4e | E4q D4q C4h')
    song(0, 'Mary Had a Little Lamb', 100, (4, 4),
         'E4q D4q C4q D4q | E4q E4q E4h | D4q D4q D4h | E4q G4q G4h |'
         'E4q D4q C4q D4q | E4q E4q E4q E4q | D4q D4q E4q D4q | C4w')
    song(0, 'Ode to Joy', 100, (4, 4),
         'E4q E4q F4q G4q | G4q F4q E4q D4q | C4q C4q D4q E4q | E4q. D4e D4h |'
         'E4q E4q F4q G4q | G4q F4q E4q D4q | C4q C4q D4q E4q | D4q. C4e C4h')
    song(0, 'Au Clair de la Lune', 96, (4, 4),
         'C4q C4q C4q D4q | E4h D4h | C4q E4q D4q D4q | C4w |'
         'C4q C4q C4q D4q | E4h D4h | C4q E4q D4q D4q | C4w')
    song(0, 'Lightly Row', 104, (4, 4),
         'G4q E4q E4h | F4q D4q D4h | C4q D4q E4q F4q | G4q G4q G4h |'
         'G4q E4q E4h | F4q D4q D4h | C4q E4q G4q G4q | E4w |'
         'D4q D4q D4q D4q | D4q E4q F4h | E4q E4q E4q E4q | E4q F4q G4h |'
         'G4q E4q E4h | F4q D4q D4h | C4q E4q G4q G4q | C4w')
    song(0, 'Jingle Bells', 112, (4, 4),
         'E4q E4q E4h | E4q E4q E4h | E4q G4q C4q. D4e | E4w |'
         'F4q F4q F4q. F4e | F4q E4q E4q E4e E4e | E4q D4q D4q E4q | D4h G4h |'
         'E4q E4q E4h | E4q E4q E4h | E4q G4q C4q. D4e | E4w |'
         'F4q F4q F4q F4q | F4q E4q E4q E4e E4e | G4q G4q F4q D4q | C4w')


def very_easy():
    """A bass note in each bar, or two"""
    song(1, 'Twinkle Twinkle Little Star', 100, (4, 4),
         'C4q C4q G4q G4q | A4q A4q G4h | F4q F4q E4q E4q | D4q D4q C4h |'
         'G4q G4q F4q F4q | E4q E4q D4h | G4q G4q F4q F4q | E4q E4q D4h |'
         'C4q C4q G4q G4q | A4q A4q G4h | F4q F4q E4q E4q | D4q D4q C4h',
         'C | F C | C | G C | C | G | C | G | C | F C | C | G C', 'roots')
    song(1, 'London Bridge', 104, (4, 4),
         'G4q. A4e G4q F4q | E4q F4q G4h | D4q E4q F4h | E4q F4q G4h |'
         'G4q. A4e G4q F4q | E4q F4q G4h | D4h G4h | E4q C4q C4h',
         'C | C | G | C | C | C | G | C', 'roots')
    song(1, 'Row Row Row Your Boat', 100, (6, 8),
         'C4q. C4q. | C4q D4e E4q. | E4q D4e E4q F4e | G4h. |'
         'C5e C5e C5e G4e G4e G4e | E4e E4e E4e C4e C4e C4e | G4q F4e E4q D4e | C4h.',
         'C | C | C | C | C | C | G | C', 'roots')
    song(1, 'Yankee Doodle', 112, (4, 4),
         'C4q C4q D4q E4q | C4q E4q D4q G3q | C4q C4q D4q E4q | C4h B3h |'
         'C4q C4q D4q E4q | F4q E4q D4q C4q | B3q G3q A3q B3q | C4h C4h',
         'C | C G | C | C G | C | F | G | C', 'roots')
    song(1, 'When the Saints Go Marching In', 112, (4, 4),
         'R4q C4q E4q F4q | G4w | R4q C4q E4q F4q | G4w |'
         'R4q C4q E4q F4q | G4h E4h | C4h E4h | D4w |'
         'R4q E4q E4q D4q | C4h. E4q | G4h G4q F4q | F4w |'
         'R4q E4q F4q G4q | E4h C4h | D4w | C4w',
         'C | C | C | C | C | C | C | G | C | C | C | F | C | C | G | C', 'roots')
    song(1, 'Old MacDonald', 112, (4, 4),
         'C4q C4q C4q G3q | A3q A3q G3h | E4q E4q D4q D4q | C4h. G3q |'
         'C4q C4q C4q G3q | A3q A3q G3h | E4q E4q D4q D4q | C4w',
         'C | F C | C G | C | C | F C | C G | C', 'roots')


def easy():
    """The root and the fifth on the strong beats"""
    song(2, 'Amazing Grace', 84, (3, 4),
         'R4h G3q | C4h E4e C4e | E4h D4q | C4h A3q | G3h G3q | C4h E4e C4e | E4h D4q | G4h. |'
         'G4h E4q | G4h E4e C4e | E4h D4q | C4h A3q | G3h G3q | C4h E4e C4e | E4h D4q | C4h.',
         'C | C | C | F | C | C | C | G | C | C | C | F | C | F | G | C', 'fifths')
    song(2, 'Oh Susanna', 112, (4, 4),
         'R4h C4q D4q | E4q G4q G4q. A4e | G4q E4q C4q. D4e | E4q E4q D4q C4q | D4h. C4e D4e |'
         'E4q G4q G4q. A4e | G4q E4q C4q. D4e | E4q E4q D4q D4q | C4w',
         'C | C | C | C G | G | C | C | C G | C', 'fifths')
    song(2, 'Camptown Races', 120, (4, 4),
         'G4q G4q E4q G4q | A4q G4q E4h | E4q D4h. | E4q D4h. |'
         'G4q G4q E4q G4q | A4q G4q E4h | D4q D4q E4q D4q | C4w',
         'C | C | G | G | C | C | G | C', 'fifths')
    song(2, 'Going Home', 96, (4, 4),
         'E4q. G4e G4h | E4q. D4e C4h | D4q E4q G4q E4q | D4w |'
         'E4q. G4e G4h | E4q. D4e C4h | D4q E4q D4q. C4e | C4w',
         'C | C | G | G | C | C | G | C', 'fifths', harmony=True)
    song(2, "Brahms' Lullaby", 72, (3, 4),
         'R4h E4e E4e | G4h E4e E4e | G4h E4e G4e | C5h B4q | A4h G4q |'
         'D4q E4q F4q | D4h D4e E4e | F4h. | D4e F4e B4e A4e G4q | B4q C5h',
         'C | C | C | C | F | G | G | G | G | C', 'roots')


def medium():
    """Broken chords or a waltz bass, and thirds under the longer notes"""
    song(3, 'Greensleeves', 84, (3, 4),
         'R4h A4q | C5h D5q | E5q. F5e E5q | D5h B4q | G4q. A4e B4q | C5h A4q | A4q. G#4e A4q | B4h G#4q | E4h A4q |'
         'C5h D5q | E5q. F5e E5q | D5h B4q | G4q. A4e B4q | C5q. B4e A4q | G#4q. F#4e G#4q | A4h. ',
         'Am | Am | C | G | Em | Am | Am | E | E | Am | C | G | Em | Am | E | Am', 'broken', key=9)
    song(3, 'Ode to Joy', 120, (4, 4),
         'E4q E4q F4q G4q | G4q F4q E4q D4q | C4q C4q D4q E4q | E4q. D4e D4h |'
         'E4q E4q F4q G4q | G4q F4q E4q D4q | C4q C4q D4q E4q | D4q. C4e C4h |'
         'D4q D4q E4q C4q | D4q E4e F4e E4q C4q | D4q E4e F4e E4q D4q | C4q D4q G3h |'
         'E4q E4q F4q G4q | G4q F4q E4q D4q | C4q C4q D4q E4q | D4q. C4e C4h',
         'C | G C | F C | G | C | G C | F C | G C | G | Am C | Am G | C G | C | G C | F C | G C', 'broken', harmony=True)
    song(3, 'Jingle Bells', 120, (4, 4),
         'E4q E4q E4h | E4q E4q E4h | E4q G4q C4q. D4e | E4w |'
         'F4q F4q F4q. F4e | F4q E4q E4q E4e E4e | E4q D4q D4q E4q | D4h G4h |'
         'E4q E4q E4h | E4q E4q E4h | E4q G4q C4q. D4e | E4w |'
         'F4q F4q F4q F4q | F4q E4q E4q E4e E4e | G4q G4q F4q D4q | C4w',
         'C | C | C | C | F | C | D7 | G7 | C | C | C | C | F | C | G7 | C', 'broken', harmony=True)
    song(3, 'Amazing Grace', 84, (3, 4),
         'R4h G3q | C4h E4e C4e | E4h D4q | C4h A3q | G3h G3q | C4h E4e C4e | E4h D4q | G4h. |'
         'G4h E4q | G4h E4e C4e | E4h D4q | C4h A3q | G3h G3q | C4h E4e C4e | E4h D4q | C4h.',
         'C | C | C | F | C | C | C | G | C | C | C | F | C | F | G | C', 'broken', harmony=True)


def holiday():
    """Christmas and the New Year, in music/Holiday"""
    song(2, 'Good King Wenceslas', 108, (4, 4),
         'C4q C4q C4q D4q | C4q C4q G3h | A3q G3q A3q B3q | C4h C4h |'
         'C4q C4q C4q D4q | C4q C4q G3h | A3q G3q A3q B3q | C4h C4h |'
         'G4q F4q E4q D4q | E4q D4q C4h | A3q G3q A3q B3q | C4h C4h |'
         'G3q G3q A3q B3q | C4q C4q D4h | G4q F4q E4q D4q | C4h F4h | C4w',
         'C | C G | F G | C | C | C G | F G | C | C | C | F G | C | G | C G | C | C F | C', 'roots', folder='Holiday')
    song(2, 'Deck the Halls', 112, (4, 4),
         'G4q. F4e E4q D4q | C4q D4q E4q C4q | D4e E4e F4e D4e E4q. D4e | C4q B3q C4h |'
         'G4q. F4e E4q D4q | C4q D4q E4q C4q | D4e E4e F4e D4e E4q. D4e | C4q B3q C4h |'
         'D4q. E4e F4q D4q | E4q. F4e G4q D4q | E4e F4e G4q A4e B4e C5q | B4q A4q G4h |'
         'G4q. F4e E4q D4q | C4q D4q E4q C4q | A4e A4e A4e A4e G4q. F4e | E4q D4q C4h',
         'C | C | G | G C | C | C | G | G C | G | C | D7 | G | C | C | F | G C', 'roots', folder='Holiday')
    song(2, 'Silent Night', 72, (6, 8),
         'G4q. A4e G4q | E4h. | G4q. A4e G4q | E4h. | D5h D5q | B4h. | C5h C5q | G4h. |'
         'A4h A4q | C5q. B4e A4q | G4q. A4e G4q | E4h. | A4h A4q | C5q. B4e A4q | G4q. A4e G4q | E4h. |'
         'D5h D5q | F5q. D5e B4q | C5h. | E5h. | C5q G4q E4q | G4q. F4e D4q | C4h. | C4h.',
         'C | C | C | C | G | G | C | C | F | F | C | C | F | F | C | C | G | G | C | C | C | G | C | C', 'roots', folder='Holiday')
    song(4, 'We Wish You a Merry Christmas', 132, (3, 4),
         'R4h G4q | C5q C5e D5e C5e B4e | A4q A4q A4q | D5q D5e E5e D5e C5e | B4q G4q G4q |'
         'E5q E5e F5e E5e D5e | C5q A4q G4e G4e | A4q D5q B4q | C5h G4q | C5q C5q C5q | B4h B4q |'
         'C5q B4q A4q | G4h D5q | E5q D5e D5e C5e C5e | G5q G4q G4e G4e | A4q D5q B4q | C5h.',
         ' | C | F | D7 | G | E | Am | F G | C | C | G | F | C G | C | C | F G | C', 'broken', folder='Holiday')
    song(3, 'Joy to the World', 104, (4, 4),
         'C5h B4q. A4e | G4q. F4e E4q D4q | C4h. G4q | A4h. A4q | B4h. B4q | C5w |'
         'C5q B4q A4q G4q | G4q. F4e E4h | C5q B4q A4q G4q | G4q. F4e E4h |'
         'E4q E4q E4q E4e F4e | G4h. F4e E4e | D4q D4q D4q D4e E4e | F4h. E4e D4e |'
         'C4q C5h A4q | G4q. F4e E4q D4q | C4w',
         'C | G | C | F | G | C | C | C | C | C | C | C | G | G | C F | C G | C', 'broken', harmony=True, folder='Holiday')


def popular():
    """Tunes that were popular before 1930, by authors who died long ago, in music/Popular"""
    song(3, 'Auld Lang Syne', 92, (4, 4),
         'R4h. G3q | C4q. B3e C4q E4q | D4q. C4e D4q E4e D4e | C4q. C4e E4q G4q | A4h. A4q |'
         'G4q. E4e E4q C4q | D4q. C4e D4q E4e D4e | C4q. A3e A3q G3q | C4h. A4q |'
         'G4q. E4e E4q C4q | D4q. C4e D4q A4q | G4q. E4e E4q G4q | A4h. C5q |'
         'G4q. E4e E4q C4q | D4q. C4e D4q E4e D4e | C4q. A3e A3q G3q | C4w',
         ' | C | G | C | F | C | G | F G | C | C | G | C | F | C | G | F G | C', 'fifths', folder='Popular')
    song(4, 'Daisy Bell', 132, (3, 4),
         'G5h. | E5h. | C5h. | G4h. | A4q B4q C5q | A4h C5q | G4h. | G4h. |'
         'D5h. | G5h. | E5h. | C5h. | A4q B4q C5q | D5h E5q | D5h. | D5h. |'
         'E5q F5q E5q | D5h G5q | E5q D5q C5q | D5h. | D5q E5q C5q | A4h C5q | A4q G4h | G4h. |'
         'G4q C5h | E5q D5h | G4q C5h | E5q D5q E5q | F5q G5q E5q | C5q D5q G4q | C5h. | C5h.',
         'C | C | F | C | D7 | D7 | G | G | G | G | C | C | F | C | G | G |'
         'C | G | C | G | C | F | F C | C | C | G | C | C | F | G | C | C', 'broken', folder='Popular')
    # Stephen Foster, 1862, in its key: the song, without the piano's introduction
    song(3, 'Beautiful Dreamer', 90, (9, 8),
         'Eb5e D5e Eb5e Bb4q. G4q. | F4e E4e F4e C5h. | Bb4e D5e C5e C5e Bb4e Ab4e Ab4e G4e F4e | G4h.~ G4q. |'
         'Eb5e D5e Eb5e Bb4q. G4q. | F4e E4e F4e C5h. | Bb4e D5e C5e C5e Bb4e Ab4e Ab4e G4e F4e | Eb4h.~ Eb4q. |'
         'Bb4e Ab4e F4e D4q. C5q. | C5e Bb4e G4e Eb4h. | Eb5e D5e Eb5e C5q. F5q Eb5e | D5e Eb5e C5e Bb4h. |'
         'Eb5e D5e Eb5e Bb4q. G4q. | F4e E4e F4e C5h. | Bb4e D5e C5e C5e Bb4e Ab4e Ab4e G4e F4e | G4h.~ G4q. |'
         'C5e D5e Eb5e Eb5e Bb4e G4e Ab4e G4e F4e | Eb4h.~ Eb4q.',
         'Eb | Ab | Bb | Eb | Eb | Ab | Bb | Eb | Bb | Eb | F7 | Bb | Eb | Ab | Bb | Eb G7 Cm | Ab Eb Bb7 | Eb',
         'roots', key=3, folder='Popular')
    # Leo Friedman and Beth Slater Whitson, 1910: the chorus, in its key
    song(3, 'Let Me Call You Sweetheart', 120, (3, 4),
         'R4q D4q F4q | Bb4h C5q | D5q F4h | E4h F4q | G4h. | G4h. | G4h.~ | G4h R4q |'
         'A4h G#4q | A4h Bb4q | C5q A4h | G4h A4q | F4h. | F4h. | F4h.~ | F4h R4q |'
         'D4h F4q | Bb4h C5q | D5q F4h | E4h F4q | G4h. | Bb4h. | C5h.~ | C5q C5q Bb4q |'
         'A4h Bb4q | D5q F4h | Eb5h D5q | G4h. | A4h. | Bb4h.~ | Bb4h R4q',
         ' | Bb | Bb | C7 | C7 | Cm | F7 | F7 | F | F | F | F | C7 | F | F | F7 | F7 |'
         'Bb | Bb | Bb | C7 | Eb | Eb | F | F7 | F7 | Bb | Eb | Bb | F7 | Bb | Bb', 'roots', key=10, folder='Popular')
    song(2, 'Can-Can', 132, (2, 4),
         'C4q D4e F4e | E4e D4e G4q | G4q G4e A4e | E4e F4e D4q | D4q D4e F4e | E4e D4e C4e C5e |'
         'B4e A4e G4e F4e | E4e D4e C4e D4e | C4q D4e F4e | E4e D4e G4q | G4q G4e A4e | E4e F4e D4q |'
         'D4q D4e F4e | E4e D4e C4e G4e | D4e E4e C4q',
         'C | G | C | G | G | C | G | C | C | G | C | G | G | C | G C', 'roots', folder='Popular')


def classical():
    """Themes everyone knows, arranged here, beside the others in music/Classical"""
    song(4, 'In the Hall of the Mountain King-Grieg', 120, (4, 4),
         'A4e B4e C5e D5e E5e C5e E5q | D#5e B4e D#5q D5e Bb4e D5q | A4e B4e C5e D5e E5e C5e E5e A5e | G5e E5e C5e E5e G5h |'
         'A4e B4e C5e D5e E5e C5e E5q | D#5e B4e D#5q D5e Bb4e D5q | A4e B4e C5e D5e E5e C5e E5e A5e | G5e E5e C5e E5e A4h',
         'Am | E Dm | Am | C | Am | E Dm | Am | C Am', 'fifths', folder='Classical')


def main():
    # Those of the last time go, in case one was renamed or removed
    if os.path.isdir(ROOT):
        shutil.rmtree(ROOT)
    if os.path.exists(LIST):
        for line in open(LIST):
            path = os.path.join(MUSIC, line.split('\t')[0])
            if line.strip() and os.path.exists(path):
                os.remove(path)
    first_steps()
    very_easy()
    easy()
    medium()
    holiday()
    popular()
    classical()
    with open(LIST, 'w') as f:
        for relative, level in sorted(written):
            f.write('%s\t%d\n' % (relative, level))


if __name__ == '__main__':
    main()
