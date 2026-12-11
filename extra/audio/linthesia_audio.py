"""Reads a recording of a piano into MIDI, for Linthesia.

  linthesia-audio AUDIO OUT.mid    says "progress N" (percent), and "check TEXT"
                                   for what may be wrong
  linthesia-audio --cover AUDIO OUT.mid
                                   a piano cover of a song with any instruments
  linthesia-audio --follow SONG.mid AUDIO OUT.mid
                                   the song as it's played in a recording of it
  linthesia-audio --init           downloads what's missing
  linthesia-audio --check          whether all of it can be loaded

The notes are by Transkun, or by AMT-APC if it's a cover, and the beats by
beat_this. The rest is in here:
the bars, and which hand plays what.
"""

import bisect
import collections
import hashlib
import os
import struct
import sys
import threading
import time
import urllib.request

PULSES = 480
MAX_SECONDS = 20 * 60
BEATS_URL = "https://cloud.cp.jku.at/public.php/dav/files/7ik4RrBKTS273gp/final0.ckpt"
BEATS_SHA256 = "8c328b45f59d8dd3dff219253ff6a8d6482be57d0133a29140e2febbf8eb8331"
BEATS_FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "linthesia_audio_beats.ckpt")
COVER_URL = "https://github.com/310hz/amt-apc/releases/download/beta/apc.pth"
COVER_SHA256 = "78ebe9a28d65ec3849132adef6c38de599692abed0ae00191753a5032554fe7b"
# Never .pth, which Python itself reads when it starts, if it's beside packages
COVER_FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "linthesia_audio_cover.ckpt")

# Notes that had to be lengthened. Many of them are usual where other instruments play.
MAX_SHORT = 0.2
MIN_LENGTH = 0.06
# Very short notes that are much quieter than those around them weren't played
GHOST_LENGTH = 0.1
GHOST_QUIET = 0.3

Note = collections.namedtuple("Note", "start end pitch velocity")


def say(text):
    print(text, flush=True)


class Unusable(Exception):
    pass


# ---- Beats ----

