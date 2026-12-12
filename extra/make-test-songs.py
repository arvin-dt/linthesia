#!/usr/bin/env python3
# Writes the MIDI files in tests/music, which only the tests use. They're made
# here, so anything may be done with them. Run it again after changing one:
# python3 extra/make-test-songs.py

import os
import struct

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tests', 'music')
PPQ = 192
BAR = PPQ * 4
BARS = 56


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


def song(path, tracks):
    with open(path, 'wb') as f:
        f.write(b'MThd' + struct.pack('>IHHH', 6, 1, len(tracks), PPQ))
        for t in tracks:
            f.write(track(t))


def note(events, channel, start, length, pitch, velocity=80):
    # Offs before ons at the same time, so repeated keys are struck again
    events.append((start, 1, bytes([0x90 | channel, pitch, velocity])))
    events.append((start + length, 0, bytes([0x80 | channel, pitch, 0])))


def part(name, channel, programs, controllers=(7, 10)):
    """A track named so, with its programs at their times: [(tick, program)]"""
    events = [(0, 0, meta(0x03, name.encode())), (0, 0, meta(0x20, bytes([channel])))]
    for c in controllers:
        events.append((0, 0, bytes([0xB0 | channel, c, 100 if c == 7 else 64])))
    for when, program in programs:
        events.append((when, 0, bytes([0xC0 | channel, program])))
    return events


# I vi IV V in C, from the root
CHORDS = [(48, [0, 4, 7]), (45, [0, 3, 7]), (41, [0, 4, 7]), (43, [0, 4, 7])]


def chord_of(bar):
    return CHORDS[bar % len(CHORDS)]


def band():
    """Like a pop song arranged for a band: a piano that starts as another instrument
    and plays both hands, a second piano only in the intro, bass, strings, a melody,
    drums, and a track with nothing but a controller."""
    tempo = [(0, 0, meta(0x51, struct.pack('>I', 750000)[1:])),
             (0, 0, meta(0x58, bytes([4, 2, 24, 8]))),
             (0, 0, meta(0x59, bytes([0, 0]))),
             (BAR, 0, meta(0x51, struct.pack('>I', 857142)[1:])),
             ((BARS - 1) * BAR, 0, meta(0x51, struct.pack('>I', 909090)[1:]))]

    # Both hands: the root on every beat, a chord above it on every beat
    piano = part('Piano', 0, [(0, 5), (196, 0)], (7, 10, 64))
    for bar in range(1, BARS):
        root, shape = chord_of(bar)
        for beat in range(4):
            t = bar * BAR + beat * PPQ
            note(piano, 0, t, PPQ - 8, root - 12 if beat % 2 == 0 else root - 5)
            for k in shape:
                note(piano, 0, t, PPQ - 8, root + 12 + k - (12 if root + 12 + k > 65 else 0), 70)

    # Only the intro
    intro = part('Piano 2', 4, [(0, 0), (236, 0)], (7, 10, 64))
    for i in range(63):
        root, shape = chord_of(1 + i // 16)
        note(intro, 4, BAR + i * PPQ // 4, PPQ // 4, [36, 48, 55, 60, 62][i % 5] if i % 4 else root - 12, 60)

    bass = part('Bass', 1, [(0, 0), (206, 33)])
    for bar in range(13, 45):
        root, _ = chord_of(bar)
        for half in range(2):
            note(bass, 1, bar * BAR + half * BAR // 2, BAR // 2 - 8, root - 12 + (7 if half else 0) - (12 if root - 5 > 43 else 0))

    strings = part('Strings', 2, [(0, 0), (216, 49)])
    count = 0
    for bar in range(17, BARS):
        root, shape = chord_of(bar)
        for k in shape:
            for octave in (12, 24):
                if count < 185 and 55 <= root + octave + k <= 88:
                    note(strings, 2, bar * BAR, BAR - 8, root + octave + k, 60)
                    count += 1

    # A tune of its own, stepping around the chord
    melody = part('Melody', 3, [(0, 2), (226, 22)], (1, 7, 10))
    steps = [0, 2, 4, 2, 4, 5, 7, 5]
    t = 5 * BAR + 52
    for i in range(220):
        root, shape = chord_of(t // BAR)
        pitch = 60 + (root + shape[i % 3] + steps[i % len(steps)]) % 12 + (7 if i % 11 == 0 else 0)
        length = PPQ if i % 4 else PPQ // 2
        note(melody, 3, t, length - 8, min(79, pitch))
        t += length

    drums = part('Drums', 9, [(0, 0), (286, 0)])
    hits = 0
    for bar in range(13, BARS):
        for eighth in range(8):
            t = bar * BAR + eighth * PPQ // 2
            for pitch in ([36] if eighth % 4 == 0 else [38] if eighth % 4 == 2 else []) + [42]:
                if hits < 535:
                    note(drums, 9, t, PPQ // 4, pitch, 90)
                    hits += 1
            if eighth == 7 and bar % 4 == 3 and hits < 535:
                note(drums, 9, t, PPQ // 4, 49, 100)
                hits += 1

    # Nothing but a controller
    empty = [(0, 0, meta(0x20, bytes([5]))), (0, 0, bytes([0xB5, 7, 100]))]

    return [tempo, piano, bass, strings, melody, intro, drums, empty]


def main():
    os.makedirs(ROOT, exist_ok=True)
    song(os.path.join(ROOT, 'Band.mid'), band())


if __name__ == '__main__':
    main()
