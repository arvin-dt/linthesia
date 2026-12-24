// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Notation.h"
#include "Playability.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <glib.h>

using namespace std;

namespace Notation {

  const static int PulsesPerBeat = 480;
  const static int MiddleC = 60;

  // Beyond these the notes don't follow the beats
  const static double TapeTolerance = 0.045, SongTolerance = 0.03;

  // A note this early still belongs to the next beat
  const static double Early = 0.1;

  bool Score::Empty() const {
    for (const Staff &s : staves)
      if (!s.notes.empty())
        return false;
    return true;
  }

  static int BeatOf(double time) { return static_cast<int>(floor(time + Early)); }

  // Parts of a beat, and how much closer the notes have to be for it
  struct Division { int parts; double penalty; };
  const static Division Divisions[] = { { 4, 0 }, { 3, 0.02 }, { 6, 0.05 }, { 8, 0.05 } };

  static double Off(double time, int parts) { return fabs(time * parts - round(time * parts)) / parts; }

  static map<int, vector<double> > Onsets(const vector<Staff> &staves) {
    map<int, vector<double> > onsets;
    for (const Staff &s : staves)
      for (const Note &n : s.notes)
        onsets[BeatOf(n.start)].push_back(n.start);
    return onsets;
  }

  double Distance(const vector<Staff> &staves) {
    double total = 0;
    size_t count = 0;
    for (const auto &beat : Onsets(staves)) {
      double best = 1e9;
      for (const Division &d : Divisions) {
        // The finest ones are close to anything
        double sum = 0;
        for (double t : beat.second)
          sum += Off(t, d.parts) + d.penalty;
        best = min(best, sum);
      }
      total += best;
      count += beat.second.size();
    }
    return count ? total / count : 0;
  }

  void Snap(vector<Staff> &staves) {
    map<int, int> parts;
    for (const auto &beat : Onsets(staves)) {
      double best = 1e9;
      for (const Division &d : Divisions) {
        double sum = 0;
        for (double t : beat.second)
          sum += pow(Off(t, d.parts), 2);

        const double cost = sqrt(sum / beat.second.size()) + d.penalty;
        if (cost < best - 1e-9) {
          best = cost;
          parts[beat.first] = d.parts;
        }
      }
    }

    const auto parts_at = [&](double time) {
      const auto i = parts.find(BeatOf(time));
      return i == parts.end() ? 4 : i->second;
    };

    for (Staff &s : staves) {
      sort(s.notes.begin(), s.notes.end(), [](const Note &a, const Note &b) {
        return a.start != b.start ? a.start < b.start : a.note < b.note;
      });

      // note -> index of its last one
      map<int, size_t> last;
      for (size_t i = 0; i < s.notes.size(); ++i) {
        Note &n = s.notes[i];
        const int p = parts_at(n.start), q = parts_at(n.end);
        n.start = max(0.0, round(n.start * p) / p);
        n.end = max(n.start + 1.0 / p, round(n.end * q) / q);

        // The same key can't be down twice, but both notes are kept
        const auto before = last.find(n.note);
        if (before != last.end()) {
          Note &b = s.notes[before->second];
          if (b.start >= n.start - 1e-9) {
            n.start = b.start + 1.0 / p;
            n.end = max(n.end, n.start + 1.0 / p);
          }
          b.end = min(b.end, n.start);
        }
        last[n.note] = i;
      }
    }
  }

  // How much each note of the scale is heard, by Krumhansl and Kessler
  const static double Major[] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
  const static double Minor[] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

  Key FindKey(const vector<Staff> &staves) {
    double heard[12] = { 0 };
    double total = 0;
    for (const Staff &s : staves) {
      for (const Note &n : s.notes) {
        // A note that's held for long isn't that much more important
        const double length = min(4.0, max(0.0, n.end - n.start));
        heard[n.note % 12] += length;
        total += length;
      }
    }

    Key key = { 0, 0, false };
    double best = 0;
    for (int minor = 0; minor < 2 && total > 0; ++minor) {
      const double *profile = minor ? Minor : Major;
      double mean = 0;
      for (int i = 0; i < 12; ++i)
        mean += profile[i] / 12;

      for (int tonic = 0; tonic < 12; ++tonic) {
        double both = 0, a = 0, b = 0;
        for (int i = 0; i < 12; ++i) {
          const double x = heard[(tonic + i) % 12] - total / 12, y = profile[i] - mean;
          both += x * y;
          a += x * x;
          b += y * y;
        }
        const double match = a > 0 ? both / sqrt(a * b) : 0;
        if (match <= best + 1e-9)
          continue;

        best = match;
        // Fifths above C, for the major key with the same notes
        const int major = (tonic + (minor ? 3 : 0)) % 12;
        key.sharps = (major * 7) % 12;
        if (key.sharps > 6)
          key.sharps -= 12;
        key.minor = minor;
      }
    }
    return key;
  }

