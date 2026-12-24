// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __AUDIO_SCAN_H
#define __AUDIO_SCAN_H

#include <functional>
#include <string>
#include <vector>

// Reads recordings of a piano with linthesia-audio, a program of its own that
// may be installed (see extra/audio). It's slow, and nothing here is in a thread.
namespace AudioScan {

  // LINTHESIA_AUDIO can name the program, or be empty not to use any.
  // Empty if there's none. Looks each time, which is quick.
  std::string Program();

  // What was found, or why it can't be used
  std::string Status();

  // Whether there's none, unless it's turned off
  bool IsMissing();

  struct Reading {
    std::string midi;                 // empty if it couldn't be read
    std::string reason;               // then, if that's known
    std::vector<std::string> checks;  // what may be wrong
  };

  // What the program has said so far. Only whole lines.
  int Percent(const std::string &said);
  Reading Understand(const std::string &said);

  // Asks go_on often, with how far it is. Ends early if that's false.
  // A cover is made of songs with any instruments. Otherwise it's only a piano.
  // With a song to follow, it's that song as it's played in the recording.
  Reading Read(const std::string &program, const std::string &audio, bool cover, const std::string &folder,
               const std::function<bool(int percent)> &go_on, const std::string &follow = "");
};

#endif // __AUDIO_SCAN_H
