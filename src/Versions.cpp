// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Versions.h"
#include "Playability.h"
#include "StringUtil.h"

#include <glib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <sstream>
#include <vector>

#include "libmidi/Midi.h"
#include "libmidi/MidiEvent.h"
#include "libmidi/MidiUtil.h"

using namespace std;

namespace Versions {

  const static int PulsesPerBeat = 480;
  const static double LongestNote = 4;  // beats

  // Times are in beats
  struct Key {
    double start, end;
    int pitch, velocity;
    bool left;
  };

  // How coarse it is: the right hand and the left one, in beats
  struct Grid { double right, left; };
  const static Grid Grids[] = { { 0.5, 1 }, { 1, 2 }, { 1, 4 } };

  static vector<Key> Keys(const Midi &midi, bool *told = 0) {
    const double ppq = midi.PulsesPerBeat();
    const vector<bool> piano = Playability::PianoTracks(midi);

    bool known[2] = { false, false };
    for (size_t i = 0; i < midi.Tracks().size(); ++i)
      if (piano[i] && midi.Tracks()[i].Hand() != HandUnknown)
        known[midi.Tracks()[i].Hand() == HandLeft] = true;
    const bool hands = known[0] && known[1];
    if (told)
      *told = hands;

    vector<Key> keys;
    for (size_t i = 0; i < midi.Tracks().size(); ++i) {
      if (!piano[i])
        continue;
      const bool left = midi.Tracks()[i].Hand() == HandLeft;
      for (const Note &n : midi.Tracks()[i].Notes())
        keys.push_back({ n.start / ppq, n.end / ppq, static_cast<int>(n.note_id), n.velocity, left });
    }
    sort(keys.begin(), keys.end(), [](const Key &a, const Key &b) {
      return a.start != b.start ? a.start < b.start : a.pitch < b.pitch;
    });

    // The game guesses them in the same way
    if (!hands && !keys.empty()) {
      vector<Playability::Key> played;
      for (const Key &k : keys)
        played.push_back({ midi.TimeOfBeat(k.start) / 1e6, k.pitch });
      const vector<bool> left = Playability::LeftHand(played);
      for (size_t i = 0; i < keys.size(); ++i)
        keys[i].left = left[i];
    }
    return keys;
  }

  // Ends at the next one, or a bit later than it did, but within the longest
  static void Lengthen(vector<Key> &line, const vector<double> &ends, double grid) {
    for (size_t i = 0; i < line.size(); ++i) {
      double end = max(line[i].start + grid, ceil(ends[i] / grid - 0.25) * grid);
      end = min(end, line[i].start + LongestNote);
      if (i + 1 < line.size())
        end = min(end, line[i + 1].start);
      line[i].end = end;
    }
  }

  // The top of what the right hand plays, at most one key in each step
  static vector<Key> Melody(const vector<Key> &keys, double grid) {
    map<long, Key> best;
    map<long, double> ends;
    for (const Key &k : keys) {
      if (k.left)
        continue;
      const long slot = lround(k.start / grid);
      // Grace notes and other quick ones are kept only where there's nothing else
      const auto weight = [&](const Key &x) { return x.pitch - (x.end - x.start < 0.3 * grid ? 24 : 0); };
      const auto found = best.find(slot);
      if (found == best.end() || weight(k) > weight(found->second) ||
          (weight(k) == weight(found->second) && k.velocity > found->second.velocity)) {
        best[slot] = k;
        ends[slot] = k.end;
      }
    }

    vector<Key> line;
    vector<double> line_ends;
    for (const auto &b : best) {
      Key k = b.second;
      k.start = b.first * grid;
      line.push_back(k);
      line_ends.push_back(max(ends[b.first], k.start));
    }
    Lengthen(line, line_ends, grid);
    return line;
  }

  // The melody that sounds at a time, or 128
  static int MelodyAt(const vector<Key> &melody, double time) {
    auto after = upper_bound(melody.begin(), melody.end(), time, [](double t, const Key &k) { return t < k.start; });
    if (after == melody.begin())
      return after == melody.end() ? 128 : after->pitch;
    --after;
    return after->end > time ? after->pitch : (after + 1 != melody.end() ? (after + 1)->pitch : after->pitch);
  }

