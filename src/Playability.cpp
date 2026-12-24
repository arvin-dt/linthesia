// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Playability.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <mutex>
#include <set>
#include <sys/stat.h>

using namespace std;

namespace Playability {

  const static double Together = 0.04;   // seconds, within which keys are one chord
  const static int MaxReach = 14;        // half steps: a ninth, for most hands
  const static int Fingers = 5;
  const static int LeapDistance = 12;
  const static double LeapTime = 0.3;
  // It's only told if it isn't rare
  const static double Often = 0.02;

  const char *Name(Grade::Level level) {
    static const char *Names[] = { "", "First steps", "Very easy", "Easy", "Medium", "Hard", "Harder", "Very hard", "Expert" };
    return Names[level];
  }

  string Text(const Grade &grade) {
    string text = Name(grade.level);
    for (size_t i = 0; i < grade.reasons.size(); ++i)
      text += (i ? ", " : ": ") + grade.reasons[i];
    return text;
  }

  // The same as in extra/audio/linthesia_audio.py
  vector<bool> LeftHand(const vector<Key> &keys) {
    vector<pair<size_t, size_t> > chords;
    for (size_t i = 0; i < keys.size(); ++i)
      if (!chords.empty() && keys[i].start - keys[chords.back().first].start < Together)
        chords.back().second = i + 1;
      else
        chords.push_back(make_pair(i, i + 1));

    const int First = 43, Count = 37;
    const double Move = 0.35;
    vector<double> costs(Count);
    for (int k = 0; k < Count; ++k)
      costs[k] = abs(First + k - 60) * 0.05;

    vector<vector<signed char> > came(chords.size(), vector<signed char>(Count));
    for (size_t c = 0; c < chords.size(); ++c) {
      // It may move by any distance, but that has a price
      vector<signed char> &origin = came[c];
      for (int k = 0; k < Count; ++k)
        origin[k] = static_cast<signed char>(k);
      for (int k = 1; k < Count; ++k)
        if (costs[k - 1] + Move < costs[k]) {
          costs[k] = costs[k - 1] + Move;
          origin[k] = origin[k - 1];
        }
      for (int k = Count - 2; k >= 0; --k)
        if (costs[k + 1] + Move < costs[k]) {
          costs[k] = costs[k + 1] + Move;
          origin[k] = origin[k + 1];
        }

      for (int k = 0; k < Count; ++k) {
        const int split = First + k;
        int low[2] = { 999, 999 }, high[2] = { -1, -1 }, count[2] = { 0, 0 };
        costs[k] += 0.02 * abs(split - 60);
        for (size_t i = chords[c].first; i < chords[c].second; ++i) {
          const int note = keys[i].note, hand = note < split;
          low[hand] = min(low[hand], note);
          high[hand] = max(high[hand], note);
          count[hand]++;
          costs[k] += max(0.0, 3 - fabs(note - split + 0.5)) * 0.1;
        }
        for (int hand = 0; hand < 2; ++hand)
          if (count[hand])
            costs[k] += max(0, high[hand] - low[hand] - 12) * 0.8 + max(0, count[hand] - Fingers) * 4;
      }
    }

    vector<bool> left(keys.size());
    int k = static_cast<int>(min_element(costs.begin(), costs.end()) - costs.begin());
    for (size_t c = chords.size(); c-- > 0;) {
      for (size_t i = chords[c].first; i < chords[c].second; ++i)
        left[i] = keys[i].note < First + k;
      k = came[c][k];
    }
    return left;
  }

  bool Grade::Awkward() const {
    return chords > 0 && wide + crowded > max(2.0, 0.05 * chords);
  }

  struct Chord { double start; int low, high, count; };

  static vector<Chord> Chords(vector<Key> keys) {
    sort(keys.begin(), keys.end(), [](const Key &a, const Key &b) { return a.start < b.start; });
    vector<Chord> chords;
    for (const Key &k : keys)
      if (!chords.empty() && k.start - chords.back().start < Together) {
        chords.back().low = min(chords.back().low, k.note);
        chords.back().high = max(chords.back().high, k.note);
        chords.back().count++;
      }
      else
        chords.push_back({ k.start, k.note, k.note, 1 });
    return chords;
  }

