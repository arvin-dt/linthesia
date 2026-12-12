#!/usr/bin/env python3
# Writes the MIDI files in music/Drills. Run it again after changing
# a drill: python3 extra/make-drills.py

import os
import struct

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'music', 'Drills')
PPQ = 480
QUARTER, EIGHTH, HALF, WHOLE = PPQ, PPQ // 2, PPQ * 2, PPQ * 4

KEYS = ['C', 'Db', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B']
MAJOR = [0, 2, 4, 5, 7, 9, 11]
HARMONIC_MINOR = [0, 2, 3, 5, 7, 8, 11]
NATURAL_MINOR = [0, 2, 3, 5, 7, 8, 10]
BLUES = [0, 3, 5, 6, 7, 10]
BEBOP_DOMINANT = [0, 2, 4, 5, 7, 9, 10, 11]
BEBOP_MAJOR = [0, 2, 4, 5, 7, 8, 9, 11]
PENTATONICS = (('Major', [0, 2, 4, 7, 9]), ('Minor', [0, 3, 5, 7, 10]))
MODES = (('Dorian', [0, 2, 3, 5, 7, 9, 10]), ('Mixolydian', [0, 2, 4, 5, 7, 9, 10]),
         ('Lydian', [0, 2, 4, 6, 7, 9, 11]), ('Lydian Dominant', [0, 2, 4, 6, 7, 9, 10]),
         ('Altered', [0, 1, 3, 4, 6, 8, 10]), ('Half Whole Diminished', [0, 1, 3, 4, 6, 7, 9, 10]),
         ('Whole Tone', [0, 2, 4, 6, 8, 10]))

# Rootless voicings, A and B forms, from the root of each chord
ROOTLESS = {
    'm7': ([3, 7, 10, 14], [10, 14, 15, 19]),
    'm6': ([3, 7, 9, 14], [9, 14, 15, 19]),
    'm7b5': ([3, 6, 10, 14], [10, 14, 15, 18]),
    '7': ([10, 14, 16, 21], [4, 9, 10, 14]),
    '7alt': ([10, 13, 16, 20], [4, 8, 10, 13]),
    'maj7': ([4, 7, 11, 14], [11, 14, 16, 19]),
    '6': ([4, 7, 9, 14], [9, 14, 16, 19]),
    'dim7': ([0, 3, 6, 9], [3, 6, 9, 12], [6, 9, 12, 15], [9, 12, 15, 18]),
}

# Swung eighths: the first two thirds of the beat, the second one third
SWING = (PPQ * 2 // 3, PPQ // 3)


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


def hand(name, channel, steps):
    """steps: (notes, length) one after the other"""
    events = [(0, 0, meta(0x03, name.encode())), (0, 0, bytes([0xC0 | channel, 0]))]
    now = 0
    for notes, length in steps:
        for note in notes:
            assert 21 <= note <= 108
            events.append((now, 2, bytes([0x90 | channel, note, 80])))
            # A bit short, so repeated notes are apart
            events.append((now + length - 20, 1, bytes([0x80 | channel, note, 0])))
        now += length
    return track(events)


def save(folder, name, bpm, right, left):
    tempo = track([(0, 0, meta(0x51, struct.pack('>I', 60000000 // bpm)[1:])),
                   (0, 0, meta(0x58, bytes([4, 2, 24, 8])))])
    data = b'MThd' + struct.pack('>IHHH', 6, 1, 3, PPQ) + tempo
    data += hand('Right Hand', 0, right) + hand('Left Hand', 1, left)

    path = os.path.join(ROOT, folder)
    os.makedirs(path, exist_ok=True)
    with open(os.path.join(path, name.replace(' ', '_') + '.mid'), 'wb') as f:
        f.write(data)


def line(notes, length):
    """One note after the other, holding the last until the bar ends"""
    steps = [([n], length) for n in notes[:-1]]
    used = sum(s[1] for s in steps) % WHOLE
    return steps + [([notes[-1]], WHOLE - used)]


def swung(notes):
    """Like line, in swung eighths"""
    steps = [([n], SWING[i % 2]) for i, n in enumerate(notes[:-1])]
    used = sum(s[1] for s in steps) % WHOLE
    return steps + [([notes[-1]], WHOLE - used)]


def voiced(root, degrees, low):
    """Each degree in the octave from root + low up, lowest first"""
    return sorted(root + low + (d - low) % 12 for d in degrees)


def comp(root, folder, name, bpm, chords):
    """Rootless voicings in the right hand, each the closest to the one
    before, over a walking bass. chords: (from the key's root, kind, beats),
    the last one held for a bar to end"""
    right, left, before = [], [], None
    r = root - 26 + (chords[0][0] + 2) % 12
    for i, (degree, kind, beats) in enumerate(chords):
        choices = []
        for form in ROOTLESS[kind]:
            notes = [root + degree + n for n in form]
            notes = [n + 12 * ((root - 3 - min(notes)) // 12 + 1) for n in notes]
            if min(notes) - 12 >= root - 3:
                notes = [n - 12 for n in notes]
            choices.append(notes)
        if before:
            notes = min(choices, key=lambda c: sum(abs(a - b) for a, b in zip(c, before)))
        else:
            notes = min(choices, key=lambda c: abs(min(c) - root - 4))
        before = notes

        last = i == len(chords) - 1
        right.append((notes, WHOLE if last else beats * QUARTER))

        third = 3 if kind in ('m7', 'm6', 'm7b5', 'dim7') else 4
        fifth = 6 if kind in ('m7b5', 'dim7') else 7
        if last:
            left.append(([r], WHOLE))
            continue
        # Up or down, whichever ends closer to the next root, and that
        # where it's closest. Below the right hand's lowest, root - 3
        walks = {2: [[r]], 4: [[r, r + third, r + fifth], [r, r + fifth - 12, r + third - 12]],
                 8: [[r, r + 2, r + third, r + fifth, r + 9, r + fifth, r + third]]}[beats]
        pc = chords[i + 1][0] + root
        nexts = [n for n in range(root - 28, root - 14) if (n - pc) % 12 == 0]
        walk, following = min(((w, n) for w in walks for n in nexts if min(w) > 21),
                              key=lambda wn: abs(wn[1] - wn[0][-1]))
        # Then a half step from it, on the side the line is on
        side = 1 if walk[-1] > following else -1
        approach = following + side
        if approach == walk[-1]:
            approach = following - side
        left += [([n], QUARTER) for n in walk + [approach]]
        r = following

    save('Jazz/' + folder, f'{KEYS[root % 12]} {name}', bpm, right, left)


def jazz(root):
    """Drills/Jazz, in the key of root"""
    key = KEYS[root % 12]

    save('Jazz/Blues_Scales', f'{key} Blues Scale', 80,
         *both(swung(up_and_down(scale(root, BLUES, 2)))))

    # Down first, as they're meant to be played
    for name, degrees in (('Dominant', BEBOP_DOMINANT), ('Major', BEBOP_MAJOR)):
        down = scale(root, degrees, 2)[::-1]
        save('Jazz/Bebop_Scales', f'{key} Bebop {name} Scale', 80, *both(swung(up_and_down(down))))

    # Rootless voicings in the right hand, A then B forms, over a walking
    # bass: ii and V a bar each, I two bars
    bass = root - 24
    for name, a, b, walk, end in (
            ('Major ii V I',
             [[5, 9, 12, 16], [5, 9, 11, 16], [4, 7, 11, 14]],
             [[0, 4, 5, 9], [-1, 4, 5, 9], [-1, 2, 4, 7]],
             [2, 5, 9, 8, 7, 11, 14, 13, 12, 16, 19, 16], [12, 9, 7, 3]),
            ('Minor ii V i',
             [[5, 8, 12, 14], [5, 8, 11, 15], [3, 7, 9, 14]],
             [[0, 2, 5, 8], [-1, 3, 5, 8], [-3, 2, 3, 7]],
             [2, 5, 8, 6, 7, 11, 14, 13, 12, 15, 19, 15], [12, 8, 7, 3])):
        right = []
        for form in (a, b):
            right += [([root + n for n in form[0]], WHOLE), ([root + n for n in form[1]], WHOLE),
                      ([root + n for n in form[2]], WHOLE * 2)]
        left = [([bass + n], QUARTER) for n in walk + end + walk] + [([bass + 12], WHOLE)]
        save('Jazz/ii_V_I', f'{key} {name} Rootless', 100, right, left)

    # 3, 7 and 9 of each chord in the right hand, in the Charleston rhythm
    # (on 1 and the swung and of 2), and the root and fifth in the left
    hit = QUARTER + SWING[0]
    right, left = [], []
    for chord in [0, 5, 0, 0, 5, 5, 0, 0, 7, 5, 0, 7]:
        notes = voiced(root, [chord + 4, chord + 10, chord + 14], 3)
        right += [(notes, hit), (notes, WHOLE - hit)]
        fifth = root - 12 + chord + (7 if chord == 0 else -5)
        left += [([root - 12 + chord], HALF), ([fifth], HALF)]
    right.append((voiced(root, [4, 10, 14], 3), WHOLE))
    left.append(([root - 12], WHOLE))
    save('Jazz/Blues', f'{key} Jazz Blues', 90, right, left)

    for name, degrees in PENTATONICS:
        save('Jazz/Pentatonic_Scales', f'{key} {name} Pentatonic Scale', 80,
             *both(swung(up_and_down(scale(root, degrees, 2)))))

    for name, degrees in MODES:
        save('Jazz/Modes', f'{key} {name}', 80, *both(swung(up_and_down(scale(root, degrees, 2)))))

    # Twice, then the I to end
    for name, changes in (
            ('Major ii bII7 I Tritone Sub', [(2, 'm7', 4), (1, '7', 4), (0, 'maj7', 8)]),
            ('Major ii V I Altered', [(2, 'm7', 4), (7, '7alt', 4), (0, 'maj7', 8)])):
        comp(root, 'ii_V_I', name, 100, changes * 2 + [(0, 'maj7', 4)])

    for name, changes in (
            ('I vi ii V', [(0, '6', 2), (9, '7', 2), (2, 'm7', 2), (7, '7', 2)]),
            ('iii VI ii V', [(4, 'm7', 2), (9, '7', 2), (2, 'm7', 2), (7, '7', 2)]),
            ('I bIII bVI bII Tritone', [(0, 'maj7', 2), (3, '7', 2), (8, '7', 2), (1, '7', 2)])):
        comp(root, 'Turnarounds', name, 100, changes * 4 + [(0, 'maj7', 4)])

    # The A section of I Got Rhythm's chords
    turn = [(0, '6', 2), (9, '7', 2), (2, 'm7', 2), (7, '7', 2)]
    comp(root, 'Rhythm_Changes', 'Rhythm Changes A', 110,
         turn * 2 + [(0, '6', 2), (0, '7', 2), (5, 'maj7', 2), (6, 'dim7', 2)] + turn + [(0, '6', 4)])

    comp(root, 'Blues', 'Minor Blues', 90,
         [(d, 'm7' if d in (0, 5) else ('7alt' if d == 7 else '7'), 4)
          for d in (0, 5, 0, 0, 5, 5, 0, 0, 8, 7, 0, 7)] + [(0, 'm6', 4)])


def both(steps):
    """The left hand plays the same, an octave lower"""
    return steps, [([n - 12 for n in notes], length) for notes, length in steps]


def up_and_down(notes):
    return notes + notes[-2::-1]


def scale(root, degrees, octaves):
    return [root + 12 * o + d for o in range(octaves) for d in degrees] + [root + 12 * octaves]


def inversions(root, chord):
    """Root position, the inversions, and the root an octave higher"""
    result, current = [], [root + c for c in chord]
    for _ in range(len(chord) + 1):
        result.append(current)
        current = current[1:] + [current[0] + 12]
    return result


def main():
    for i, key in enumerate(KEYS):
        # Between F# below middle C, and F above it
        root = 60 + (i if i < 6 else i - 12)

        for quality, degrees in (('Major', MAJOR), ('Minor', NATURAL_MINOR)):
            five = [root + d for d in degrees[:5]]
            save('Five_Finger', f'{key} {quality} Five Finger', 80,
                 *both(line(up_and_down(five) + up_and_down(five)[1:], QUARTER)))

        for quality, degrees in (('Major', MAJOR), ('Minor', HARMONIC_MINOR)):
            label = 'Harmonic Minor' if quality == 'Minor' else 'Major'
            save('Scales', f'{key} {label} Scale', 80,
                 *both(line(up_and_down(scale(root, degrees, 2)), EIGHTH)))

        for quality, chord in (('Major', [0, 4, 7]), ('Minor', [0, 3, 7])):
            save('Arpeggios', f'{key} {quality} Arpeggio', 70,
                 *both(line(up_and_down(scale(root, chord, 2)), EIGHTH)))

            positions = up_and_down(inversions(root, chord))
            save('Chords', f'{key} {quality} Inversions', 70,
                 *both([(p, HALF) for p in positions[:-1]] + [(positions[-1], WHOLE)]))

            broken = [n for p in positions for n in (p[0], p[1], p[2], p[1])]
            save('Broken_Chords', f'{key} {quality} Broken Chords', 70,
                 *both(line(broken + [root], EIGHTH)))

        for name, chord in (('Dominant 7th', [0, 4, 7, 10]), ('Major 7th', [0, 4, 7, 11]),
                            ('Minor 7th', [0, 3, 7, 10])):
            positions = up_and_down(inversions(root, chord))
            save('Seventh_Chords', f'{key} {name} Inversions', 60,
                 *both([(p, HALF) for p in positions[:-1]] + [(positions[-1], WHOLE)]))

        # Close positions, with the roots in the left hand
        one, four, five = [0, 4, 7], [0, 5, 9], [-1, 2, 7]
        for name, chords, bass in (
                ('I IV V I', [one, four, five, one], [0, 5, 7, 0]),
                ('I V vi IV', [one, five, [0, 4, 9], four], [0, 7, 9, 5]),
                ('ii V I', [[2, 5, 9], [-1, 2, 7], one, one], [2, 7, 0, 0])):
            right = [([root + n for n in c], WHOLE) for c in chords] * 2
            left = [([root - 24 + b], WHOLE) for b in bass] * 2
            save('Progressions', f'{key} {name}', 80, right, left)

        save('Scales', f'Chromatic from {key}', 80,
             *both(line(up_and_down(list(range(root, root + 13))), EIGHTH)))

        jazz(root)


main()
