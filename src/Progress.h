// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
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
  std::string drill;         // what kind of drill, empty for a song
  std::string ensemble;      // who else played it, empty if it was alone
  long long started_at = 0;  // Unix time
  long long ended_at = 0;    // when the user was last playing
  long long practice_us = 0; // without pauses, or being away from the keys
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

  // The user kept playing until now
  void Practice(long long us, long long now);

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

  // Saved for the current profile, as part of a session: attempts
  // that follow each other without a longer break than this one.
  const static long long SessionBreak = 30 * 60;
  bool Save(const Attempt &attempt);

  // What a file drills, like "Arpeggios" in Drills/Arpeggios/C_Major.mid.
  // Empty if it's a song.
  std::string DrillType(const std::string &path);

  // Everything below is about the current profile

  struct Session {
    long long id, started_at, ended_at, practice_us;
    int songs, drills, attempts;

    long long Length() const { return ended_at - started_at; }
  };

  // One try at a song, or everything done with it
  struct Entry {
    std::string title, drill, hand, mode;
    std::string song_id;
    int speed, attempts, completed;
    int accuracy;            // in %.  The best completed one, if there are many attempts
    long long practice_us, last_at;
    std::string ensemble;    // Who else played. Of many, the last one's.
    int together = 0;        // Attempts with others. They count as practice, but not
                             // for completing it or the best: nothing waits then.
  };

  struct Day {
    long long start;         // Unix time
    long long practice_us;
  };

  struct Summary {
    int sessions = 0, attempts = 0, completed = 0;
    int songs = 0, songs_learned = 0, drills = 0, drills_learned = 0;
    long long notes_played = 0, notes_correct = 0;
    long long week_played = 0, week_correct = 0;  // the last 7 days
    long long practice_us = 0, week_practice_us = 0, session_seconds = 0, longest_session = 0;
    int streak = 0, longest_streak = 0;           // days in a row
    std::vector<Day> days;                        // the last two weeks, today last
  };

  // A song is learned once it was completed with this accuracy
  const static int LearnedAccuracy = 90;

  Summary Overall();
  std::vector<Session> Sessions();                // latest first
  std::vector<Entry> SessionEntries(long long session_id);
  std::vector<Entry> Songs(bool drills);          // latest first

  // Depends on the notes only, so renaming a file keeps its history
  std::string SongId(const TranslatedNoteSet &notes);

  // Of all profiles. Adds to both.
  void History(const std::string &song_id, int &attempts, long long &practice_us);
  // Also the sessions that had nothing else
  bool Forget(const std::string &song_id);

  // Shows what was done with a song by its new name
  void RenameSong(const std::string &song_id, const std::string &from, const std::string &to);
};

#endif // __PROGRESS_H
