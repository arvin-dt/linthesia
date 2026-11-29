// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __STREAK_H
#define __STREAK_H

#include <set>
#include <string>

#include "libmidi/MidiTypes.h"

// Moments played right in a row, and when that's worth a reward. Notes
// starting together are one moment, so chords aren't worth more.
class Streak {
public:
  // A note was played. Returns the level of the reward, or 0 if there's none
  // now. They're 5, 7, 9... moments apart, so each is harder to get.
  int Hit(microseconds_t note_start);

  // A mistake
  void Break();

  // The same notes come again, and the streak goes on
  void NewPass() { m_moments.clear(); }

  int Count() const { return m_count; }
  int Best() const { return m_best; }

  // Longer than any before. Others were already rewarded.
  bool IsRecord() const { return m_count > m_best_before; }

  static std::string Praise(int level);

private:
  const static int FirstGap = 5, GapStep = 2, LargestGap = 25;

  std::set<microseconds_t> m_moments;  // already counted
  int m_count = 0, m_best = 0, m_best_before = 0;
  int m_level = 0, m_next = FirstGap, m_gap = FirstGap;
};

#endif // __STREAK_H
