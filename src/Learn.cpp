// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Learn.h"
#include "Notation.h"
#include "Playability.h"
#include "StringUtil.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

using namespace std;

namespace Learn {

  const static size_t MaxParts = 3;       // of each kind
  const static size_t HardBars = 4;
  // Below it, the song is about as hard everywhere
  const static double MinEffort = 1.4;
  const static size_t MinRepeated = 2, MaxRepeated = 16;  // bars
  const static size_t MaxBars = 5000;
  const static int Grid = 24;             // places in a beat

  static string BarsText(size_t first, size_t last) {
    return first == last ? STRING("bar " << first + 1) : STRING("bars " << first + 1 << " to " << last + 1);
  }

  string Part::Title() const {
    string text = BarsText(first, last);
    text[0] = static_cast<char>(toupper(text[0]));
    return text;
  }

  string Part::Detail() const {
    string text;
    if (hard) {
      text = STRING("Harder than the rest (" << round(effort * 10) / 10 << " times the usual)");
      for (size_t i = 0; i < reasons.size(); ++i)
        text += (i ? ", " : ": ") + reasons[i];
      return text;
    }
    text = STRING("Played " << places.size() << " times, also from bar ");
    for (size_t i = 1; i < places.size(); ++i)
      if (i <= 6)
        text += STRING((i == 1 ? "" : i + 1 == places.size() ? " and " : ", ") << places[i] + 1);
    return text + (places.size() > 7 ? ", ..." : "");
  }

  string Plan::Summary() const {
    if (covered == 0)
      return "";
    return STRING("Learn " << to_learn << " bars that come back, and you know " << covered << " of the " << bars << ".");
  }

  static vector<Notation::Meter> Meters(const Midi &midi) {
    vector<Notation::Meter> meters;
    for (const MidiTrack &t : midi.Tracks())
      for (size_t i = 0; i < t.Events().size(); ++i) {
        const MidiEvent &ev = t.Events()[i];
        if (ev.Type() != MidiEventType_Meta || ev.MetaType() != MidiMetaEvent_TimeSignature || ev.Data().size() < 2)
          continue;
        const int beats = static_cast<signed char>(ev.Data()[0]), unit = static_cast<signed char>(ev.Data()[1]);
        if (beats > 0 && beats <= 32 && unit >= 0 && unit <= 5)
          meters.push_back({ static_cast<double>(t.EventPulses()[i]) / midi.PulsesPerBeat(), beats, 1 << unit });
      }
    stable_sort(meters.begin(), meters.end(), [](const auto &a, const auto &b) { return a.at < b.at; });
    if (meters.empty() || meters[0].at > 0)
      meters.insert(meters.begin(), { 0, 4, 4 });
    return meters;
  }

  static vector<double> BarBeats(const Midi &midi) {
    microseconds_t last = -1;
    for (const TranslatedNote &n : midi.Notes())
      last = max(last, n.start);

    const vector<Notation::Meter> meters = Meters(midi);
    vector<double> beats(1, 0);
    size_t m = 0;
    while (midi.TimeOfBeat(beats.back()) <= last && beats.size() < MaxBars) {
      const double at = beats.back();
      while (m + 1 < meters.size() && meters[m + 1].at <= at + 1e-6)
        ++m;
      double next = at + meters[m].beats * 4.0 / meters[m].unit;
      // A change begins a bar, also where one isn't over
      if (m + 1 < meters.size() && meters[m + 1].at < next - 1e-6)
        next = meters[m + 1].at;
      beats.push_back(next);
    }
    return beats;
  }

  vector<Bar> Bars(const Midi &midi) {
    const vector<double> beats = BarBeats(midi);
    vector<Bar> bars;
    for (size_t i = 0; i + 1 < beats.size(); ++i)
      bars.push_back({ midi.TimeOfBeat(beats[i]), midi.TimeOfBeat(beats[i + 1]) });
    return bars;
  }

  static vector<vector<Playability::Key> > Between(const vector<vector<Playability::Key> > &hands, double from, double to) {
    vector<vector<Playability::Key> > part(hands.size());
    for (size_t h = 0; h < hands.size(); ++h)
      for (const Playability::Key &k : hands[h])
        if (k.start >= from && k.start < to)
          part[h].push_back(k);
    return part;
  }

  // Of chords, and more for what's thick or beyond a hand, in a second
  static double Effort(const Playability::Grade &g, double seconds) {
    const double keys = g.thickness * g.chords;
    return (g.chords + 0.5 * (keys - g.chords) + 2.0 * (g.wide + g.crowded + g.leaps)) / max(0.1, seconds);
  }

  static double Median(vector<double> values) {
    nth_element(values.begin(), values.begin() + values.size() / 2, values.end());
    return values[values.size() / 2];
  }

