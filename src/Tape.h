// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __TAPE_H
#define __TAPE_H

#include <string>
#include <vector>

#include "libmidi/MidiTypes.h"

struct TapeNote {
  microseconds_t start, end;
  int note, velocity;
};

// What was played in Free Play
class Tape {
public:
  const std::vector<TapeNote> &Notes() const { return m_notes; }
  microseconds_t Length() const { return m_length; }
  bool Empty() const { return m_length == 0; }

  // Replaces what was there between two times
  void Overwrite(microseconds_t from, microseconds_t to, const std::vector<TapeNote> &notes);

  // Leaves silence between two times
  void EraseBetween(microseconds_t from, microseconds_t to);

  // The tape ends there
  void EraseFrom(microseconds_t from);

  // As a file with one track, or one for each hand if both play.
  // Split is the lowest note of the right hand. Never replaces a file.
  bool Save(const std::string &path, int bpm, int beats, int split = 0) const;

private:
  std::vector<TapeNote> m_notes;  // by start
  microseconds_t m_length = 0;
};

#endif // __TAPE_H