  // Chords that follow within a second, in all but the busiest tenth
  static double Speed(const vector<Chord> &chords) {
    vector<int> counts;
    for (size_t i = 0, end = 0; i < chords.size(); ++i) {
      while (end < chords.size() && chords[end].start < chords[i].start + 1)
        ++end;
      counts.push_back(static_cast<int>(end - i));
    }
    if (counts.empty())
      return 0;
    const size_t at = min(counts.size() - 1, counts.size() * 9 / 10);
    nth_element(counts.begin(), counts.begin() + at, counts.end());
    return counts[at];
  }

  Grade Find(const vector<vector<Key> > &hands) {
    Grade g;
    int keys = 0, black = 0;
    double first = 1e9, last = 0;
    set<int> different;
    vector<vector<Chord> > chords;
    for (const vector<Key> &hand : hands) {
      for (const Key &k : hand) {
        different.insert(k.note);
        black += (1 << k.note % 12 & 0x54A) != 0;
        first = min(first, k.start);
        last = max(last, k.start);
        ++keys;
      }
      chords.push_back(Chords(hand));
      g.speed = max(g.speed, Speed(chords.back()));
      for (size_t i = 0; i < chords.back().size(); ++i) {
        const Chord &c = chords.back()[i];
        g.chords++;
        g.wide += c.high - c.low > MaxReach;
        g.crowded += c.count > Fingers;
        if (i > 0) {
          const Chord &b = chords.back()[i - 1];
          const int moved = max(c.low - b.high, b.low - c.high);
          g.leaps += moved > LeapDistance && c.start - b.start < LeapTime;
        }
      }
    }
    if (g.chords == 0)
      return g;

    if (chords.size() > 1 && !chords[0].empty()) {
      int both = 0;
      for (const Chord &c : chords[0]) {
        const auto near = lower_bound(chords[1].begin(), chords[1].end(), c.start - Together,
                                      [](const Chord &x, double t) { return x.start < t; });
        both += near != chords[1].end() && near->start < c.start + Together;
      }
      g.together = static_cast<double>(both) / chords[0].size();
    }
    g.different = static_cast<int>(different.size());
    g.density = keys / (last - first + 1);
    g.black = static_cast<double>(black) / keys;
    g.thickness = static_cast<double>(keys) / g.chords;
    const double wide = static_cast<double>(g.wide) / g.chords, crowded = static_cast<double>(g.crowded) / g.chords,
                 leaps = static_cast<double>(g.leaps) / g.chords;

    // Fitted to the Learning songs, which people sorted from 0 to 5
    // Beyond what those have, more keys of a chord don't add as much.
    const double thickness = min(g.thickness, 1.5) + max(0.0, g.thickness - 1.5) * 0.3;
    g.score = 1.38 * log2(g.different) + 0.08 * g.density + 1.63 * thickness + 0.82 * g.black + 0.95 * g.together - 4.88;
    // None of those is fast, or beyond a hand. These are only estimated.
    g.score += min(2.0, max(0.0, g.speed - 5) * 0.2) + min(1.5, wide * 10) + min(1.5, crowded * 15) + min(1.0, leaps * 10);
    // Time to find the keys
    g.score -= max(0.0, 3 - g.speed) * 0.3;
    g.level = static_cast<Grade::Level>(Grade::FirstSteps + (g.score < 5.7 ? max(0, min(5, static_cast<int>(floor(g.score + 0.5))))
                                                                         : g.score < 7.3 ? 6 : 7));

    vector<pair<double, string> > found;
    if (wide > Often)
      found.push_back(make_pair(wide * 10, "wide chords"));
    if (crowded > Often / 2)
      found.push_back(make_pair(crowded * 15, "too many keys"));
    if (leaps > Often)
      found.push_back(make_pair(leaps * 10, "leaps"));
    if (g.speed >= 8)
      found.push_back(make_pair((g.speed - 5) * 0.2, "fast"));
    if (g.thickness >= 2)
      found.push_back(make_pair((g.thickness - 2) * 1.6 + 0.1, "full chords"));
    stable_sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    for (const auto &f : found)
      g.reasons.push_back(f.second);
    return g;
  }

