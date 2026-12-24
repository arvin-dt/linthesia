// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __NOTATION_H
#define __NOTATION_H

#include <string>
#include <vector>

#include "Tape.h"
#include "libmidi/Midi.h"

// Prepares notes to be written as sheet music: on the beat, with a key and
// a staff for each hand. What they come from is left alone.
namespace Notation {

  // In beats (quarter notes)
  struct Note {
    double start, end;
    int note, velocity;
  };

  struct Staff {
    std::string name;
    int program = 0;

    // Those on the same channel are the hands of one instrument
    int channel = 0;
    std::vector<Note> notes;
  };

  struct Meter { double at; int beats, unit; };

  // Sharps, or flats if it's negative
  struct Key {
    double at;
    int sharps;
    bool minor;
  };

  struct Score {
    std::string title;
    double bpm = 120;
    std::vector<Meter> meters;
    std::vector<Key> keys;
    std::vector<Staff> staves;

    // Played freely, so the beats aren't known
    bool free = false;
    // Starts with the first bar, rather than maybe in the middle of one
    bool whole_bars = false;

    bool Empty() const;
  };

  Score FromTape(const Tape &tape, int beats, bool hands, const std::string &title);
  // Only those tracks, or all if it's empty. Never the drums.
  Score FromMidi(const Midi &midi, const std::string &title,
                 const std::vector<bool> &wanted = std::vector<bool>());

  // Those used are told by how the notes are spread over the octave
  Key FindKey(const std::vector<Staff> &staves);

  // How far from the beats and their parts the notes are, on average
  double Distance(const std::vector<Staff> &staves);

  // Each beat is divided into what its notes are closest to
  void Snap(std::vector<Staff> &staves);

  // As a MIDI file, and the settings for MuseScore to read it with
  std::string ToMidi(const Score &score);
  std::string ToOptions(const Score &score);

  // Has the title, as a header: MuseScore 4.7 fails if it's in the file
  std::string ToStyle(const Score &score);
};

#endif // __NOTATION_H
