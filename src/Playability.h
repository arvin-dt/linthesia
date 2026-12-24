// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __PLAYABILITY_H
#define __PLAYABILITY_H

#include <string>
#include <vector>

#include "libmidi/Midi.h"

// How hard a song is for two hands on a piano, as far as its notes tell
namespace Playability {

  struct Key {
    double start;  // seconds
    int note;
  };

  // Below a split that moves as the hands do. One for each key, which are sorted by time.
  std::vector<bool> LeftHand(const std::vector<Key> &keys);

  struct Grade {
    // Up to Harder they're those of the Learning songs
    enum Level { None, FirstSteps, VeryEasy, Easy, Medium, Hard, Harder, VeryHard, Expert };
    Level level = None;   // none if there's nothing for a piano

    // Of both hands. A chord is what a hand presses at once, also a single key.
    int chords = 0;
    int wide = 0;         // farther than most hands reach
    int crowded = 0;      // more keys than fingers
    int leaps = 0;        // far, with little time
    double speed = 0;     // chords in a second, of the busier hand in its busy parts
    double thickness = 0; // keys of a chord
    int different = 0;    // keys that are used at all
    double density = 0;   // keys in a second
    double black = 0;     // part of the keys
    double together = 0;  // part of the right hand's chords where the left one plays too
    double score = 0;     // what the level comes from
    bool guessed = false; // which hand plays what
    double seconds = 0;   // how long the song is, of one read from a file

    // Such as "wide chords", the worst first. None if there's nothing to say.
    std::vector<std::string> reasons;

    // Parts that can't be played as they're written
    bool Awkward() const;
  };

  const char *Name(Grade::Level level);

  // Like "Hard: fast, leaps". Empty without a level.
  std::string Text(const Grade &grade);

  Grade Find(const std::vector<std::vector<Key> > &hands);
  // Also one that changes to it. The game takes those as several instruments.
  bool IsPiano(const MidiTrack &track);

  // The hands if they're told apart, otherwise all that a piano plays
  std::vector<bool> PianoTracks(const Midi &midi);

  // Right and left, of what a piano plays. Guessed is whether the file doesn't tell them.
  std::vector<std::vector<Key> > Hands(const Midi &midi, bool *guessed = 0);
  Grade Find(const Midi &midi);

  // Of a song file. Read again only if it changed. Any thread can use it.
  Grade OfFile(const std::string &path);

  // Of one that was read anyway
  void Remember(const std::string &path, const Grade &grade);
};

#endif // __PLAYABILITY_H
