"""What's made of the notes and beats of a recording. Needs no models.
  audio.py FOLDER"""

import random
import struct
import sys

sys.path.insert(0, sys.argv[1])
import linthesia_audio as a  # noqa: E402

fails = 0


def check(ok, what):
    global fails
    if not ok:
        fails += 1
        print("FAIL: " + what)


def N(start, pitch, length=0.4, velocity=70):
    return a.Note(start, start + length, pitch, velocity)


def read(data):
    """Tracks of (seconds, status, bytes), as a player would play them"""
    assert data[:4] == b"MThd"
    _, count, pulses = struct.unpack(">HHH", data[8:14])
    at, tracks = 14, []
    for _ in range(count):
        assert data[at:at + 4] == b"MTrk"
        size = struct.unpack(">I", data[at + 4:at + 8])[0]
        d, i, pulse, events = data[at + 8:at + 8 + size], 0, 0, []
        at += 8 + size
        while i < len(d):
            n = 0
            while True:
                n = n << 7 | d[i] & 0x7F
                i += 1
                if not d[i - 1] & 0x80:
                    break
            pulse += n
            s = d[i]
            if s == 0xFF:
                kind, size2 = d[i + 1], d[i + 2]
                events.append((pulse, 0xFF00 | kind, d[i + 3:i + 3 + size2]))
                i += 3 + size2
            else:
                size2 = 1 if s & 0xF0 == 0xC0 else 2
                events.append((pulse, s, d[i + 1:i + 1 + size2]))
                i += 1 + size2
        tracks.append(events)
    assert at == len(data)
    tempos = [(p, int.from_bytes(b, "big")) for p, s, b in tracks[0] if s == 0xFF51]

    def seconds(pulse):
        t, last, tempo = 0.0, 0, 500000
        for p, new in tempos:
            if p >= pulse:
                break
            t += (p - last) * tempo / pulses / 1e6
            last, tempo = p, new
        return t + (pulse - last) * tempo / pulses / 1e6

    return tracks, seconds


# Python reads all .pth files beside packages when it starts, and fails if they're something else
check(not any(f.endswith(".pth") for f in (a.BEATS_FILE, a.COVER_FILE)), "models aren't called .pth")

# Beats: one that's doubled, one that's missing, and slowing down
b = [0.5 * i for i in range(40)]
check(a.even_beats(b) == b, "even beats stay")
check(len(a.even_beats(b[:10] + [4.6] + b[10:])) == 40, "an extra one goes")
check(len(a.even_beats(b[:10] + b[11:])) == 40, "a missing one is added")
slow, t = [], 0.0
for i in range(60):
    slow.append(t)
    t += 0.5 * 1.012 ** i
check(a.even_beats(slow) == slow, "slowing down to half is followed")
check(a.even_beats([1, 2]) == [] and a.even_beats([]) == [] and a.even_beats([1] * 9) == [], "too few")

# Bars
check(a.find_meter(b, b[2::3]) == (3, 2, True), "waltz with a pickup")
check(a.find_meter(b, b[::4]) == (4, 0, True), "common time")
check(not a.find_meter(b, [b[i] for i in (0, 3, 7, 9, 14, 16, 21)])[2], "odd bars aren't certain")
check(not a.find_meter(b, [])[2], "no bars aren't certain")

