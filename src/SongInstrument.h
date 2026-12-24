// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __SONG_INSTRUMENT_H
#define __SONG_INSTRUMENT_H

#include <string>
#include <vector>

#include "libmidi/Midi.h"

// Which instrument plays a track, such as the piano for a score that was
// read as a choir. In the file of a song of the user's, so it stays so; for
// the game's own songs it's remembered instead, and the file isn't changed.
// It's for the whole of the track's channel, from the start on.
namespace SongInstrument {

  // Those that can be chosen (General MIDI programs), the pianos first
  const std::vector<int> &Choices();

  // Why the instrument of the track can't be changed, or nothing
  std::string Why(const std::string &path, const Midi &midi, size_t track);

  // Whether it's kept in the song's file, rather than remembered
  bool InFile(const std::string &path);

  // What plays it, as it's shown: Various with the instruments it is
  std::string Name(const MidiTrack &track);

  // Changes it, and the midi with it. Says why it couldn't, or nothing.
  std::string Set(const std::string &path, Midi &midi, size_t track, int program);

  // Whether it was changed, and back as the song has it
  bool Changed(const std::string &path, const Midi &midi, size_t track);
  std::string Revert(const std::string &path, size_t track, Midi &midi);

  // The same, of every track at once
  bool AnyChanged(const std::string &path, const Midi &midi);
  std::string RevertAll(const std::string &path, const Midi &midi);

  // Those remembered for a song of the game, when it's read
  void ApplyRemembered(Midi &midi);

  // Where a song of the user's is kept as it was before the first change
  std::string Backup(const std::string &path);

  // The tracks of the right and left hand, if the song has both
  bool Hands(const Midi &midi, size_t &right, size_t &left);

  // Whether the hands keep one instrument together: as it was chosen for
  // the song, or else whether they have the same one
  bool Linked(const Midi &midi);

  // Tied, the left hand gets the right one's instrument. Untied, each keeps
  // its own. Read the song again afterwards (ApplyHands). Says why it
  // couldn't, or nothing.
  std::string SetLinked(const std::string &path, Midi &midi, bool linked);

  // Untied hands that share a channel get one each: the left hand moves to a
  // free one, with the instrument it was given (remembered, never in the
  // file). Once the hands are split.
  void ApplyHands(Midi &midi);
};

#endif // __SONG_INSTRUMENT_H