def even_beats(times):
    """Without beats that are too close to another, and with those that are missing."""
    times = sorted(times)
    if len(times) < 4:
        return []
    gaps = sorted(b - a for a, b in zip(times, times[1:]))
    usual = gaps[len(gaps) // 2]
    if usual <= 0:
        return []
    beats = [times[0]]
    for t in times[1:]:
        near = beats[-8:]
        # Of the last ones, as it may slow down
        local = sorted(b - a for a, b in zip(near, near[1:]))
        step = local[len(local) // 2] if len(local) >= 3 else usual
        gap = t - beats[-1]
        if gap < 0.6 * step:
            continue
        # Only whole numbers of them were missed. Otherwise it's a pause, or slower.
        count = round(gap / step)
        if 2 <= count <= 8 and abs(gap / step - count) < 0.25:
            beats += [beats[-1] + gap * i / count for i in range(1, count)]
        beats.append(t)
    return beats


def find_meter(beats, downbeats):
    """Beats of a bar, the number of the first beat that starts one, and whether that's certain."""
    places = []
    for d in downbeats:
        i = bisect.bisect_left(beats, d)
        near = min((k for k in (i - 1, i) if 0 <= k < len(beats)), key=lambda k: abs(beats[k] - d))
        if abs(beats[near] - d) < 0.1 and (not places or near > places[-1]):
            places.append(near)
    spaces = collections.Counter(b - a for a, b in zip(places, places[1:]))
    spaces = {s: n for s, n in spaces.items() if 2 <= s <= 7}
    if not spaces:
        return 4, 0, False
    meter = max(spaces, key=lambda s: (spaces[s], -s))
    first, agree = collections.Counter(p % meter for p in places).most_common(1)[0]
    return meter, first, agree >= 0.75 * len(places)


class Grid:
    """Where times are in the song, in pulses."""

    def __init__(self, beats, first_note, meter, first_bar):
        self.beats = list(beats)
        step = self.beats[1] - self.beats[0]
        # Beats before the first one found, for the notes there, and all of the first bar
        while self.beats[0] > first_note + 0.001:
            self.beats.insert(0, self.beats[0] - step)
            first_bar += 1
        # Those before the first note aren't needed
        while len(self.beats) > 2 and self.beats[1] <= first_note + 0.03:
            self.beats.pop(0)
            first_bar -= 1
        while first_bar % meter:
            self.beats.insert(0, self.beats[0] - step)
            first_bar += 1
        self.last = self.beats[-1] - self.beats[-2]

    def pulse(self, t):
        i = bisect.bisect_right(self.beats, t) - 1
        if i < 0:
            return 0
        if i >= len(self.beats) - 1:
            return round(PULSES * (len(self.beats) - 1 + (t - self.beats[-1]) / self.last))
        a, b = self.beats[i], self.beats[i + 1]
        return round(PULSES * (i + (t - a) / (b - a)))

    def tempos(self):
        """Pulse and microseconds of a beat"""
        result = []
        for i, (a, b) in enumerate(zip(self.beats, self.beats[1:])):
            tempo = min(max(round((b - a) * 1e6), 1), 0xFFFFFF)
            if not result or tempo != result[-1][1]:
                result.append((i * PULSES, tempo))
        return result


# ---- Hands ----

def held_before(notes, order, t):
    """Keys still down at a time, that were struck before it"""
    held = []
    for j in order:
        if notes[j].start >= t - 0.04:
            break
        if notes[j].end > t + 0.05:
            held.append(notes[j].pitch)
    return held


def split_hands(notes):
    """Which notes the left hand plays: below a split that moves as the hands do.
    A hand reaches as far as the keys it holds down too, not only those it strikes."""
    order = sorted(range(len(notes)), key=lambda i: notes[i].start)
    chords = []
    for i in order:
        if chords and notes[i].start - notes[chords[-1][0]].start < 0.04:
            chords[-1].append(i)
        else:
            chords.append([i])

    places = range(43, 80)
    costs = [abs(p - 60) * 0.05 for p in places]
    came = []
    for c in chords:
        pitches = sorted(notes[i].pitch for i in c)
        held = held_before(notes, order, notes[c[0]].start)
        # The way here. It may move by any distance, but that has a price.
        n = len(costs)
        best, origin = costs[:], list(range(n))
        for k in range(1, n):
            if best[k - 1] + 0.35 < best[k]:
                best[k], origin[k] = best[k - 1] + 0.35, origin[k - 1]
        for k in range(n - 2, -1, -1):
            if best[k + 1] + 0.35 < best[k]:
                best[k], origin[k] = best[k + 1] + 0.35, origin[k + 1]
        came.append(origin)

        costs = []
        for k, p in enumerate(places):
            cost = best[k] + 0.02 * abs(p - 60)
            for below in (True, False):
                hand = [x for x in pitches if (x < p) == below]
                if not hand:
                    continue
                down = sorted(hand + [x for x in held if (x < p) == below])
                # Farther than a hand reaches, or more than five keys. Holding one key while
                # striking another far from it is possible, but the other hand may be free.
                cost += max(0, hand[-1] - hand[0] - 12) * 0.8 + max(0, len(hand) - 5) * 4
                cost += max(0, down[-1] - down[0] - 12) * 0.5 + max(0, len(down) - 5) * 2
                cost += max(0, down[-1] - down[0] - 7) * 0.3
            # Close beside the split, it may as well be the other hand's
            for x in pitches:
                cost += max(0, 3 - abs(x - p + 0.5)) * 0.1
            costs.append(cost)

    left = [False] * len(notes)
    k = min(range(len(costs)), key=lambda k: costs[k])
    for c, origin in zip(reversed(chords), reversed(came)):
        for i in c:
            left[i] = notes[i].pitch < places[k]
        k = origin[k]
    broken_chords(notes, left)
    return left


def figures(notes):
    """Broken chords: runs of single notes within an octave that keep coming back to the same keys.
    Lists of indices, in order."""
    order = sorted(range(len(notes)), key=lambda i: notes[i].start)
    # Only notes struck by themselves
    alone = [i for x, i in enumerate(order)
             if (x == 0 or notes[i].start - notes[order[x - 1]].start >= 0.04)
             and (x + 1 == len(order) or notes[order[x + 1]].start - notes[i].start >= 0.04)]
    found, run = [], []
    for i in alone:
        if run and notes[i].start - notes[run[-1]].start > 2.0:
            found.append(run)
            run = []
        run.append(i)
        recent = run[-6:]
        if max(notes[j].pitch for j in recent) - min(notes[j].pitch for j in recent) > 12:
            found.append(run[:-1])
            run = [i]
    found.append(run)

    result = []
    for run in found:
        if len(run) < 6:
            continue
        keys = collections.Counter(notes[i].pitch for i in run)
        # Mostly the same few keys, again and again
        common = sum(n for _, n in keys.most_common(4))
        if len(keys) <= 6 and common >= 0.8 * len(run):
            result.append(run)
    return result


def broken_chords(notes, left):
    """A broken chord under something else is the left hand's, also where it plays alone"""
    order = sorted(range(len(notes)), key=lambda i: notes[i].start)
    starts = [notes[i].start for i in order]
    for run in figures(notes):
        mine = set(run)
        low, high = min(notes[i].pitch for i in run), max(notes[i].pitch for i in run)

        def others(t0, t1):
            k = bisect.bisect_left(starts, t0 - 8)
            return [order[x] for x in range(k, len(order)) if starts[x] < t1 and order[x] not in mine
                    and notes[order[x]].end > t0]

        under = any(notes[j].pitch > high for i in run for j in others(notes[i].start, notes[i].end))
        if not under:
            continue
        # Unless the hands would cross, or the left one reach too far
        fits = True
        for i in run:
            for j in others(notes[i].start, notes[i].end):
                if left[j] and (abs(notes[j].pitch - notes[i].pitch) > 12 or notes[j].pitch > notes[i].pitch + 12):
                    fits = False
                if not left[j] and notes[j].pitch < notes[i].pitch:
                    fits = False
        if fits:
            for i in run:
                left[i] = True


# ---- Notes ----

def drop_ghosts(notes):
    """Without very short notes that weren't played: much quieter than those around them
    (a string that rang along), or a key heard again while it still sounds. Never one of a
    run of quick notes, such as a fast melody or a flourish."""
    notes = sorted(notes)
    starts = [n.start for n in notes]
    kept = []
    for i, n in enumerate(notes):
        if n.end - n.start >= GHOST_LENGTH:
            kept.append(n)
            continue
        lo, hi = bisect.bisect_left(starts, n.start - 0.5), bisect.bisect_right(starts, n.start + 0.5)
        near = [notes[k] for k in range(lo, hi) if k != i]
        loudest = max((m.velocity for m in near), default=0)
        quiet = n.velocity < GHOST_QUIET * loudest
        again = any(m.pitch == n.pitch and m.start < n.start - 0.01 and m.end > n.start + 0.01
                    for m in notes[max(0, lo - 50):i])
        # Quick notes beside it that are about as loud
        run = any(abs(m.pitch - n.pitch) <= 7 and m.pitch != n.pitch and m.end - m.start < 0.2 and
                  0 < abs(m.start - n.start) <= 0.35 and 0.5 * m.velocity <= n.velocity for m in near)
        if (quiet or again) and not run:
            continue
        kept.append(n)
    return kept


def tidy(notes):
    """Each key sounds once at a time, and long enough to be seen."""
    result = []
    keys = collections.defaultdict(list)
    for n in sorted(notes):
        keys[n.pitch].append(n)
    for same in keys.values():
        kept = []
        for n in same:
            if kept and n.start - kept[-1].start < 0.03:
                old = kept[-1]
                kept[-1] = old._replace(end=max(old.end, n.end), velocity=max(old.velocity, n.velocity))
            else:
                kept.append(n)
        for n, after in zip(kept, kept[1:] + [None]):
            end = max(n.end, n.start + MIN_LENGTH)
            result.append(n._replace(end=min(end, after.start) if after else end))
    return sorted(result)


# ---- The file ----

def number(n):
    out = [n & 0x7F]
    while n > 0x7F:
        n >>= 7
        out.insert(0, n & 0x7F | 0x80)
    return bytes(out)


def track(events):
    """Of pulse, order at the same one, and bytes"""
    data, at = b"", 0
    for pulse, _, event in sorted(events):
        data += number(pulse - at) + event
        at = pulse
    data += b"\x00\xff\x2f\x00"
    return b"MTrk" + struct.pack(">I", len(data)) + data


def make_midi(notes, pedals, grid, meter):
    first = [(0, 0, bytes([0xFF, 0x58, 4, meter, 2, 24, 8]))]
    for pulse, tempo in grid.tempos():
        first.append((pulse, 1, b"\xff\x51\x03" + tempo.to_bytes(3, "big")))

    left = split_hands(notes)
    tracks = [track(first)]
    for channel, name, hand in ((0, b"Right Hand", False), (1, b"Left Hand", True)):
        mine = [n for n, is_left in zip(notes, left) if is_left == hand]
        if not mine:
            continue
        events = [(0, 0, b"\xff\x03" + number(len(name)) + name), (0, 1, bytes([0xC0 | channel, 0]))]
        for n in mine:
            start = grid.pulse(n.start)
            events.append((start, 4, bytes([0x90 | channel, n.pitch, min(max(n.velocity, 1), 127)])))
            events.append((max(grid.pulse(n.end), start + 1), 2, bytes([0x80 | channel, n.pitch, 0])))
        # Both, as either hand can be the player's
        for start, end in pedals:
            events.append((grid.pulse(start), 3, bytes([0xB0 | channel, 64, 127])))
            events.append((max(grid.pulse(end), grid.pulse(start) + 1), 2, bytes([0xB0 | channel, 64, 0])))
        tracks.append(track(events))
    return b"MThd" + struct.pack(">IHHH", 6, 1, len(tracks), PULSES) + b"".join(tracks)


def build(notes, pedals, beats, downbeats):
    """The file, and what may be wrong with it"""
    short = sum(n.end - n.start < MIN_LENGTH for n in notes)
    notes = tidy(drop_ghosts(notes))
    if not notes:
        raise Unusable("no notes")
    checks = []
    if len(notes) >= 20 and short > MAX_SHORT * len(notes):
        checks.append("many notes are very short, maybe it isn't only a piano")

    even = even_beats(beats)
    meter, first_bar, certain = 4, 0, False
    if len(even) >= 8:
        meter, first_bar, certain = find_meter(even, downbeats)
        if not certain:
            checks.append("the bars may be wrong")
    else:
        even = [notes[0].start + 0.5 * i for i in range(2)]
        checks.append("no beat was found, so the bars are wrong")
    grid = Grid(even, notes[0].start, meter, first_bar)
    return make_midi(notes, [p for p in pedals if p[1] > notes[0].start], grid, meter), checks


# ---- Models ----

def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for part in iter(lambda: f.read(1 << 20), b""):
            h.update(part)
    return h.hexdigest()


def has_model(path, digest):
    return os.path.exists(path) and sha256(path) == digest


def has_beats():
    return has_model(BEATS_FILE, BEATS_SHA256)


def download(url, path, digest):
    if has_model(path, digest):
        return
    part = path + ".part"
    try:
        with urllib.request.urlopen(url, timeout=60) as source, open(part, "wb") as out:
            for data in iter(lambda: source.read(1 << 20), b""):
                out.write(data)
        if sha256(part) != digest:
            raise Unusable("a model isn't the one that was tested")
        os.replace(part, path)
    finally:
        if os.path.exists(part):
            os.remove(part)


def init():
    download(BEATS_URL, BEATS_FILE, BEATS_SHA256)
    download(COVER_URL, COVER_FILE, COVER_SHA256)


def load_cover():
    if not has_model(COVER_FILE, COVER_SHA256):
        raise Unusable("the model for covers is missing, run make audio again")
    import linthesia_cover
    return linthesia_cover


def load_transkun():
    import moduleconf
    import torch
    import transkun

    folder = os.path.join(os.path.dirname(transkun.__file__), "pretrained")
    conf = moduleconf.parseFromFile(os.path.join(folder, "2.0.conf"))["Model"]
    model = conf.module.TransKun(conf=conf.config)
    saved = torch.load(os.path.join(folder, "2.0.pt"), map_location="cpu", weights_only=True)
    model.load_state_dict(saved["best_state_dict"] if "best_state_dict" in saved else saved["state_dict"], strict=False)
    return model.eval()


def load_beats():
    if not has_beats():
        raise Unusable("the model of the beats is missing")
    from beat_this.inference import Audio2Beats
    return Audio2Beats(checkpoint_path=BEATS_FILE, device="cpu")


def read_notes(audio, rate, percent):
    import math

    import soxr
    import torch

    model = load_transkun()
    if rate != model.fs:
        audio = soxr.resample(audio, rate, model.fs)
    # It's used to both sides
    audio = audio[:, :2] if audio.shape[1] >= 2 else audio.repeat(2, axis=1)

    # It has no progress of its own, but goes through this piece by piece
    hop = math.ceil(model.segmentHopSizeInSecond * model.fs / model.hopSize) * model.hopSize
    padding = 2 * math.ceil((model.segmentSizeInSecond - model.segmentHopSizeInSecond) * model.fs)
    total = math.ceil((len(audio) + padding) / hop)
    original, done = model.transcribeFrames, 0

    def counted(*args, **kwargs):
        nonlocal done
        result = original(*args, **kwargs)
        done += 1
        say("progress %d" % percent(done / total))
        return result

    model.transcribeFrames = counted
    with torch.inference_mode():
        found = model.transcribe(torch.from_numpy(audio.copy()), discardSecondHalf=False)
    notes = [Note(float(n.start), float(n.end), int(n.pitch), int(n.velocity)) for n in found if n.pitch > 0]
    pedals = sorted((float(n.start), float(n.end)) for n in found if n.pitch == -64)
    return notes, pedals


def follow_parent():
    """Ends with the game, which is who started it."""
    parent = os.getppid()

    def watch():
        while os.getppid() == parent:
            time.sleep(1)
        os._exit(1)

    threading.Thread(target=watch, daemon=True).start()


def transcribe(source, out, cover=False):
    import numpy as np
    import soundfile
    import torch

    # One is left for the game
    torch.set_num_threads(max(1, (os.cpu_count() or 2) - 1))
    with soundfile.SoundFile(source) as f:
        if f.frames > MAX_SECONDS * f.samplerate:
            raise Unusable("longer than %d minutes" % (MAX_SECONDS // 60))
        rate = f.samplerate
        audio = f.read((MAX_SECONDS + 1) * rate, dtype="float32", always_2d=True)
    if len(audio) < rate or float(np.abs(audio).max()) < 1e-4:
        raise Unusable("too short, or silent")

    maker = load_cover() if cover else None
    say("progress 1")
    beats, downbeats = [], []
    try:
        beats, downbeats = load_beats()(audio, rate)
    except Exception as e:
        # The notes are still worth it
        print("beats: %s" % e, file=sys.stderr)
    say("progress 10")
    if cover:
        found = maker.make_cover(audio, rate, COVER_FILE, lambda part: say("progress %d" % (10 + 89 * part)))
        notes, pedals = [Note(*n) for n in found], []
    else:
        notes, pedals = read_notes(audio, rate, lambda part: 10 + 89 * part)
    data, checks = build(notes, pedals, [float(b) for b in beats], [float(d) for d in downbeats])
    with open(out, "wb") as f:
        f.write(data)
    for c in checks:
        say("check " + c)
    say("progress 100")


def load_audio(source):
    import numpy as np
    import soundfile

    with soundfile.SoundFile(source) as f:
        if f.frames > MAX_SECONDS * f.samplerate:
            raise Unusable("longer than %d minutes" % (MAX_SECONDS // 60))
        rate = f.samplerate
        audio = f.read((MAX_SECONDS + 1) * rate, dtype="float32", always_2d=True)
    if len(audio) < rate or float(np.abs(audio).max()) < 1e-4:
        raise Unusable("too short, or silent")
    return audio, rate


def follow_recording(song, source, out):
    """The song with the timing and loudness of the recording, and corrected notes"""
    import torch

    import linthesia_follow

    with open(song, "rb") as f:
        data = f.read()
    try:
        written = linthesia_follow.Song(data)
    except (linthesia_follow.Unfit, IndexError, struct.error) as e:
        raise Unusable("the song can't be read: %s" % e)
    torch.set_num_threads(max(1, (os.cpu_count() or 2) - 1))
    audio, rate = load_audio(source)
    say("progress 1")
    notes, _ = read_notes(audio, rate, lambda part: 1 + 97 * part)
    heard = [linthesia_follow.Heard(n.start, n.end, n.pitch, n.velocity) for n in tidy(notes)]
    try:
        result, checks = linthesia_follow.follow(written, heard)
    except linthesia_follow.Unfit as e:
        raise Unusable(str(e))
    with open(out, "wb") as f:
        f.write(result)
    for c in checks:
        say("check " + c)
    say("progress 100")


def main():
    args = sys.argv[1:]
    try:
        if args == ["--init"]:
            init()
        elif args == ["--check"]:
            load_transkun()
            load_beats()
            load_cover().Cover().load(COVER_FILE)
        elif len(args) == 3 and args[0] == "--cover" and not args[1].startswith("-"):
            follow_parent()
            transcribe(args[1], args[2], cover=True)
        elif len(args) == 4 and args[0] == "--follow" and not args[1].startswith("-") and not args[2].startswith("-"):
            follow_parent()
            follow_recording(args[1], args[2], args[3])
        elif len(args) == 2 and not args[0].startswith("-"):
            follow_parent()
            transcribe(args[0], args[1])
        else:
            print(__doc__)
            return 2
    except Exception as e:
        print("%s: %s" % (type(e).__name__, e), file=sys.stderr)
        # In one line, for who started it
        text = " ".join(str(e).split())[:200]
        say("failed %s" % (text if isinstance(e, Unusable) else "%s: %s" % (type(e).__name__, text)))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
