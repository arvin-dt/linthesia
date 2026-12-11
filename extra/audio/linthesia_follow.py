"""A song, as it's played in a recording of it.

The notes, hands and bars stay those of the song, which may come from sheet music.
Its timing and how loud each note is come from the recording, and notes that
are a semitone or an octave from what was heard there are corrected.
Needs nothing but Python, so it can be tried without the models.
"""

import bisect
import collections
import struct

TOGETHER = 0.05      # seconds, of notes heard as one chord
SPREAD = 0.09        # seconds, of a chord that's played a little spread
NEAR = 0.15          # seconds, of a note that's heard where it's written
MIN_SPB, MAX_SPB = 60 / 400, 60 / 15  # seconds of a beat
MIN_MATCHED = 0.3    # of the notes, or it isn't a recording of this song

Heard = collections.namedtuple("Heard", "start end pitch velocity")


class Unfit(Exception):
    pass


# ---- Reading ----

def _number(data, i):
    n = 0
    while True:
        n = (n << 7) | (data[i] & 0x7F)
        i += 1
        if not data[i - 1] & 0x80:
            return n, i


class Song:
    """Its events as they are, track by track, and the notes in them."""

    def __init__(self, data):
        if data[:4] != b"MThd":
            raise Unfit("it isn't a MIDI file")
        length, _, count, self.division = struct.unpack(">IHHH", data[4:14])
        if self.division & 0x8000 or self.division == 0:
            raise Unfit("its timing can't be followed")
        at = 8 + length
        self.tracks = []  # of [pulse, status, bytes after it]
        self.tempos = []  # pulse, microseconds of a beat
        for _ in range(count):
            if data[at:at + 4] != b"MTrk":
                break
            size = struct.unpack(">I", data[at + 4:at + 8])[0]
            self.tracks.append(self._events(data[at + 8:at + 8 + size]))
            at += 8 + size
        self.tempos.sort()

        # Notes: [track, index of on, index of off, start, end, pitch]
        self.notes = []
        for t, events in enumerate(self.tracks):
            sounding = {}
            for i, (pulse, status, rest) in enumerate(events):
                kind, channel = status & 0xF0, status & 0x0F
                if kind == 0x90 and rest[1] > 0:
                    sounding.setdefault((channel, rest[0]), []).append((i, pulse))
                elif kind == 0x80 or (kind == 0x90 and rest[1] == 0):
                    on = sounding.get((channel, rest[0]))
                    if on:
                        j, start = on.pop(0)
                        self.notes.append([t, j, i, start, pulse, rest[0]])
        self.notes.sort(key=lambda n: (n[3], n[5]))

    def _events(self, data):
        events, i, pulse, running = [], 0, 0, 0
        while i < len(data):
            delta, i = _number(data, i)
            pulse += delta
            status = data[i]
            if status == 0xFF:
                kind = data[i + 1]
                size, j = _number(data, i + 2)
                body = data[j:j + size]
                if kind == 0x51 and size == 3:
                    self.tempos.append((pulse, int.from_bytes(body, "big")))
                elif kind != 0x2F:
                    events.append([pulse, 0xFF, bytes([kind]) + _bytes_of(size) + body])
                i = j + size
                continue
            if status in (0xF0, 0xF7):
                size, j = _number(data, i + 1)
                events.append([pulse, status, _bytes_of(size) + data[j:j + size]])
                i = j + size
                continue
            if status & 0x80:
                running = status
                i += 1
            size = 1 if running & 0xF0 in (0xC0, 0xD0) else 2
            events.append([pulse, running, bytes(data[i:i + size])])
            i += size
        return events

    def seconds(self, pulse):
        """As it's written"""
        at, time, tempo = 0, 0.0, 500000
        for p, t in self.tempos:
            if p >= pulse:
                break
            time += (p - at) * tempo / 1e6 / self.division
            at, tempo = p, t
        return time + (pulse - at) * tempo / 1e6 / self.division


def _bytes_of(n):
    out = [n & 0x7F]
    while n > 0x7F:
        n >>= 7
        out.insert(0, n & 0x7F | 0x80)
    return bytes(out)


# ---- Following ----

def _chords(items, key, close):
    """Indices of items that begin together, by key"""
    chords = []
    for i in sorted(range(len(items)), key=lambda i: key(items[i])):
        if chords and key(items[i]) - key(items[chords[-1][0]]) <= close:
            chords[-1].append(i)
        else:
            chords.append([i])
    return chords


