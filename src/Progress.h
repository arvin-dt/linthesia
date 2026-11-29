// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __PROGRESS_H
#define __PROGRESS_H

#include <set>
#include <string>
#include <vector>

#include "libmidi/Note.h"

// Everything measured in one attempt at a song.  Only the first time a note
// comes up counts; repeats of it (retries, going back) are kept apart.
struct Attempt {
  std::string song_id, song_title, hand, mode, tracks;
  long long started_at = 0;  // Unix time
  bool completed = false;

  int notes_total = 0;       // what the user was asked to play
  int notes_hit = 0;
  int notes_missed = 0;
  int notes_correct = 0;     // hit and, if Learning, without a wrong press first
  int wrong_presses = 0;
  int on_time = 0, early = 0, late = 0;
  long long timing_error_us = 0;  // sum of the distances from the exact time
  long long wait_us = 0;          // time the song stood still
  long long speed_sum = 0;

  int replay_hits = 0, replay_misses = 0, replay_wrong = 0;
  long long replay_wait_us = 0;

  int Played() const { return notes_hit + notes_missed; }
  int Speed() const { return Played() ? static_cast<int>(speed_sum / Played()) : 0; }
};

class AttemptRecorder {
public:
  // Presses this close to the exact time are neither early nor late
  static const long long OnTimeWindow = 50000;

  void Start(const Attempt &info);

  // Both return true the first time the note comes up.
  // offset is real time, negative if early.
  bool Hit(const TranslatedNote &note, bool learning, long long offset, int speed);
  bool Miss(const TranslatedNote &note, int speed);

  // expected: the Learning notes the user should have pressed instead
  void Wrong(const std::vector<TranslatedNote> &expected, bool replay);
  void Wait(long long us, bool replay);

  const Attempt &Get() const { return m_attempt; }

private:
  Attempt m_attempt;
  TranslatedNoteSet m_seen;
  TranslatedNoteSet m_flawed;
};

// Profiles and saved attempts
namespace Progress {

  struct Profile {
    long long id;
    std::string name;
  };

  // Creates or upgrades the tables.  Without a usable
  // database the game still works, but saves nothing.
  bool Open(const std::string &path);
  void Close();
  bool IsOpen();

  std::vector<Profile> Profiles();
  Profile Current();
  bool Select(long long id);

  // Fail if the name is empty or taken.  Create also selects the profile.
  bool Create(const std::string &name);
  bool Rename(long long id, const std::string &name);

  // Saved for the current profile
  bool Save(const Attempt &attempt);

  // Depends on the notes only, so renaming a file keeps its history
  std::string SongId(const TranslatedNoteSet &notes);
};

#endif // __PROGRESS_H