  // The lowest of what the left hand plays, once in each step, held while it stays
  static vector<Key> Bass(const vector<Key> &keys, const vector<Key> &melody, double grid) {
    map<long, Key> lowest;
    map<long, double> ends;
    for (const Key &k : keys) {
      if (!k.left)
        continue;
      // A little early is still on the beat
      const long slot = static_cast<long>(floor(k.start / grid + 0.25));
      const auto found = lowest.find(slot);
      if (found == lowest.end() || k.pitch < found->second.pitch) {
        lowest[slot] = k;
        ends[slot] = k.end;
      }
    }

    vector<Key> line;
    vector<double> line_ends;
    for (const auto &l : lowest) {
      Key k = l.second;
      k.start = l.first * grid;
      // Where a hand stays, and under the other one
      while (k.pitch > 59)
        k.pitch -= 12;
      while (k.pitch < 28)
        k.pitch += 12;
      while (k.pitch >= MelodyAt(melody, k.start) - 2 && k.pitch - 12 >= 21)
        k.pitch -= 12;
      line.push_back(k);
      line_ends.push_back(max(l.second.end, k.start));
    }
    Lengthen(line, line_ends, grid);

    // The same key again is held instead
    vector<Key> held;
    for (const Key &k : line) {
      if (!held.empty() && held.back().pitch == k.pitch && held.back().end >= k.start - 1e-9 &&
          k.end - held.back().start <= LongestNote)
        held.back().end = k.end;
      else
        held.push_back(k);
    }
    return held;
  }

  static Playability::Grade GradeOf(const Midi &midi, const vector<Key> &right, const vector<Key> &left) {
    vector<vector<Playability::Key> > hands(2);
    for (const Key &k : right)
      hands[0].push_back({ midi.TimeOfBeat(k.start) / 1e6, k.pitch });
    for (const Key &k : left)
      hands[1].push_back({ midi.TimeOfBeat(k.start) / 1e6, k.pitch });
    return Playability::Find(hands);
  }

  // ---- Writing ----

  static void Number(string &out, unsigned long value, int bytes) {
    while (bytes-- > 0)
      out += static_cast<char>((value >> (8 * bytes)) & 0xFF);
  }

  static void Delta(string &out, unsigned long value) {
    string bytes(1, static_cast<char>(value & 0x7F));
    while (value >>= 7)
      bytes.insert(bytes.begin(), static_cast<char>((value & 0x7F) | 0x80));
    out += bytes;
  }

  struct Event {
    unsigned long pulse;
    int order;     // at the same pulse: tempo and such first, then the ends of notes
    string bytes;  // without the time
  };

  static string Track(vector<Event> events) {
    stable_sort(events.begin(), events.end(), [](const Event &a, const Event &b) {
      return a.pulse != b.pulse ? a.pulse < b.pulse : a.order < b.order;
    });
    string out;
    unsigned long last = 0;
    for (const Event &e : events) {
      Delta(out, e.pulse - last);
      last = e.pulse;
      out += e.bytes;
    }
    return out + string("\x00\xFF\x2F\x00", 4);
  }

  static string Meta(int type, const string &data) {
    string out = string("\xFF", 1) + static_cast<char>(type);
    Delta(out, data.size());
    return out + data;
  }

  static unsigned long Pulse(double beat) {
    return static_cast<unsigned long>(llround(max(0.0, beat) * PulsesPerBeat));
  }

  static vector<Event> Notes(const vector<Key> &keys, const string &name) {
    vector<Event> events;
    events.push_back({ 0, 0, Meta(MidiMetaEvent_TrackName, name) });
    events.push_back({ 0, 0, string("\xC0\x00", 2) });
    for (const Key &k : keys) {
      const unsigned long on = Pulse(k.start), off = max(on + 1, Pulse(k.end));
      const int velocity = max(40, min(100, k.velocity));
      events.push_back({ on, 2, string("\x90", 1) + static_cast<char>(k.pitch) + static_cast<char>(velocity) });
      events.push_back({ off, 1, string("\x80", 1) + static_cast<char>(k.pitch) + string(1, '\0') });
    }
    return events;
  }

