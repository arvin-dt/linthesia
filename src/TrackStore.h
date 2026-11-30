// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __TRACK_STORE_H
#define __TRACK_STORE_H

#include <vector>

#include "TrackProperties.h"
#include "libmidi/Midi.h"

class MidiCommIn;

// Who plays each track, as last chosen by the current profile
namespace TrackStore {

  // What was chosen for this song or, if it's new, for the same hands in
  // other songs. If that leaves nothing to play, the user learns the hands.
  std::vector<Track::Properties> Load(const Midi &midi, bool has_piano);

  // For the song and, if the user plays something, as the default of each hand
  void Save(const Midi &midi, const std::vector<Track::Properties> &tracks);

  // Splits the hands as they were the last time, before Load
  void LoadSplit(Midi &midi);

  bool IsLearning(Track::Mode mode);
  bool IsPlayedByUser(Track::Mode mode);

  // Songs can only be played on a piano. The computer's keyboard, the mouse and
  // touch are for Free Play.
  bool HasPiano(const MidiCommIn *in);
  void AssumePiano(bool assume);

  // What the user would play is played for them. Whether there was any.
  bool MakeAutomatic(std::vector<Track::Properties> &tracks);
};

#endif // __TRACK_STORE_H
