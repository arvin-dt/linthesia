// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "Streak.h"

#include <algorithm>

using namespace std;

const int Streak::FirstGap;
const int Streak::GapStep;
const int Streak::LargestGap;

// Notes of a chord don't always start at exactly the same time
const static microseconds_t SameMoment = 30000;

int Streak::Hit(microseconds_t note_start) {
  const auto near = m_moments.lower_bound(note_start - SameMoment);
  if (near != m_moments.end() && *near <= note_start + SameMoment)
    return 0;

  m_moments.insert(note_start);
  ++m_count;
  m_best = max(m_best, m_count);
  if (m_count < m_next)
    return 0;

  m_gap = (m_gap + GapStep > LargestGap) ? LargestGap : m_gap + GapStep;
  m_next += m_gap;
  return ++m_level;
}

void Streak::Break() {
  m_best_before = m_best;
  m_count = m_level = 0;
  m_next = m_gap = FirstGap;
}

string Streak::Praise(int level) {
  const static char *Words[] = { "Nice!", "Great!", "Excellent!", "Amazing!", "Brilliant!", "Unstoppable!" };
  const int count = sizeof(Words) / sizeof(Words[0]);
  return Words[max(0, min(count, level) - 1)];
}