  // Tempo, time and key signatures, as they were
  static vector<Event> Conductor(const Midi &midi) {
    const double scale = static_cast<double>(PulsesPerBeat) / midi.PulsesPerBeat();
    set<pair<unsigned long, string> > seen;
    vector<Event> events;
    for (const MidiTrack &t : midi.Tracks())
      for (size_t i = 0; i < t.Events().size(); ++i) {
        const MidiEvent &ev = t.Events()[i];
        if (ev.Type() != MidiEventType_Meta)
          continue;
        string bytes;
        if (ev.MetaType() == MidiMetaEvent_TempoChange) {
          string tempo;
          Number(tempo, ev.GetTempoInUsPerQn(), 3);
          bytes = Meta(MidiMetaEvent_TempoChange, tempo);
        }
        else if (ev.MetaType() == MidiMetaEvent_TimeSignature || ev.MetaType() == MidiMetaEvent_KeySignature)
          bytes = Meta(ev.MetaType(), ev.Data());
        else
          continue;
        const unsigned long pulse = static_cast<unsigned long>(llround(t.EventPulses()[i] * scale));
        if (seen.insert(make_pair(pulse, bytes)).second)
          events.push_back({ pulse, 0, bytes });
      }
    return events;
  }

  static string File(const Midi &midi, const vector<Key> &right, const vector<Key> &left) {
    vector<string> tracks = { Track(Conductor(midi)), Track(Notes(right, "Right Hand")) };
    if (!left.empty())
      tracks.push_back(Track(Notes(left, "Left Hand")));

    string file = "MThd";
    Number(file, 6, 4);
    Number(file, 1, 2);
    Number(file, tracks.size(), 2);
    Number(file, PulsesPerBeat, 2);
    for (const string &track : tracks) {
      file += "MTrk";
      Number(file, track.size(), 4);
      file += track;
    }
    return file;
  }

  // ---- Fuller ----

  // Whether one key at a time is played, almost everywhere
  static bool OneLine(const vector<Key> &keys) {
    size_t together = 0;
    for (size_t i = 1; i < keys.size(); ++i)
      together += keys[i].start - keys[i - 1].start < 0.02;
    return !keys.empty() && together * 7 < keys.size();
  }

  // The chord of a beat: its root, and whether it's minor. No root if nothing plays.
  struct Chord { int root = -1; bool minor = false; };

  static vector<Chord> Harmony(const vector<Key> &keys) {
    double last = 0;
    for (const Key &k : keys)
      last = max(last, k.end);
    const int beats = static_cast<int>(ceil(last)) + 1;
    vector<array<double, 12> > weight(beats);
    for (auto &w : weight)
      w.fill(0);
    vector<int> lowest(beats, 128);
    for (const Key &k : keys)
      for (int b = max(0, static_cast<int>(floor(k.start))); b < beats && b < k.end; ++b) {
        const double overlap = min(k.end, b + 1.0) - max(k.start, static_cast<double>(b));
        if (overlap <= 0)
          continue;
        weight[b][k.pitch % 12] += overlap;
        lowest[b] = min(lowest[b], k.pitch);
      }

    vector<Chord> chords(beats);
    for (int b = 0; b < beats; ++b) {
      double total = 0;
      for (double w : weight[b])
        total += w;
      if (total < 0.2) {
        if (b > 0)
          chords[b] = chords[b - 1];
        continue;
      }
      double best = -1e9;
      for (int root = 0; root < 12; ++root)
        for (bool minor : { false, true }) {
          const double in = weight[b][root] + weight[b][(root + (minor ? 3 : 4)) % 12] + weight[b][(root + 7) % 12];
          // The bass is mostly the root
          const double score = in - 0.5 * (total - in) + (lowest[b] < 128 && lowest[b] % 12 == root ? 0.3 * total : 0);
          if (score > best) {
            best = score;
            chords[b] = { root, minor };
          }
        }
    }
    return chords;
  }

