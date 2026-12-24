// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __VERSIONS_H
#define __VERSIONS_H

#include <string>

#include "MyMusic.h"

class Midi;

// Other versions of a song, beside it:
//   Simpler: the melody in the right hand, and a bass note on the beats in the
//   left one. As coarse as it needs to be to become Medium or easier, if it can.
//   Fuller: all of it, with notes of its chords under the melody and above the
//   bass, and if that's not enough, long bass notes broken into eighths. As
//   little as it takes to be a level harder.
// Not called easier or harder, which are levels of how hard songs are.
namespace Versions {

  enum Kind { Simpler, Fuller };

  // A MIDI file, with a track for each hand. Empty if there's no piano in it,
  // or for a fuller one, if nothing could be added.
  std::string Make(const Midi &midi, Kind kind = Simpler);
  std::string Make(const std::string &midi_data, Kind kind = Simpler);

  // Like "Song (simpler)", or "Song (piano cover, fuller)"
  std::string NameFor(const std::string &name, Kind kind = Simpler);

  // Whether a song was made by this, of either kind, by its name. Also the
  // "(easy)" ones of before.
  bool IsVersion(const std::string &path);

  // Whether a song has one already, where Add would put it
  bool Exists(const std::string &path, Kind kind = Simpler);

  // Adds a version of a song: beside it if it's in My Music, otherwise at the
  // top of it. Says why it couldn't, or nothing.
  std::string Add(const std::string &path, MyMusic::Result &result, Kind kind = Simpler);

  // Of a song that was just made, by its name
  std::string AddData(const std::string &midi_data, const std::string &name, const std::string &folder,
                      MyMusic::Result &result, Kind kind = Simpler);
};

#endif // __VERSIONS_H
