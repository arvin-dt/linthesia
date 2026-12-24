// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __STREAK_H
#define __STREAK_H

#include <set>
#include <string>

#include "libmidi/MidiTypes.h"

// Moments played right in a row, and when that's worth a reward. Notes
// starting together are one moment, so chords aren't worth more.
//
// A long run banks saves (at 20, 50, 100, 200, then every 100 in a row),
// and a save forgives a slip so the run goes on. But only a clean run,
// without one, counts as the best.
class Streak {
public:
  // A note was played. Returns the level of the reward, or 0 if there's none
  // now. They're 5, 7, 9... moments apart, so each is harder to get.
  int Hit(microseconds_t note_start);

  // A mistake. A save covers it, and whatever else goes wrong until the
  // next right note, as that's the same slip.
  void Break();

  // Seeking: the run is over, saves too
  void Reset();

  // The same notes come again, and the streak goes on
  void NewPass() { m_moments.clear(); }

  int Count() const { return m_count; }   // the run, slips forgiven
  int Clean() const { return m_clean; }   // since the last slip
  int Slips() const { return m_slips; }   // forgiven in this run
  int Saves() const { return m_saves; }   // banked
  bool JustSaved() const { return m_just_saved; }  // the last Hit banked one

  // The longest clean run
  int Best() const { return m_best; }
  // And the longest run, slips forgiven
  int Longest() const { return m_longest; }

  // A clean run longer than any before. Others were already rewarded.
  bool IsRecord() const { return m_clean > m_best_before; }
  // Longer than any clean one, but only thanks to saves
  bool IsSavedRecord() const { return !IsRecord() && m_count > m_best_before; }

  static std::string Praise(int level);
  // Never the highest, as it wasn't perfect
  static std::string SavedPraise(int level);

  const static int MaxSaves = 3;

private:
  const static int FirstGap = 5, GapStep = 2, LargestGap = 25;

  std::set<microseconds_t> m_moments;  // already counted
  int m_count = 0, m_clean = 0, m_slips = 0, m_best = 0, m_longest = 0, m_best_before = 0;
  int m_level = 0, m_next = FirstGap, m_gap = FirstGap;
  int m_saves = 0, m_next_save = 20;
  bool m_covered = false, m_just_saved = false;
};

#endif // __STREAK_H