  static const Chord &ChordAt(const vector<Chord> &chords, double time) {
    return chords[min(chords.size() - 1, static_cast<size_t>(max(0.0, floor(time + 0.01))))];
  }

  static bool InChord(const Chord &c, int pitch) {
    if (c.root < 0)
      return false;
    const int step = (pitch - c.root + 120) % 12;
    return step == 0 || step == 7 || step == (c.minor ? 3 : 4);
  }

  // What sounds at a time, of keys sorted by when they begin
  struct Sounding {
    const vector<Key> &keys;
    double longest;

    bool Has(int pitch, double from, double to) const {
      for (auto k = lower_bound(keys.begin(), keys.end(), from - longest, [](const Key &a, double t) { return a.start < t; });
           k != keys.end() && k->start < to; ++k)
        if (k->pitch == pitch && k->end > from && k->start < to)
          return true;
      return false;
    }

    // The highest of the left hand, or the lowest of the right one
    int Edge(bool left, double time, int otherwise) const {
      int edge = otherwise;
      for (auto k = lower_bound(keys.begin(), keys.end(), time - longest, [](const Key &a, double t) { return a.start < t; });
           k != keys.end() && k->start <= time + 0.01; ++k)
        if (k->left == left && k->end > time + 0.01)
          edge = left ? max(edge, k->pitch) : min(edge, k->pitch);
      return edge;
    }
  };

  // Notes that begin together, of one hand
  static vector<vector<size_t> > Together(const vector<Key> &keys, bool left) {
    vector<vector<size_t> > groups;
    for (size_t i = 0; i < keys.size(); ++i) {
      if (keys[i].left != left)
        continue;
      if (!groups.empty() && keys[i].start - keys[groups.back()[0]].start < 0.02)
        groups.back().push_back(i);
      else
        groups.push_back(vector<size_t>(1, i));
    }
    return groups;
  }

