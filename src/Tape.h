// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __TAPE_H
#define __TAPE_H

#include <limits>
#include <map>
#include <string>
#include <vector>

#include "libmidi/MidiTypes.h"

struct TapeNote {
  microseconds_t start, end;
  int note, velocity;
  bool left = false;  // the hand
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

  // Of the metronome it was recorded to. 0 without one, or with several.
  int Bpm() const { return m_bpm; }

  // Before something is recorded
  void SetBpm(int bpm) { m_bpm = (m_notes.empty() || bpm == m_bpm) ? bpm : 0; }

  // Where the hands are split (the lowest note of the right one) can change
  bool HasSplit() const { return !m_splits.empty(); }
  int SplitAt(microseconds_t time, int otherwise) const;

  // Between two times. Up to the end of the tape, it also goes on after it.
  // SetSplit gives the notes to the hands again, MoveSplit leaves them alone.
  const static microseconds_t Forever;
  void SetSplit(microseconds_t from, microseconds_t to, int note);
  void MoveSplit(microseconds_t from, microseconds_t to, int note);

  // Gives one note to the other hand
  bool SwapHand(microseconds_t start, microseconds_t end, int note);

  // As a file with one track, or one for each hand if both play.
  // Never replaces a file. Each hand with its instrument (General MIDI's
  // program): the left one on a channel of its own if they differ.
  bool Save(const std::string &path, int bpm, int beats, bool hands = false,
            int right_program = 0, int left_program = 0) const;

private:
  std::vector<TapeNote> m_notes;  // by start
  std::map<microseconds_t, int> m_splits;  // from when -> note
  microseconds_t m_length = 0;
  int m_bpm = 0;
};

#endif // __TAPE_H