  static void Finish(Score &score) {
    if (score.keys.empty())
      score.keys.push_back(FindKey(score.staves));
    if (!score.free)
      Snap(score.staves);
  }

  static Staff Hand(bool left) {
    Staff s;
    s.name = left ? "Left Hand" : "Right Hand";
    return s;
  }

  Score FromTape(const Tape &tape, int beats, bool hands, const string &title) {
    Score score;
    score.title = title;
    score.free = (tape.Bpm() == 0);
    score.bpm = score.free ? 120 : tape.Bpm();
    score.meters.push_back({ 0, beats, 4 });
    score.whole_bars = true;

    const double beat = 60000000.0 / score.bpm;
    score.staves = { Hand(false), Hand(true) };
    for (const TapeNote &n : tape.Notes()) {
      const bool left = hands ? n.left : n.note < MiddleC;
      score.staves[left].notes.push_back({ n.start / beat, n.end / beat, n.note, n.velocity });
    }

    // The metronome was on, but nobody listened
    if (!score.free && Distance(score.staves) > TapeTolerance)
      score.free = true;
    Finish(score);
    return score;
  }

  static int Program(const MidiTrack &track) {
    for (const MidiEvent &ev : track.Events())
      if (ev.Type() == MidiEventType_ProgramChange)
        return ev.ProgramNumber();
    return 0;
  }