  // 1: a chord note under the melody on the beats, and the fifth above the bass.
  // 2: two under the melody wherever it's held, and the octave above the bass too.
  // 3: also long bass notes broken into eighths.
  static vector<Key> Fill(const vector<Key> &keys, const vector<Chord> &chords, int level) {
    double longest = 0;
    for (const Key &k : keys)
      longest = max(longest, k.end - k.start);
    const Sounding was = { keys, longest };
    vector<Key> added;
    const auto free = [&](int pitch, double from, double to) {
      if (pitch < 21 || pitch > 108 || was.Has(pitch, from, to))
        return false;
      for (const Key &a : added)
        if (a.pitch == pitch && a.end > from && a.start < to)
          return false;
      return true;
    };
    const auto add = [&](const Key &like, int pitch, double start, double end, double loud) {
      Key k = like;
      k.pitch = pitch;
      k.start = start;
      k.end = end;
      k.velocity = max(30, static_cast<int>(like.velocity * loud));
      added.push_back(k);
    };

    // Under the melody, above what the other hand plays
    const auto under = [&](const vector<size_t> &group, bool left) {
      const Key *top = &keys[group[0]];
      for (size_t i : group)
        if (keys[i].pitch > top->pitch)
          top = &keys[i];
      const bool on_beat = fabs(top->start - floor(top->start + 0.5)) < 0.02;
      if (top->end - top->start < 0.45 || (level < 2 && !on_beat))
        return;
      const Chord &chord = ChordAt(chords, top->start);
      const int floor_pitch = max(top->pitch - 12, left ? 21 : was.Edge(true, top->start, 0) + 3);
      int wanted = min(level >= 2 ? 2 : 1, 4 - static_cast<int>(group.size()));
      int below = top->pitch - 3;
      for (int p = below; p >= floor_pitch && wanted > 0; --p) {
        if (!InChord(chord, p) || !free(p, top->start, top->end))
          continue;
        // Not beside a key that's pressed with it
        bool close = false;
        for (size_t i : group)
          close = close || abs(keys[i].pitch - p) < 2;
        if (close)
          continue;
        add(*top, p, top->start, top->end, 0.8);
        --wanted;
        p -= 2;
      }
    };
    for (const vector<size_t> &group : Together(keys, false))
      under(group, false);

    // Above the bass, under what the right hand plays
    const vector<vector<size_t> > lows = Together(keys, true);
    for (size_t g = 0; g < lows.size(); ++g) {
      const vector<size_t> &group = lows[g];
      const Key *bass = &keys[group[0]];
      for (size_t i : group)
        if (keys[i].pitch < bass->pitch)
          bass = &keys[i];
      if (group.size() >= 4)
        continue;
      // Alone, the left hand plays the melody: notes go under it, not over it
      if (was.Edge(false, bass->start + 0.01, 128) == 128) {
        under(group, true);
        continue;
      }
      const Chord &chord = ChordAt(chords, bass->start);
      const int ceiling = was.Edge(false, bass->start, 128) - 3;
      int fifth = -1;
      for (int p : { bass->pitch + 7, bass->pitch + 8, bass->pitch + 6, bass->pitch + 5, bass->pitch + 4, bass->pitch + 3 })
        if (fifth < 0 && InChord(chord, p) && p <= ceiling && free(p, bass->start, bass->end)) {
          fifth = p;
          add(*bass, p, bass->start, bass->end, 0.75);
        }
      const int octave = bass->pitch + 12;
      if (level >= 2 && octave <= ceiling && free(octave, bass->start, bass->end))
        add(*bass, octave, bass->start, bass->end, 0.75);

      // Held long, with nothing else in the left hand: broken into eighths
      const double next = g + 1 < lows.size() ? keys[lows[g + 1][0]].start : bass->end;
      if (level >= 3 && bass->end - bass->start >= 2 && next >= bass->end - 0.01) {
        int turn = 0;
        for (double t = bass->start + 0.5; t + 0.4 <= bass->end; t += 0.5, ++turn) {
          const Chord &now = ChordAt(chords, t);
          vector<int> tones;
          for (int p = bass->pitch + 3; p <= bass->pitch + 12; ++p)
            if (InChord(now, p) && p <= was.Edge(false, t, 128) - 3)
              tones.push_back(p);
          if (tones.empty())
            continue;
          const int p = tones[turn % 2 ? tones.size() - 1 : 0];
          if (free(p, t, t + 0.5))
            add(*bass, p, t, t + 0.5, 0.65);
        }
      }
    }

    // A melody alone gets a bass, where the left hand doesn't play: the root of each chord, below it
    if (OneLine(keys)) {
      int velocity = 0;
      for (const Key &k : keys)
        velocity += k.velocity;
      Key like = keys[0];
      like.left = true;
      like.velocity = velocity / static_cast<int>(keys.size());
      const double step = level >= 2 ? 1 : 2;
      const double first = floor(keys.front().start), last = keys.back().end;
      int root = -1;
      for (double b = first; b < last; b += step) {
        const Chord &chord = ChordAt(chords, b);
        if (chord.root < 0 || (level < 2 && chord.root == root && fmod(b - first, 4) != 0))
          continue;
        root = chord.root;
        if (was.Edge(true, b + 0.01, 0) > 0 || was.Edge(true, b + step - 0.01, 0) > 0)
          continue;
        int p = 36 + (chord.root - 36 % 12 + 12) % 12;
        const int top = was.Edge(false, b, 128) - 7;
        while (p > top && p - 12 >= 28)
          p -= 12;
        if (p > top || !free(p, b, b + step))
          continue;
        add(like, p, b, min(b + step, last), 0.7);
        if (level >= 2 && p + 7 <= top && free(p + 7, b, b + step))
          add(like, p + 7, b, min(b + step, last), 0.6);
      }
    }

    vector<Key> all = keys;
    all.insert(all.end(), added.begin(), added.end());
    sort(all.begin(), all.end(), [](const Key &a, const Key &b) { return a.start != b.start ? a.start < b.start : a.pitch < b.pitch; });
    return all;
  }

