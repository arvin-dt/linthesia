#!/usr/bin/env python3
# Checks that the optional programs still do what the game needs, with a page
# whose notes are known. Called by extras.sh.
#   check.py MUSESCORE [HOMR]

import json
import os
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

here = os.path.dirname(os.path.abspath(__file__))
failed = False


def tell(ok, what, details=()):
    global failed
    failed = failed or not ok
    print(("  ok    " if ok else "  FAIL  ") + what, flush=True)
    for d in details:
        print("          " + d)


def run(command, timeout):
    try:
        return subprocess.run(command, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                              stderr=subprocess.DEVNULL, timeout=timeout).returncode == 0
    except (OSError, subprocess.TimeoutExpired):
        return False


def score_notes(path):
    """What a MusicXML file plays in each hand: (beat, pitch). Tied notes are one."""
    hands = {"1": set(), "2": set()}
    divisions, bar, bars = 1, 0.0, 0
    meter = 4.0
    for measure in ET.parse(path).getroot().iter("measure"):
        bars += 1
        position = start = 0.0
        for e in measure:
            if e.tag == "attributes":
                divisions = int(e.findtext("divisions") or divisions)
                if e.find("time") is not None:
                    meter = int(e.findtext("time/beats")) * 4 / int(e.findtext("time/beat-type"))
            length = int(e.findtext("duration") or 0) / divisions
            if e.tag == "backup":
                position -= length
            elif e.tag == "forward":
                position += length
            elif e.tag == "note":
                if e.find("chord") is None:
                    start = position
                    position += length
                ties = [t.get("type") for t in e.findall("tie")]
                pitch = e.find("pitch")
                if pitch is not None and "stop" not in ties:
                    number = "C D EF G A B".index(pitch.findtext("step")) + int(pitch.findtext("alter") or 0)
                    hands[e.findtext("staff") or "1"].add(
                        (round(bar + start, 3), 12 * (int(pitch.findtext("octave")) + 1) + number))
        bar += meter
    return [hands["1"], hands["2"]], bars


def midi_notes(path):
    """The same of a MIDI file, for each track that has notes"""
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"MThd":
        raise ValueError("not a MIDI file")
    per_beat = int.from_bytes(data[12:14], "big")
    tracks, at = [], 14
    while at + 8 <= len(data):
        size = int.from_bytes(data[at + 4:at + 8], "big")
        track, at = data[at + 8:at + 8 + size], at + 8 + size
        notes, i, time, status = set(), 0, 0, 0

        def number(i):
            value = 0
            while True:
                value = value << 7 | track[i] & 127
                i += 1
                if track[i - 1] < 128:
                    return value, i

        while i < len(track):
            delta, i = number(i)
            time += delta
            if track[i] >= 128:
                status, i = track[i], i + 1
            if status == 0xFF:
                length, i = number(i + 1)
                i += length
            elif status in (0xF0, 0xF7):
                length, i = number(i)
                i += length
            else:
                if status >> 4 == 9 and track[i + 1] > 0:
                    notes.add((round(time / per_beat, 3), track[i]))
                i += 1 if status >> 4 in (12, 13) else 2
        if notes:
            tracks.append(notes)
    return tracks


def compare(expected, found):
    names = ["right hand", "left hand"]
    if len(found) != 2:
        return ["%d tracks with notes instead of 2" % len(found)]
    problems = []
    for name, a, b in zip(names, expected, found):
        if a != b:
            problems.append("%s: %d of %d notes right, %d missing, %d too many" %
                            (name, len(a & b), len(a), len(a - b), len(b - a)))
            wrong = sorted(a ^ b)[:3]
            problems.append("first differences at beat " + ", ".join("%g" % (t + 1) for t, _ in wrong))
    return problems


def check_notes(what, path, read, expected):
    try:
        problems = compare(expected, read(path))
    except (OSError, ValueError, IndexError, KeyError, TypeError, ET.ParseError) as e:
        problems = ["it can't be read: %s" % e]
    tell(not problems, what, problems)
    return not problems


def main():
    musescore = sys.argv[1]
    homr = sys.argv[2] if len(sys.argv) > 2 else ""
    page = os.path.join(here, "page.musicxml")
    expected, bars = score_notes(page)

    # Programs installed as snaps only see folders of the user that aren't hidden
    work = tempfile.mkdtemp(prefix="linthesia-check.", dir=os.path.expanduser("~"))
    inside = lambda name: os.path.join(work, name)
    try:
        print("MuseScore: " + musescore)
        shutil.copy(page, inside("page.musicxml"))
        ok = run([musescore, "-o", inside("page.mid"), inside("page.musicxml")], 120)
        tell(ok, "reads a score and writes a song")
        songs = ok and check_notes("with all of its notes, in both hands", inside("page.mid"), midi_notes, expected)

        # As for the page beside a song, and F7
        if songs:
            run([musescore, "-o", inside("sheet.pdf"), inside("page.mid")], 120)
            try:
                with open(inside("sheet.pdf"), "rb") as f:
                    tell(f.read(4) == b"%PDF", "writes sheet music as a PDF")
            except OSError:
                tell(False, "writes sheet music as a PDF")

            with open(inside("job.json"), "w") as f:
                json.dump([{"in": inside("page.mid"), "out": [inside("sheet.mpos"), inside("sheet.png")]}], f)
            run([musescore, "-r", "150", "-j", inside("job.json")], 120)
            try:
                measures = len(list(ET.parse(inside("sheet.mpos")).getroot().iter("element")))
            except (OSError, ET.ParseError):
                measures = 0
            picture = os.path.exists(inside("sheet-1.png"))
            tell(measures == bars and picture, "writes the pictures and measures for playing along",
                 [] if measures == bars and picture else ["%d of %d measures, %s" % (
                     measures, bars, "with pictures" if picture else "without pictures")])

        if homr:
            print("homr: " + homr + " (takes a while)", flush=True)
            shutil.copy(os.path.join(here, "page.png"), inside("photo.png"))
            ok = run(["nice", "-n", "15", homr, inside("photo.png")], 600) and os.path.exists(inside("photo.musicxml"))
            tell(ok, "reads a page")
            read = ok and check_notes("with all of its notes, in both hands", inside("photo.musicxml"),
                                      lambda p: score_notes(p)[0], expected)
            if read and songs:
                ok = run([musescore, "-o", inside("photo.mid"), inside("photo.musicxml")], 120)
                check_notes("which MuseScore makes the right song of", inside("photo.mid"), midi_notes, expected)
    finally:
        shutil.rmtree(work)

    print("Something isn't as it should be. See above." if failed else "All as it should be.")
    return 1 if failed else 0


sys.exit(main())