def _cost(a, b):
    """Of two chords of pitches: 0 if they're the same, 1 if nothing is alike"""
    same = len(a & b)
    classes = len({p % 12 for p in a} & {p % 12 for p in b})
    return 1 - (2 * same + 0.5 * (classes - min(classes, same))) / (len(a) + len(b))


def align(written, heard):
    """Pairs of chords, in order, as dynamic time warping finds them.
    Only near the diagonal, so long songs don't take long."""
    n, m = len(written), len(heard)
    band = max(300, (max(n, m) * 3) // 10)
    inf = float("inf")
    cost = [None] * n
    came = [None] * n
    previous = None
    for i in range(n):
        middle = i * m // max(n, 1)
        low, high = max(0, middle - band), min(m, middle + band + 1)
        row = {}
        back = {}
        for j in range(low, high):
            c = _cost(written[i], heard[j])
            if i == 0 and j == 0:
                row[j], back[j] = c, None
                continue
            best, step = inf, None
            if previous is not None:
                if j - 1 in previous and previous[j - 1] < best:
                    best, step = previous[j - 1], (i - 1, j - 1)
                if j in previous and previous[j] + 0.5 * c < best:
                    best, step = previous[j] + 0.5 * c, (i - 1, j)
            if j - 1 in row and row[j - 1] + 0.5 * c < best:
                best, step = row[j - 1] + 0.5 * c, (i, j - 1)
            if step is None and i == 0:
                # The recording may begin with something else
                best, step = 0.2 * j, None
            if best < inf:
                row[j], back[j] = best + c, step
        cost[i], came[i], previous = row, back, row

    # From the end of the song, wherever the recording ended
    last = cost[n - 1]
    if not last:
        return []
    j = min(last, key=lambda k: last[k] + 0.2 * (m - 1 - k))
    i, path = n - 1, []
    while (i, j) is not None and i >= 0:
        path.append((i, j))
        step = came[i].get(j)
        if step is None:
            break
        i, j = step
    path.reverse()
    return path


def follow(song, heard):
    """The file of the song as it was heard, and what to check"""
    if not song.notes:
        raise Unfit("the song has no notes")
    heard = sorted(heard)
    if not heard:
        raise Unfit("no notes were heard")
    per_beat = song.division

    written_chords = _chords(song.notes, lambda n: n[3], 0)
    heard_chords = _chords(heard, lambda h: h.start, TOGETHER)
    written = [{song.notes[k][5] for k in c} for c in written_chords]
    sounds = [{heard[k].pitch for k in c} for c in heard_chords]
    path = align(written, sounds)

    # Where each chord of the song is, if it was heard well enough
    best = {}
    for i, j in path:
        c = _cost(written[i], sounds[j])
        if c < 0.75 and (i not in best or c < best[i][0]):
            best[i] = (c, heard[heard_chords[j][0]].start, j)
    anchors = sorted((song.notes[written_chords[i][0]][3], b[1]) for i, b in best.items())

    # In order, at most one each half beat, and at a pace that can be
    anchors = _clean(_steady(anchors, per_beat), per_beat)
    if len(anchors) < 2:
        raise Unfit("the recording doesn't seem to be of this song")

    # Again, near where that pace says each chord is. Chords played again and again
    # are told apart so, even where one of them wasn't heard.
    chord_starts = [heard[c[0]].start for c in heard_chords]
    # With what follows closely, as a hand doesn't play all of a chord at once
    spread = []
    for j in range(len(sounds)):
        pitches, k = set(sounds[j]), j + 1
        while k < len(sounds) and chord_starts[k] - chord_starts[j] <= SPREAD:
            pitches |= sounds[k]
            k += 1
        spread.append(pitches)

    def again(expect):
        picks = {}  # heard chord: score, written chord
        for i, chord in enumerate(written_chords):
            pulse = song.notes[chord[0]][3]
            t = expect(pulse)
            window = max(0.15, 0.5 * (expect(pulse + per_beat) - t))
            found = None
            # Near where the pace says, or where the first pass found it, as the pace may change at once
            # (a fermata). Of chords that are alike, the one nearer to the pace.
            near = range(bisect.bisect_left(chord_starts, t - window), bisect.bisect_right(chord_starts, t + window))
            for j in sorted(set(near) | ({best[i][2]} if i in best else set())):
                c = min(_cost(written[i], sounds[j]), _cost(written[i], spread[j]))
                # Farther from the pace costs more, but what the first pass found may be far
                off = abs(chord_starts[j] - t) / window
                score = c + (0.3 * min(1.0, off) if i in best and j == best[i][2] else 0.6 * off)
                if c < 0.75 and (found is None or score < found[0]):
                    found = (score, j)
            # Each heard chord is of one written chord, the one it's most like
            if found and (found[1] not in picks or found[0] < picks[found[1]][0]):
                picks[found[1]] = (found[0], i)
        pairs = {i: j for j, (_, i) in picks.items()}
        points = _spikes(_steady(sorted((song.notes[written_chords[i][0]][3], chord_starts[j]) for i, j in pairs.items()), per_beat))
        return pairs, points

    paired, found = again(lambda pulse: _time(anchors, pulse))
    if len(found) >= 2:
        anchors = found

    def time(pulse):
        return _time(anchors, pulse)

    # Each written note, and the one heard of it
    by_pitch = collections.defaultdict(list)
    for k, h in enumerate(heard):
        by_pitch[h.pitch].append(k)
    starts = {p: [heard[k].start for k in ks] for p, ks in by_pitch.items()}
    used = set()

    def nearest(pitch, t):
        ks = by_pitch.get(pitch)
        if not ks:
            return None
        at = bisect.bisect_left(starts[pitch], t)
        found = None
        for x in range(max(0, at - 3), min(len(ks), at + 3)):
            k = ks[x]
            if k not in used and abs(heard[k].start - t) <= NEAR and (found is None or abs(heard[k].start - t) < abs(heard[found].start - t)):
                found = k
        return found

    # Heard with the chord it was paired with: those a little after it too, as chords are spread
    chord_of = {}
    for i, chord in enumerate(written_chords):
        for x in chord:
            chord_of[x] = i
    note_starts = [h.start for h in heard]

    def pool(x):
        j = paired.get(chord_of[x])
        if j is None:
            return []
        t = chord_starts[j]
        return range(bisect.bisect_left(note_starts, t - 0.03), bisect.bisect_right(note_starts, t + NEAR))

    def take(x, wanted):
        for k in pool(x):
            if k not in used and heard[k].pitch == wanted:
                return k
        return None

    velocity, pitch = {}, {}
    for x, n in enumerate(song.notes):
        k = take(x, n[5])
        if k is None:
            k = nearest(n[5], time(n[3]))
        if k is not None:
            used.add(k)
            velocity[x] = heard[k].velocity
    matched = len(velocity)

    # Misread: a semitone or an octave from what was heard in its chord, which nothing else explains.
    # Only in chords that were mostly heard as they're written.
    heard_of = collections.Counter(chord_of[x] for x in velocity)
    corrected = 0
    for x, n in enumerate(song.notes):
        if x in velocity or heard_of[chord_of[x]] * 2 < len(written_chords[chord_of[x]]) - 1:
            continue
        for step in (1, -1, 12, -12):
            if not 21 <= n[5] + step <= 108 or any(o[3] == n[3] and o[5] == n[5] + step for o in song.notes):
                continue
            k = take(x, n[5] + step)
            if k is not None:
                used.add(k)
                velocity[x] = heard[k].velocity
                pitch[x] = n[5] + step
                corrected += 1
                break

    if matched + corrected < MIN_MATCHED * len(song.notes):
        raise Unfit("the recording doesn't seem to be of this song: few of its notes were heard")

    # Those that weren't heard are as loud as those around them
    heard_loud = sorted((song.notes[x][3], v) for x, v in velocity.items())
    pulses = [p for p, _ in heard_loud]
    for x, n in enumerate(song.notes):
        if x not in velocity:
            at = bisect.bisect_left(pulses, n[3])
            near = [v for _, v in heard_loud[max(0, at - 4):at + 4]]
            velocity[x] = sorted(near)[len(near) // 2] if near else 64

    checks = []
    if corrected:
        checks.append("%d %s changed to what was heard" % (corrected, "note was" if corrected == 1 else "notes were"))
    unheard = len(song.notes) - matched - corrected
    if unheard > 0.05 * len(song.notes):
        checks.append("%d notes weren't heard, they may be wrong" % unheard)
    checks += _odd_bars(song)
    return _write(song, anchors, velocity, pitch), checks


def _time(anchors, pulse):
    k = bisect.bisect_right([a[0] for a in anchors], pulse) - 1
    k = min(max(k, 0), len(anchors) - 2)
    (p0, t0), (p1, t1) = anchors[k], anchors[k + 1]
    return t0 + (pulse - p0) * (t1 - t0) / (p1 - p0)


def _clean(anchors, per_beat, reach=3):
    """Without those that are far from where their neighbors say they'd be"""
    for _ in range(3):
        if len(anchors) < 2 * reach + 1:
            return anchors
        kept = []
        for k, (p, t) in enumerate(anchors):
            before, after = anchors[max(0, k - reach):k], anchors[k + 1:k + 1 + reach]
            near = before + after
            # A straight line through them
            mp = sum(a[0] for a in near) / len(near)
            mt = sum(a[1] for a in near) / len(near)
            var = sum((a[0] - mp) ** 2 for a in near)
            slope = sum((a[0] - mp) * (a[1] - mt) for a in near) / var if var else 0
            expected = mt + slope * (p - mp)
            # Beside only some of them, the line may bend away
            allowed = max(0.08, 0.25 * slope * per_beat) * (1 if before and after else 3)
            if abs(t - expected) <= allowed:
                kept.append((p, t))
        if len(kept) == len(anchors) or len(kept) < 2:
            return kept if len(kept) >= 2 else anchors
        anchors = kept
    return anchors


def _spikes(anchors):
    """Without one that's far from the line between its neighbors, for how far apart they are"""
    kept = anchors[:1]
    for k in range(1, len(anchors) - 1):
        (p0, t0), (p, t), (p1, t1) = kept[-1], anchors[k], anchors[k + 1]
        expected = t0 + (p - p0) * (t1 - t0) / (p1 - p0)
        if abs(t - expected) <= 0.35 * (t1 - t0):
            kept.append((p, t))
    return kept + anchors[-1:] if len(anchors) > 1 else kept


def _steady(anchors, per_beat):
    result = []
    for p, t in anchors:
        if result and (p - result[-1][0] < per_beat // 2 or t <= result[-1][1]):
            continue
        if result:
            spb = (t - result[-1][1]) * per_beat / (p - result[-1][0])
            if not MIN_SPB <= spb <= MAX_SPB:
                continue
        result.append((p, t))
    # Without one that's far from both of its neighbors
    kept = result[:1]
    for a, b, c in zip(result, result[1:], result[2:]):
        before = (b[1] - a[1]) / (b[0] - a[0])
        after = (c[1] - b[1]) / (c[0] - b[0])
        whole = (c[1] - a[1]) / (c[0] - a[0])
        if max(before, after) > 3 * whole or min(before, after) < whole / 3:
            continue
        kept.append(b)
    if len(result) > 1:
        kept.append(result[-1])
    return kept


def _odd_bars(song):
    """A time signature only for a bar or two, between two of another one, may be misread"""
    signatures = sorted({(e[0], e[2][2], e[2][3]) for track in song.tracks for e in track
                         if e[1] == 0xFF and e[2][0] == 0x58 and len(e[2]) >= 4})
    checks = []
    for before, (pulse, top, bottom), after in zip(signatures, signatures[1:], signatures[2:]):
        bar = top * song.division * 4 / 2 ** bottom
        if before[1:] == after[1:] != (top, bottom) and (after[0] - pulse) <= 2 * bar:
            checks.append("a bar of %d/%d among others may be misread" % (top, 2 ** bottom))
    return checks


def _write(song, anchors, velocity, pitch):
    events = [[list(e) for e in track] for track in song.tracks]
    for x, n in enumerate(song.notes):
        t, on, off = n[0], n[1], n[2]
        p = pitch.get(x, n[5])
        events[t][on][2] = bytes([p, min(max(velocity[x], 1), 127)])
        events[t][off][2] = bytes([p, events[t][off][2][1]])

    # The pace between each heard place, and before the first as after it
    tempos = []
    for (p0, t0), (p1, t1) in zip(anchors, anchors[1:]):
        tempos.append((p0, round((t1 - t0) * 1e6 * song.division / (p1 - p0))))
    tempos[0] = (0, tempos[0][1])
    out = []
    for k, track in enumerate(events):
        items = [(e[0], 1, bytes([e[1]]) + e[2]) for e in track]
        if k == 0:
            items += [(p, 0, b"\xff\x51\x03" + min(max(t, 1), 0xFFFFFF).to_bytes(3, "big")) for p, t in tempos]
        items.sort(key=lambda e: (e[0], e[1]))
        data, at = b"", 0
        for pulse, _, body in items:
            data += _bytes_of(pulse - at) + body
            at = pulse
        data += b"\x00\xff\x2f\x00"
        out.append(b"MTrk" + struct.pack(">I", len(data)) + data)
    return b"MThd" + struct.pack(">IHHH", 6, 1, len(out), song.division) + b"".join(out)
