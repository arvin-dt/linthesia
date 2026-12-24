// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __TRACK_STORE_H
#define __TRACK_STORE_H

#include <map>
#include <set>
#include <string>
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

  // Whether something was chosen for this song before
  bool HasSong(const Midi &midi);

  // How each hand is played ("left", "right", "single"), also when the user
  // only listens. In an ensemble a device keeps its part from song to song.
  typedef std::map<std::string, Track::Mode> Roles;
  Roles RolesOf(const Midi &midi, const std::vector<Track::Properties> &tracks);
  void ApplyRoles(const Midi &midi, const Roles &roles, std::vector<Track::Properties> &tracks);

  // Splits the hands as they were the last time, before Load
  void LoadSplit(Midi &midi);

  // Whether holding the piano's lowest key and pressing one of the next white
  // keys pauses, restarts or closes the song. On, unless it was turned off
  // for the song, as one that needs those keys together.
  bool PianoCommands(const Midi &midi);
  void SetPianoCommands(const Midi &midi, bool on);

  bool IsLearning(Track::Mode mode);
  bool IsPlayedByUser(Track::Mode mode);

  // The channels your notes are heard on, which a voice chosen on the
  // piano goes to: of each track you play or learn, and of the other hand
  // too if the hands are linked (SongInstrument::Linked). Not the drums'.
  std::set<int> PianoChannels(const Midi &midi, const std::vector<Track::Properties> &tracks);

  // The instrument of your part, for the piano to show: the right hand's
  // if you play it, or else of the first track you play; -1 for none
  int PartProgram(const Midi &midi, const std::vector<Track::Properties> &tracks);

  // Whether its notes are seen falling, in its color
  bool IsShown(Track::Mode mode);

  // Its color, if no other shown track has it, or else one none of them
  // has (if there's one left). Not of the track except.
  Track::TrackColor FreeColor(const std::vector<Track::Properties> &tracks, size_t except, Track::TrackColor preferred);

  // Songs can only be played on a piano. The computer's keyboard, the mouse and
  // touch are for Free Play.
  bool HasPiano(const MidiCommIn *in);
  void AssumePiano(bool assume);

  // What the user would play is played for them. Whether there was any.
  bool MakeAutomatic(std::vector<Track::Properties> &tracks);
};

#endif // __TRACK_STORE_H