# Times stay as played, and bars begin where they were heard
random.seed(3)
for meter, start in ((4, 0.0), (3, 1.3), (4, 7.7), (2, 0.2)):
    beats, t = [], start
    for i in range(80):
        beats.append(t)
        t += 0.5 + 0.1 * random.random()
    for lead in (0.0, 0.9):
        first = max(0.0, beats[0] - lead)
        notes = [N(first, 60)] + [N(random.uniform(first + .5, beats[-1]), random.randint(30, 90)) for _ in range(200)]
        data, checks = a.build(notes, [(beats[3], beats[5])], beats, beats[1::meter])
        tracks, seconds = read(data)
        on = sorted((seconds(p), d[0]) for tr in tracks[1:] for p, s, d in tr if s & 0xF0 == 0x90)
        want = sorted((n.start, n.pitch) for n in a.tidy(notes))
        offset = on[0][0] - want[0][0]
        check(len(on) == len(want) and max(abs(x[0] - offset - y[0]) for x, y in zip(on, want)) < 0.003, "times %s %s" % (meter, start))
        check(not checks, "nothing to check")
        pulses = [a.Grid(a.even_beats(beats), min(n.start for n in notes), meter, 1).pulse(x) for x in beats[1::meter]]
        check(all(p % (meter * a.PULSES) == 0 for p in pulses), "bars %s %s %s" % (meter, start, pulses[:3]))
        check(on[0][0] < (meter + 1) * 0.65, "begins within a bar")
        ended = sorted((s & 0xF, d[0]) for tr in tracks[1:] for p, s, d in tr if s & 0xF0 == 0x80)
        check(len(ended) == len(on), "all end")
        check(all(sum(s & 0xF0 == 0xB0 for _, s, _ in tr) == 2 for tr in tracks[1:]), "both hands have the pedal")

# Without beats there's a song anyway
data, checks = a.build([N(3 + i, 60) for i in range(5)], [], [], [])
check(len(checks) == 1 and "no beat" in checks[0], "no beat is told")
tracks, seconds = read(data)
check(seconds(next(p for p, s, d in tracks[1] if s & 0xF0 == 0x90)) < 0.01, "begins right away")
check(len(tracks) == 2, "one hand")
checks = a.build([N(i / 4, 60 + i % 5, 0.01) for i in range(40)], [], b, b[::4])[1]
check(any("very short" in c for c in checks), "short notes are told")
checks = a.build([N(0.3 * i + 0.013, 60 + i % 5, 0.01) for i in range(40)], [], b, b[::4])[1]
check(any("very short" in c for c in checks), "short notes are told, wherever they are")
checks = a.build([N(i / 4, 60 + i % 5, 0.01 if i % 6 == 0 else 0.2) for i in range(60)], [], b, b[::4])[1]
check(checks == [], "some short notes are usual")
try:
    a.build([], [], b, b)
    check(False, "no notes")
except a.Unusable:
    pass

# The same key at once, or before it was let go
t = a.tidy([N(1, 60, 1), N(1.01, 60, 2), N(2, 60, 1), N(2.05, 60, 0.001)])
check([n.start for n in t] == [1, 2, 2.05], "doubled notes are one")
check(t[0].end == 2 and t[1].end == 2.05 and abs(t[2].end - 2.11) < 1e-9, "they end before the next")


# Hands: accompaniment and melody, also where both are high or low
def hands(pairs):
    notes = [N(i * 0.3, p) for i, (l, r) in enumerate(pairs) for p in l + r]
    want = [left for l, r in pairs for left in [True] * len(l) + [False] * len(r)]
    got = a.split_hands(notes)
    return sum(x == y for x, y in zip(got, want)) / len(want)


check(hands([([36 + i % 12, 43 + i % 12], [64 + i % 9, 72 + i % 5]) for i in range(60)]) == 1, "usual hands")
check(hands([([60, 64], [76, 81]) for _ in range(40)]) == 1, "both high")
check(hands([([31, 38], [50, 55]) for _ in range(40)]) == 1, "both low")
check(hands([([48, 52, 55], []) if i % 2 else ([], [67, 72]) for i in range(40)]) == 1, "in turns")

# The peaks of a cover, in steps of 16 ms: a flat one, one between frames, and one that's too short
class Table(list):
    def __getitem__(self, at):
        return Column([row[at[1]] for row in self])


class Column(list):
    def tolist(self):
        return list(self)


def table(rows):
    return Table([r + [0] * 87 for r in rows])


try:
    import torch  # noqa: F401
    import linthesia_cover as cover
except ImportError:
    cover = None