  bool IsPiano(const MidiTrack &t) {
    if (t.IsPiano())
      return true;
    int program = -1;
    for (const MidiEvent &ev : t.Events())
      if (ev.Type() == MidiEventType_ProgramChange)
        program = ev.ProgramNumber();
      else if (ev.Type() == MidiEventType_NoteOn && ev.NoteVelocity() > 0 && program >= 0)
        break;
    return program >= 0 && program < 8;
  }

  // Whether the file tells both hands
  static bool KnowsHands(const Midi &midi) {
    bool known[2] = { false, false };
    for (const MidiTrack &t : midi.Tracks())
      if (t.hasNotes() && !t.IsPercussion() && t.Hand() != HandUnknown)
        known[t.Hand() == HandLeft] = true;
    return known[0] && known[1];
  }

  vector<bool> PianoTracks(const Midi &midi) {
    const bool hands = KnowsHands(midi);
    vector<bool> piano;
    for (const MidiTrack &t : midi.Tracks())
      piano.push_back(t.hasNotes() && !t.IsPercussion() && (t.Hand() != HandUnknown || (!hands && IsPiano(t))));
    return piano;
  }

  vector<vector<Key> > Hands(const Midi &midi, bool *guessed) {
    const bool hands = KnowsHands(midi);
    const vector<bool> piano = PianoTracks(midi);

    vector<vector<Key> > played(2);
    vector<Key> all;
    for (const TranslatedNote &n : midi.Notes()) {
      const MidiTrack &t = midi.Tracks()[n.track_id];
      if (!piano[n.track_id])
        continue;
      const Key key = { n.start / 1e6, static_cast<int>(n.note_id) };
      if (hands)
        played[t.Hand() == HandLeft].push_back(key);
      else
        all.push_back(key);
    }

    if (!hands) {
      // Doubled by another track, it's still one key
      sort(all.begin(), all.end(), [](const Key &a, const Key &b) { return a.start != b.start ? a.start < b.start : a.note < b.note; });
      map<int, double> last;
      vector<Key> single;
      for (const Key &k : all) {
        const auto before = last.find(k.note);
        if (before == last.end() || k.start - before->second >= Together)
          single.push_back(k);
        last[k.note] = k.start;
      }
      const vector<bool> left = LeftHand(single);
      for (size_t i = 0; i < single.size(); ++i)
        played[left[i]].push_back(single[i]);
    }

    if (guessed)
      *guessed = !hands;
    return played;
  }

  Grade Find(const Midi &midi) {
    bool guessed = false;
    Grade g = Find(Hands(midi, &guessed));
    g.guessed = guessed;
    g.seconds = midi.GetSongLengthInMicroseconds() / 1e6;
    return g;
  }

  struct Known { time_t modified; off_t size; Grade grade; };

  // Never deleted, since a thread may be running when the game ends
  static mutex &Lock() {
    static mutex *lock = new mutex;
    return *lock;
  }
  static map<string, Known> &All() {
    static map<string, Known> *all = new map<string, Known>;
    return *all;
  }

  void Remember(const string &path, const Grade &grade) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0)
      return;
    lock_guard<mutex> guard(Lock());
    All()[path] = { st.st_mtime, st.st_size, grade };
  }

  Grade OfFile(const string &path) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0)
      return Grade();
    {
      lock_guard<mutex> guard(Lock());
      const auto known = All().find(path);
      if (known != All().end() && known->second.modified == st.st_mtime && known->second.size == st.st_size)
        return known->second.grade;
    }

    Grade g;
    try {
      g = Find(Midi::ReadFromFile(path));
    }
    catch (...) {
      // It can't be played either
    }
    Remember(path, g);
    return g;
  }
};