  Score FromMidi(const Midi &midi, const string &title, const vector<bool> &wanted) {
    Score score;
    score.title = title;

    const double beat = midi.PulsesPerBeat();
    bool tempo = false;
    for (const MidiTrack &t : midi.Tracks()) {
      for (size_t i = 0; i < t.Events().size(); ++i) {
        const MidiEvent &ev = t.Events()[i];
        if (ev.Type() != MidiEventType_Meta)
          continue;

        const double at = t.EventPulses()[i] / beat;
        const string &data = ev.Data();
        const auto byte = [&](size_t n) { return static_cast<int>(static_cast<signed char>(data[n])); };

        if (ev.MetaType() == MidiMetaEvent_TempoChange && !tempo && ev.GetTempoInUsPerQn() > 0) {
          score.bpm = 60000000.0 / ev.GetTempoInUsPerQn();
          tempo = true;
        }
        else if (ev.MetaType() == MidiMetaEvent_TimeSignature && data.size() >= 2 &&
                 byte(0) > 0 && byte(0) <= 32 && byte(1) >= 0 && byte(1) <= 5)
          score.meters.push_back({ at, byte(0), 1 << byte(1) });
        else if (ev.MetaType() == MidiMetaEvent_KeySignature && data.size() >= 2 && abs(byte(0)) <= 7)
          score.keys.push_back({ at, byte(0), byte(1) == 1 });
      }
    }

    // Tracks may each have them
    const auto unique = [](auto &list) {
      stable_sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.at < b.at; });
      list.erase(std::unique(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.at == b.at; }), list.end());
    };
    unique(score.meters);
    unique(score.keys);
    if (score.meters.empty() || score.meters[0].at > 0)
      score.meters.insert(score.meters.begin(), { 0, 4, 4 });

    // In a score with both hands, the right one comes first
    vector<const MidiTrack *> tracks;
    size_t written = 0;
    for (const MidiTrack &t : midi.Tracks())
      written += t.hasNotes() && !t.IsPercussion();
    for (TrackHand hand : { HandRight, HandLeft, HandUnknown })
      for (size_t i = 0; i < midi.Tracks().size(); ++i) {
        const MidiTrack &t = midi.Tracks()[i];
        if (t.hasNotes() && !t.IsPercussion() && t.Hand() == hand && (wanted.empty() || wanted[i]))
          tracks.push_back(&t);
      }

    int channel = 1;
    for (const MidiTrack *t : tracks) {
      vector<Note> notes;
      for (const ::Note &n : t->Notes())
        notes.push_back({ n.start / beat, n.end / beat, static_cast<int>(n.note_id), n.velocity });

      // A piano by itself needs both staves, but not one hand beside a hidden one
      if (tracks.size() == 1 && (t->Hand() == HandUnknown || written == 1) && Playability::IsPiano(*t) && t->LowestNote() < MiddleC && t->HighestNote() >= MiddleC) {
        score.staves = { Hand(false), Hand(true) };
        for (const Note &n : notes)
          score.staves[n.note < MiddleC].notes.push_back(n);
        break;
      }

      Staff s = t->Hand() == HandUnknown ? Staff() : Hand(t->Hand() == HandLeft);
      if (t->Hand() == HandUnknown) {
        // Never the hands, nor the drums
        s.name = t->TrackName();
        s.channel = channel;
        channel = channel % 15 + 1;
        if (channel == 9)
          ++channel;
      }
      s.program = Program(*t);
      s.notes = notes;
      score.staves.push_back(s);
    }

    score.free = Distance(score.staves) > SongTolerance;
    Finish(score);
    return score;
  }

  static void Number(string &out, unsigned long value, int bytes) {
    while (bytes-- > 0)
      out += static_cast<char>((value >> (8 * bytes)) & 0xFF);
  }

  static void Length(string &out, unsigned long value) {
    string bytes(1, static_cast<char>(value & 0x7F));
    while (value >>= 7)
      bytes.insert(bytes.begin(), static_cast<char>((value & 0x7F) | 0x80));
    out += bytes;
  }

  static string Meta(int type, const string &data) {
    string event = "\xFF";
    event += static_cast<char>(type);
    Length(event, data.size());
    return event + data;
  }

  struct Event { long pulse; int order; string data; };

  static string Track(vector<Event> events) {
    stable_sort(events.begin(), events.end(), [](const Event &a, const Event &b) {
      return a.pulse != b.pulse ? a.pulse < b.pulse : a.order < b.order;
    });

    string track;
    long last = 0;
    for (const Event &e : events) {
      Length(track, e.pulse - last);
      track += e.data;
      last = e.pulse;
    }
    track += string("\x00\xFF\x2F\x00", 4);

    string out = "MTrk";
    Number(out, track.size(), 4);
    return out + track;
  }

  static long Pulse(double time) { return max(0L, lround(time * PulsesPerBeat)); }

  string ToMidi(const Score &score) {
    string tempo;
    Number(tempo, static_cast<unsigned long>(min(16777215.0, max(1.0, 60000000.0 / score.bpm))), 3);
    vector<Event> first = { { 0, 0, Meta(0x51, tempo) } };

    for (const Meter &m : score.meters) {
      string data(1, static_cast<char>(m.beats));
      data += static_cast<char>(lround(log2(m.unit)));
      first.push_back({ Pulse(m.at), 0, Meta(0x58, data + "\x18\x08") });
    }

    vector<string> tracks = { Track(first) };
    for (const Staff &s : score.staves) {
      vector<Event> events;
      if (!s.name.empty())
        events.push_back({ 0, 0, Meta(0x03, s.name) });

      for (const Key &k : score.keys) {
        string data(1, static_cast<char>(k.sharps));
        data += static_cast<char>(k.minor ? 1 : 0);
        events.push_back({ Pulse(k.at), 0, Meta(0x59, data) });
      }

      string program(1, static_cast<char>(0xC0 | s.channel));
      events.push_back({ 0, 1, program + static_cast<char>(s.program & 0x7F) });

      for (const Note &n : s.notes) {
        const long on = Pulse(n.start), off = max(on + 1, Pulse(n.end));
        const auto add = [&](long pulse, int order, int status, int velocity) {
          string data(1, static_cast<char>(status | s.channel));
          data += static_cast<char>(n.note & 0x7F);
          events.push_back({ pulse, order, data + static_cast<char>(velocity & 0x7F) });
        };
        // Notes end before others start
        add(on, 3, 0x90, max(1, n.velocity));
        add(off, 2, 0x80, 0);
      }
      tracks.push_back(Track(events));
    }

    string file = "MThd";
    Number(file, 6, 4);
    Number(file, 1, 2);
    Number(file, tracks.size(), 2);
    Number(file, PulsesPerBeat, 2);
    for (const string &t : tracks)
      file += t;
    return file;
  }

  string ToOptions(const Score &score) {
    const auto option = [](const string &name, const string &value) {
      return "<" + name + ">" + value + "</" + name + ">\n";
    };

    // Counted from 0: up to 32nd notes (or 16th, if free) and two voices
    string out = "<?xml version=\"1.0\"?>\n<MidiOptions>\n";
    out += option("HumanPerformance", score.free ? "true" : "false");
    out += option("QuantValue", score.free ? "2" : "3");
    out += option("VoiceCount", "1");
    out += option("ShowStaccato", "false");
    out += option("SplitStaff", "false");
    if (score.whole_bars)
      out += option("RecognizePickupBar", "false");
    return out + "</MidiOptions>\n";
  }

  string ToStyle(const Score &score) {
    // Names of files can have anything in them
    gchar *valid = g_utf8_make_valid(score.title.c_str(), -1);
    string title;
    for (const char *c = valid; *c; ++c) {
      // Followed by a letter, it would stand for something else
      if (*c == '$')
        title += "$$";
      else
        title += static_cast<unsigned char>(*c) < 0x20 ? ' ' : *c;
    }
    g_free(valid);

    gchar *escaped = g_markup_escape_text(title.c_str(), -1);
    const string text = escaped;
    g_free(escaped);

    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<museScore version=\"4.60\">\n<Style>\n"
           "<showHeader>1</showHeader>\n<headerFirstPage>1</headerFirstPage>\n<headerOddEven>0</headerOddEven>\n"
           "<headerFontSize>16</headerFontSize>\n"
           "<oddHeaderC>" + text + "</oddHeaderC>\n<evenHeaderC>" + text + "</evenHeaderC>\n"
           "</Style>\n</museScore>\n";
  }
};