if cover:
    on = [[0.0] for _ in range(60)]
    on[10], on[11], on[30], on[31], on[50] = [0.9], [0.9], [0.8], [0.7], [0.6]
    held = [[1.0 if 10 <= i < 25 or 30 <= i < 40 or 50 <= i < 53 else 0.0] for i in range(60)]
    got = cover.find_notes(table(on), table(held), table([[64]] * 60))
    check(all(n[2] == 21 and n[3] == 64 for n in got), "key and velocity")
    check(any(abs(n[1] - 25 * 0.016) < 1e-9 for n in got), "ends with the frames")
    check(any(30 * 0.016 < n[0] < 31 * 0.016 for n in got), "between frames")
    check(not any(n[0] > 45 * 0.016 for n in got), "too short")
    check(cover.find_notes(table([[0.4]] * 60), table(held), table([[64]] * 60)) == [], "no peaks")
    check(cover.find_notes(table(on), table(held), table([[0]] * 60)) == [], "silent ones")

for n, want in ((0, b"\x00"), (127, b"\x7f"), (128, b"\x81\x00"), (16384, b"\x81\x80\x00")):
    check(a.number(n) == want, "number %d" % n)

# ---- Very short notes ----

# A fast melody of short notes stays, and so does a flourish
fast = [N(i * 0.12, [80, 78, 82, 80][i % 4], 0.1, 60) for i in range(16)]
check(len(a.drop_ghosts(fast)) == 16, "a fast melody of short notes stays")
flourish = [N(10, 65, 0.07, 38), N(10.3, 68, 0.09, 42), N(10.6, 70, 0.12, 59), N(10.9, 75, 0.06, 63), N(10, 41, 2, 70)]
check(len(a.drop_ghosts(flourish)) == 5, "a flourish stays, though it begins softly")
# A string that rang along, much quieter, and a key heard again while it sounds
ghosts = [N(20, 61, 1.0, 46), N(20, 49, 1.0, 50), N(20.2, 46, 0.07, 9), N(20.4, 61, 0.08, 40)]
check(sorted(n.pitch for n in a.drop_ghosts(ghosts)) == [49, 61], "ghosts go")
# Short but as loud as the rest, and alone: it may be a note that was meant
check(len(a.drop_ghosts([N(30, 60, 1.0, 50), N(30.3, 72, 0.08, 48)])) == 2, "a short note that's loud stays")

# ---- Hands of broken chords ----

# Eb minor broken in the left hand, alone at first, then under a melody that's held above it
figure = [63, 66, 70]
alone_then_under = [N(i * 0.5, figure[i % 3], 0.45) for i in range(36)]
alone_then_under += [N(9 + i * 1.5, p, 1.4, 90) for i, p in enumerate([78, 75, 77, 82, 80, 78])]
left = a.split_hands(alone_then_under)
check(all(left[:36]), "a broken chord under a melody is the left hand's, also where it begins alone")
check(not any(left[36:]), "the melody above it is the right hand's")

# Broken in the right hand, over a bass that's held: it stays the right hand's
over = [N(i * 0.5, [72, 76, 79][i % 3], 0.45) for i in range(24)]
over += [N(i * 2.0, p, 1.9) for i, p in enumerate([36, 41, 43, 36, 41, 43])]
left = a.split_hands(over)
check(not any(left[:24]) and all(left[24:]), "a broken chord over a bass is the right hand's")

# Held under a melody: one hand doesn't hold a key while striking others an octave and more away
held = [N(0, 50, 4.0), N(0, 74, 0.9), N(1, 76, 0.9), N(2, 62, 0.9), N(3, 77, 0.9)]
left = a.split_hands(held)
check(left[0] and not left[1] and not left[4], "a held bass stays the left hand's")

# ---- Following a recording ----

import linthesia_follow as fo  # noqa: E402


