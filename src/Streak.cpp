// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Streak.h"

#include <algorithm>

using namespace std;

const int Streak::FirstGap;
const int Streak::GapStep;
const int Streak::LargestGap;
const int Streak::MaxSaves;

// Notes of a chord don't always start at exactly the same time
const static microseconds_t SameMoment = 30000;

const static int FirstSave = 20;

// 20, 50, 100, 200, 300...
static int NextSave(int reached) {
  return reached < 50 ? 50 : reached < 100 ? 100 : reached + 100;
}

int Streak::Hit(microseconds_t note_start) {
  m_just_saved = false;
  const auto near = m_moments.lower_bound(note_start - SameMoment);
  if (near != m_moments.end() && *near <= note_start + SameMoment)
    return 0;

  m_moments.insert(note_start);
  m_covered = false;
  ++m_count;
  ++m_clean;
  m_best = max(m_best, m_clean);
  m_longest = max(m_longest, m_count);

  if (m_count >= m_next_save) {
    m_next_save = NextSave(m_next_save);
    if (m_saves < MaxSaves) {
      ++m_saves;
      m_just_saved = true;
    }
  }

  if (m_count < m_next)
    return 0;

  m_gap = (m_gap + GapStep > LargestGap) ? LargestGap : m_gap + GapStep;
  m_next += m_gap;
  return ++m_level;
}

void Streak::Break() {
  if (m_covered)
    return;

  m_best_before = m_best;
  m_clean = 0;
  if (m_saves > 0 && m_count > 0) {
    --m_saves;
    ++m_slips;
    m_covered = true;
    return;
  }

  m_count = m_level = m_slips = 0;
  m_next = m_gap = FirstGap;
  m_next_save = FirstSave;
}

void Streak::Reset() {
  m_saves = 0;
  m_covered = false;
  Break();
}

string Streak::Praise(int level) {
  const static char *Words[] = { "Nice!", "Great!", "Excellent!", "Amazing!", "Brilliant!", "Unstoppable!" };
  const int count = sizeof(Words) / sizeof(Words[0]);
  return Words[max(0, min(count, level) - 1)];
}

string Streak::SavedPraise(int level) {
  return Praise(min(3, level));
}
