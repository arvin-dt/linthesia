// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __SHEET_TRACKS_H
#define __SHEET_TRACKS_H

#include <vector>

#include "TrackProperties.h"
#include "libmidi/Midi.h"

// Which tracks of a song are written as sheet music
namespace SheetTracks {

  // What the current profile wants: all instruments, or only the piano
  bool All();
  bool SetAll(bool all);

  // One for each track. Never the drums, nor those that are hidden or aren't
  // played. Without a piano it's all the others, so that there's something.
  std::vector<bool> Choose(const Midi &midi, const std::vector<Track::Properties> &tracks, bool all);

  // Whether there's anything to choose
  bool HasOthers(const Midi &midi);
};

#endif // __SHEET_TRACKS_H