  static string MakeFuller(const Midi &midi, vector<Key> keys) {
    vector<Key> right, left;
    const auto hands = [&](const vector<Key> &all) {
      right.clear();
      left.clear();
      for (const Key &k : all)
        (k.left ? left : right).push_back(k);
    };
    hands(keys);
    const Playability::Grade before = GradeOf(midi, right, left);
    const vector<Chord> chords = Harmony(keys);
    for (int level = 1; level <= 3; ++level) {
      hands(Fill(keys, chords, level));
      if (GradeOf(midi, right, left).level > before.level)
        break;
    }
    // Nothing could be added, such as to chords that are full already
    if (right.size() + left.size() == keys.size())
      return "";
    return File(midi, right, left);
  }

  string Make(const Midi &midi, Kind kind) {
    bool told = false;
    vector<Key> keys = Keys(midi, &told);
    if (keys.empty())
      return "";
    // A melody alone is for the right hand, unless the song tells which hand plays what
    if (!told && OneLine(keys))
      for (Key &k : keys)
        k.left = false;
    if (kind == Fuller)
      return MakeFuller(midi, keys);

    // A melody needs a right hand
    if (none_of(keys.begin(), keys.end(), [](const Key &k) { return !k.left; }))
      for (Key &k : keys)
        k.left = false;

    vector<Key> right, left;
    for (const Grid &grid : Grids) {
      right = Melody(keys, grid.right);
      left = Bass(keys, right, grid.left);
      const Playability::Grade g = GradeOf(midi, right, left);
      if (g.level != Playability::Grade::None && g.level <= Playability::Grade::Medium)
        break;
    }
    return right.empty() ? "" : File(midi, right, left);
  }

  string Make(const string &midi_data, Kind kind) {
    try {
      istringstream in(midi_data);
      return Make(Midi::ReadFromStream(in), kind);
    }
    catch (...) {
      return "";
    }
  }

  static bool EndsWith(const string &text, const string &end) {
    return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
  }

  string NameFor(const string &name, Kind kind) {
    const string cover = " (piano cover)", word = kind == Fuller ? "fuller" : "simpler";
    if (EndsWith(name, cover))
      return name.substr(0, name.size() - cover.size()) + " (piano cover, " + word + ")";
    return name + " (" + word + ")";
  }

  bool IsVersion(const string &path) {
    const string name = MyMusic::NameOf(path);
    for (const char *word : { "easy)", "simpler)", "fuller)" })
      if (EndsWith(name, string(" (") + word) || EndsWith(name, string(", ") + word))
        return true;
    return false;
  }

  string AddData(const string &midi_data, const string &name, const string &folder, MyMusic::Result &result, Kind kind) {
    const string made = Make(midi_data, kind);
    if (made.empty() && kind == Fuller && !Make(midi_data, Simpler).empty())
      return "It's as full as it gets already.";
    if (made.empty())
      return kind == Fuller ? "It has no piano part to fill out." : "It has no piano part to make simpler.";
    return MyMusic::Add(made, NameFor(name, kind) + ".mid", folder, result).empty() ? "It couldn't be written." : "";
  }

  // Beside the song if it's in My Music, otherwise at the top of it. Empty if it can't be used.
  static string FolderFor(const string &path) {
    const string music = MyMusic::Path();
    if (music.empty())
      return "";
    return path.compare(0, music.size() + 1, music + "/") == 0 ? path.substr(0, path.find_last_of('/')) : music;
  }

  bool Exists(const string &path, Kind kind) {
    const string folder = FolderFor(path), name = MyMusic::NameOf(path);
    if (folder.empty())
      return false;
    vector<string> names(1, NameFor(name, kind));
    // As they were called before
    if (kind == Simpler)
      names.push_back(EndsWith(name, " (piano cover)") ? name.substr(0, name.size() - 14) + " (piano cover, easy)" : name + " (easy)");
    for (const string &n : names)
      if (g_file_test((folder + "/" + n + ".mid").c_str(), G_FILE_TEST_EXISTS))
        return true;
    return false;
  }

  string Add(const string &path, MyMusic::Result &result, Kind kind) {
    string data;
    if (!MyMusic::ReadMidi(path, data))
      return "It can't be read.";

    const string folder = FolderFor(path);
    if (folder.empty())
      return "The music folder can't be used.";
    return AddData(data, MyMusic::NameOf(path), folder, result, kind);
  }
};
