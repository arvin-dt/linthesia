// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __LEARN_H
#define __LEARN_H

#include <string>
#include <vector>

#include "SharedState.h"
#include "libmidi/Midi.h"

// What's worth practicing of a song, as its notes tell
namespace Learn {

  struct Bar { microseconds_t start, end; };

  // Of the meters in the file, unlike the bars of the game, which are always
  // 4 beats. Until the last note.
  std::vector<Bar> Bars(const Midi &midi);

  // Bars are counted from 0, both included
  struct Part {
    size_t first = 0, last = 0;
    microseconds_t start = 0, end = 0;

    // Harder than the rest, with why
    bool hard = false;
    double effort = 0;      // compared to the usual one of the song
    std::vector<std::string> reasons;

    // Or where it's played, the first one included
    std::vector<size_t> places;

    std::string Title() const;
    std::string Detail() const;
  };

  struct Plan {
    // The hardest first, and those that save the most
    std::vector<Part> hard, repeated;
    int bars = 0;           // with notes
    int covered = 0;        // of them, by the repeated parts
    int to_learn = 0;       // of those, if each is only learned once

    std::string Summary() const;
  };

  Plan Find(const Midi &midi);

  // Plays only that, again and again
  Section SectionOf(const Part &part, const Midi &midi);
};

#endif // __LEARN_H