def score(chords, signatures=((0, 4, 2),), division=480):
    """A song of chords of (beats, pitches, hand), a track for each hand, as sheet music makes it"""
    first = [(0, 0, b"\xff\x51\x03" + (500000).to_bytes(3, "big"))]
    for beat, top, bottom in signatures:
        first.append((round(beat * division), 0, bytes([0xFF, 0x58, 4, top, bottom, 24, 8])))
    tracks = [first, [(0, 0, b"\xff\x03\x0aRight Hand")], [(0, 0, b"\xff\x03\x09Left Hand")]]
    for beat, pitches, left in chords:
        on = round(beat * division)
        for p in pitches:
            tracks[2 if left else 1].append((on, 2, bytes([0x90, p, 64])))
            tracks[2 if left else 1].append((on + division // 2 - 10, 1, bytes([0x80, p, 0])))
    out = b""
    for t in tracks:
        data, at = b"", 0
        for pulse, _, body in sorted(t):
            data += a.number(pulse - at) + body
            at = pulse
        data += b"\x00\xff\x2f\x00"
        out += b"MTrk" + struct.pack(">I", len(data)) + data
    return b"MThd" + struct.pack(">IHHH", 6, 1, len(tracks), division) + out


# Chords that come again and again, in the left hand, under a melody
random.seed(5)
written = []
for i in range(64):
    beat = 0.5 * i
    written.append((beat, [52 + (i // 8) % 3, 55, 59], True))
    if i % 2 == 0:
        written.append((beat, [71 + (i // 2) % 5], False))
song = fo.Song(score(written))
check(len(song.notes) == 64 * 3 + 32 and song.division == 480, "the song is read")


def played(beat):
    # Slower than written, slowing down, with 3 seconds of nothing before it
    return 3 + beat * 0.8 + 0.004 * beat * beat


heard = []
for beat, pitches, _ in written:
    for p in pitches:
        if random.random() < 0.03:
            continue
        t = played(beat) + random.gauss(0, 0.015)
        heard.append(fo.Heard(t, t + 0.3, p, 30 + int(beat * 2)))
# A misread: the song has a semitone too high where it's heard lower
wrong = next(n for n in song.notes if n[3] == 480 * 10 and n[5] >= 71)
wrong_track, wrong_on = wrong[0], wrong[1]
song.tracks[wrong_track][wrong_on][2] = bytes([wrong[5] + 1, 64])
song.tracks[wrong_track][wrong[2]][2] = bytes([wrong[5] + 1, 0])
original_pitch = wrong[5]
wrong[5] += 1

data, said = fo.follow(song, heard)
back = fo.Song(data)
check(len(back.notes) == len(song.notes), "every note stays")
check([len(t) for t in back.tracks] == [len(t) for t in song.tracks], "every track and event stays")
check(any(e[1] == 0xFF and e[2][:1] == b"\x03" and b"Left Hand" in e[2] for e in back.tracks[2]), "names stay")
check(all(n[3] == m[3] for n, m in zip(back.notes, sorted(song.notes, key=lambda n: (n[3], n[5])))), "bars and beats stay")
start = back.seconds(back.notes[0][3])
errors = [abs(back.seconds(n[3]) - start - (played(n[3] / 480) - played(0))) for n in back.notes]
check(max(errors) < 0.1, "the timing is the recording's: %.3f" % max(errors))
fixed = [n for n in back.notes if n[3] == 480 * 10 and n[5] >= 71]
check([n[5] for n in fixed] == [original_pitch] and any("1 note was changed" in c for c in said), "a misread note is corrected")
loud = {n[3]: n for n in back.notes}
check(back.tracks[loud[480 * 30][0]][loud[480 * 30][1]][2][1] > back.tracks[loud[0][0]][loud[0][1]][2][1] + 40,
      "the loudness is the recording's")

# Not one of another song
other = [fo.Heard(3 + 0.3 * i, 3.2 + 0.3 * i, 40 + (i * 7) % 30, 60) for i in range(150)]
try:
    fo.follow(song, other)
    check(False, "another song is refused")
except fo.Unfit:
    pass

# A bar of 9/8 among those of 4/4 is told
odd = fo.Song(score(written, ((0, 4, 2), (8, 9, 3), (12.5, 4, 2))))
check(any("9/8" in c for c in fo.follow(odd, heard)[1]), "an odd bar is told")

print("All passed" if not fails else "%d failed" % fails)
sys.exit(1 if fails else 0)
