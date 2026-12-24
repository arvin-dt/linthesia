// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __SHARED_STATE_H
#define __SHARED_STATE_H

#include <string>
#include <vector>

#include "TrackProperties.h"
#include "MidiComm.h"
#include "libmidi/Midi.h"
#include "DpmsThread.h"
#include "Keyboard.h"
#include "Progress.h"

struct SongStatistics {

  SongStatistics() :
    total_note_count(0),
    notes_user_could_have_played(0),
    speed_integral(0),
    notes_user_actually_played(0),
    stray_notes(0),
    total_notes_user_pressed(0),
    longest_combo(0),
    score(0),
    left_score(0),
    right_score(0),
    best_streak(0),
    longest_streak(0),
    saved(false) {
  }

  int total_note_count;

  int notes_user_could_have_played;
  long speed_integral;

  int notes_user_actually_played;

  int stray_notes;
  int total_notes_user_pressed;

  int longest_combo;
  double score;

  // What each hand added to it, and the moments played right in a row (see Streak)
  double left_score, right_score;
  int best_streak;     // clean, without a slip
  int longest_streak;  // slips forgiven by saves

  // In whole points, where the hands add up to the score
  int Points() const { return static_cast<int>(score); }
  int LeftPoints() const { return static_cast<int>(left_score); }
  int RightPoints() const { return Points() - LeftPoints(); }

  // Played with others, see Ensemble: they have results too
  bool together = false;

  // Detailed results of the attempt, and whether they were saved
  Attempt attempt;
  bool saved;
};

// Samples of a song (or of a track) stop after a few seconds
const static microseconds_t SampleLength = 8000000;

// Part of a song to focus on, in whole bars (counted from 0, both included).
// Kept while the tracks of the song are being changed.
struct Section {
  bool active = false;
  size_t first = 0, last = 0;
  bool repeat = true;

  // Chosen by the measures of the sheet music, which may begin anywhere. The
  // bars are then only those that they are in.
  int measures = 0;
  microseconds_t start = 0, end = 0;

  // The song opens with it next time (see SectionStore)
  bool remember = false;

  // Whose remembered section was looked up, or -1 if none was yet
  long long profile = -1;
};

struct SharedState {

  SharedState() :
    midi(0),
    midi_out(0),
    midi_in(0),
    dpms_thread(0),
    song_speed(100),
    base_volume(1),
    keyboard()
    {}

  Midi *midi;
  MidiCommOut *midi_out;
  MidiCommIn *midi_in;
  DpmsThread *dpms_thread;

  SongStatistics stats;

  int song_speed;
  double base_volume;

  std::vector<Track::Properties> track_properties;
  std::string song_title;
  std::string song_path;
  std::string song_drill;  // see Progress::DrillType
  Section section;

  // Started by Play in the library, so that's where it goes back to
  bool from_library = false;
  // Or a part of it, by the Learn page
  bool from_learn = false;
  // The songs of a playlist still to come, the next first. Left by going back to the library.
  std::vector<std::string> queue;
  std::string queue_name;
  Keyboard keyboard;
};

#endif // __SHARED_STATE_H