  static void FindHard(const vector<Bar> &bars, const vector<vector<Playability::Key> > &hands, Plan &plan) {
    if (bars.size() < HardBars * 3)
      return;

    vector<pair<double, size_t> > windows;
    vector<double> usual, speeds, thicknesses;
    for (size_t i = 0; i + HardBars <= bars.size(); ++i) {
      const double from = bars[i].start / 1e6, to = bars[i + HardBars - 1].end / 1e6;
      // A little early still counts as the bar
      const Playability::Grade g = Playability::Find(Between(hands, from - 0.02, to - 0.02));
      const double effort = Effort(g, to - from);
      if (effort > 0) {
        usual.push_back(effort);
        speeds.push_back(g.speed);
        thicknesses.push_back(g.thickness);
      }
      windows.push_back(make_pair(effort, i));
    }
    if (usual.empty())
      return;

    const double middle = Median(usual), speed = Median(speeds), thickness = Median(thicknesses);
    stable_sort(windows.begin(), windows.end(), [](const auto &a, const auto &b) { return a.first > b.first; });

    for (const auto &w : windows) {
      if (w.first < middle * MinEffort || plan.hard.size() == MaxParts)
        break;
      const size_t first = w.second, last = first + HardBars - 1;
      if (any_of(plan.hard.begin(), plan.hard.end(), [&](const Part &p) { return first <= p.last && p.first <= last; }))
        continue;

      Part part;
      part.hard = true;
      part.first = first;
      part.last = last;
      part.start = bars[first].start;
      part.end = bars[last].end;
      part.effort = w.first / middle;
      const Playability::Grade g = Playability::Find(Between(hands, part.start / 1e6 - 0.02, part.end / 1e6 - 0.02));
      if (g.speed >= speed + 1)
        part.reasons.push_back("faster");
      if (g.thickness >= thickness * 1.25)
        part.reasons.push_back("fuller chords");
      if (g.wide > 0)
        part.reasons.push_back("wide chords");
      if (g.crowded > 0)
        part.reasons.push_back("too many keys");
      if (g.leaps > 0)
        part.reasons.push_back("leaps");
      if (part.reasons.empty())
        part.reasons.push_back("more notes");
      plan.hard.push_back(part);
    }
  }

  // The same number for bars with the same notes, at the same places. 0 without notes.
  static vector<int> Kinds(const Midi &midi, const vector<double> &beats) {
    vector<set<pair<int, int> > > notes(beats.empty() ? 0 : beats.size() - 1);
    for (const MidiTrack &t : midi.Tracks()) {
      if (t.IsPercussion())
        continue;
      for (const Note &n : t.Notes()) {
        const double at = static_cast<double>(n.start) / midi.PulsesPerBeat();
        // As above, a little early is the next one
        size_t bar = static_cast<size_t>(upper_bound(beats.begin(), beats.end(), at + 0.5 / Grid) - beats.begin());
        if (bar >= 1 && bar - 1 < notes.size())
          notes[bar - 1].insert(make_pair(static_cast<int>(round((at - beats[bar - 1]) * Grid)), static_cast<int>(n.note_id)));
      }
    }

    map<set<pair<int, int> >, int> known;
    vector<int> kinds;
    for (const auto &n : notes)
      kinds.push_back(n.empty() ? 0 : known.insert(make_pair(n, static_cast<int>(known.size()) + 1)).first->second);
    return kinds;
  }

  static void FindRepeated(const vector<Bar> &bars, vector<int> kinds, Plan &plan) {
    while (plan.repeated.size() < MaxParts) {
      size_t best_saved = 0, best_length = 0;
      vector<size_t> best;
      const size_t longest = min(MaxRepeated, kinds.size() / 2);
      for (size_t length = longest; length >= MinRepeated; --length) {
        map<vector<int>, vector<size_t> > places;
        for (size_t i = 0; i + length <= kinds.size(); ++i) {
          const vector<int> run(kinds.begin() + i, kinds.begin() + i + length);
          if (find(run.begin(), run.end(), 0) != run.end())
            continue;
          vector<size_t> &p = places[run];
          if (p.empty() || p.back() + length <= i)
            p.push_back(i);
        }
        for (const auto &p : places) {
          const size_t saved = (p.second.size() - 1) * length;
          // The longer one, or else the first one, of those that save as much
          if (saved > best_saved || (saved == best_saved && saved > 0 && length == best_length && p.second[0] < best[0])) {
            best_saved = saved;
            best_length = length;
            best = p.second;
          }
        }
      }
      if (best_saved < MinRepeated)
        break;

      Part part;
      part.first = best[0];
      part.last = best[0] + best_length - 1;
      part.start = bars[part.first].start;
      part.end = bars[part.last].end;
      part.places = best;
      // Less to learn, if its own bars are alike
      const set<int> different(kinds.begin() + part.first, kinds.begin() + part.last + 1);
      plan.to_learn += static_cast<int>(different.size());
      plan.covered += static_cast<int>(best.size() * best_length);
      plan.repeated.push_back(part);
      for (size_t p : best)
        fill(kinds.begin() + p, kinds.begin() + p + best_length, 0);
    }
  }

  Plan Find(const Midi &midi) {
    Plan plan;
    const vector<Bar> bars = Bars(midi);
    const vector<int> kinds = Kinds(midi, BarBeats(midi));
    plan.bars = static_cast<int>(kinds.size() - count(kinds.begin(), kinds.end(), 0));
    FindHard(bars, Playability::Hands(midi), plan);
    FindRepeated(bars, kinds, plan);
    return plan;
  }

  Section SectionOf(const Part &part, const Midi &midi) {
    const MidiEventMicrosecondList &lines = midi.GetBarLines();
    const microseconds_t end_of_song = midi.GetDeadAirStartOffsetMicroseconds() + midi.GetSongLengthInMicroseconds();
    const auto bar_at = [&](microseconds_t t) {
      const auto after = upper_bound(lines.begin(), lines.end(), t);
      return after == lines.begin() ? 0 : static_cast<size_t>(after - lines.begin() - 1);
    };

    Section s;
    s.active = s.repeat = true;
    s.measures = static_cast<int>(part.last - part.first) + 1;
    s.start = max<microseconds_t>(0, part.start);
    s.end = max(s.start + 1, min(part.end, end_of_song));
    s.first = bar_at(s.start);
    s.last = bar_at(s.end - 1);
    return s;
  }
};
