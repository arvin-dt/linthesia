// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Progress.h"
#include "StringUtil.h"

#include <cstdint>
#include <cstdio>
#include <iostream>
#include <sqlite3.h>

using namespace std;

const long long AttemptRecorder::OnTimeWindow;

void AttemptRecorder::Start(const Attempt &info) {
  m_attempt = info;
  m_seen.clear();
  m_flawed.clear();
}

bool AttemptRecorder::Hit(const TranslatedNote &note, bool learning, long long offset, int speed) {
  if (!m_seen.insert(note).second) {
    m_attempt.replay_hits++;
    return false;
  }

  m_attempt.notes_hit++;
  m_attempt.speed_sum += speed;

  if (!learning || !m_flawed.count(note))
    m_attempt.notes_correct++;

  m_attempt.timing_error_us += (offset < 0 ? -offset : offset);
  if (offset < -OnTimeWindow)
    m_attempt.early++;
  else if (offset > OnTimeWindow)
    m_attempt.late++;
  else
    m_attempt.on_time++;

  return true;
}

bool AttemptRecorder::Miss(const TranslatedNote &note, int speed) {
  if (!m_seen.insert(note).second) {
    m_attempt.replay_misses++;
    return false;
  }

  m_attempt.notes_missed++;
  m_attempt.speed_sum += speed;
  return true;
}

void AttemptRecorder::Wrong(const vector<TranslatedNote> &expected, bool replay) {
  if (replay)
    m_attempt.replay_wrong++;
  else
    m_attempt.wrong_presses++;

  m_flawed.insert(expected.begin(), expected.end());
}

void AttemptRecorder::Wait(long long us, bool replay) {
  (replay ? m_attempt.replay_wait_us : m_attempt.wait_us) += us;
}

void AttemptRecorder::Practice(long long us, long long now) {
  m_attempt.practice_us += us;
  m_attempt.ended_at = now;
}

namespace Progress {

  static sqlite3 *db = 0;

  static bool Fail(const char *what) {
    cerr << "[WARNING] Progress: " << what << ": " << (db ? sqlite3_errmsg(db) : "not open") << endl;
    return false;
  }

  static bool Exec(const char *sql) {
    return sqlite3_exec(db, sql, 0, 0, 0) == SQLITE_OK || Fail("cannot update the database");
  }

  // A prepared statement, finalized when it goes out of scope
  class Statement {
  public:
    Statement(const char *sql) : m_stmt(0), m_index(0) {
      if (!db || sqlite3_prepare_v2(db, sql, -1, &m_stmt, 0) != SQLITE_OK)
        Fail("cannot prepare a query");
    }

    ~Statement() { sqlite3_finalize(m_stmt); }

    Statement &operator<<(const string &v) {
      sqlite3_bind_text(m_stmt, ++m_index, v.c_str(), -1, SQLITE_TRANSIENT);
      return *this;
    }

    Statement &operator<<(long long v) {
      sqlite3_bind_int64(m_stmt, ++m_index, v);
      return *this;
    }

    bool Row() { return m_stmt && sqlite3_step(m_stmt) == SQLITE_ROW; }
    bool Done() { return m_stmt && sqlite3_step(m_stmt) == SQLITE_DONE; }
    long long Int(int column) { return sqlite3_column_int64(m_stmt, column); }

    string Str(int column) {
      const unsigned char *s = sqlite3_column_text(m_stmt, column);
      return s ? reinterpret_cast<const char*>(s) : "";
    }

  private:
    Statement(const Statement&);
    Statement &operator=(const Statement&);

    sqlite3_stmt *m_stmt;
    int m_index;
  };

  const static char *Schema =
    "BEGIN IMMEDIATE;"
    "CREATE TABLE profiles ("
    " id INTEGER PRIMARY KEY,"
    " name TEXT NOT NULL UNIQUE COLLATE NOCASE);"
    "CREATE TABLE current_profile ("
    " one INTEGER PRIMARY KEY CHECK (one = 1),"
    " profile_id INTEGER NOT NULL REFERENCES profiles(id));"
    "CREATE TABLE attempts ("
    " id INTEGER PRIMARY KEY,"
    " profile_id INTEGER NOT NULL REFERENCES profiles(id),"
    " song_id TEXT NOT NULL, song_title TEXT NOT NULL,"
    " started_at INTEGER NOT NULL,"
    " hand TEXT NOT NULL, mode TEXT NOT NULL, tracks TEXT NOT NULL,"
    " speed INTEGER NOT NULL, completed INTEGER NOT NULL,"
    " notes_total INTEGER NOT NULL, notes_hit INTEGER NOT NULL,"
    " notes_missed INTEGER NOT NULL, notes_correct INTEGER NOT NULL,"
    " wrong_presses INTEGER NOT NULL,"
    " on_time INTEGER NOT NULL, early INTEGER NOT NULL, late INTEGER NOT NULL,"
    " timing_error_us INTEGER NOT NULL, wait_us INTEGER NOT NULL,"
    " replay_hits INTEGER NOT NULL, replay_misses INTEGER NOT NULL,"
    " replay_wrong INTEGER NOT NULL, replay_wait_us INTEGER NOT NULL);"
    "CREATE INDEX attempts_by_song ON attempts (profile_id, song_id, started_at);"
    "INSERT INTO profiles (id, name) VALUES (1, 'Player 1');"
    "INSERT INTO current_profile VALUES (1, 1);"
    "PRAGMA user_version = 1;"
    "COMMIT;";

  // Attempts from before this have no session, nor a known duration
  const static char *Upgrade2 =
    "BEGIN IMMEDIATE;"
    "CREATE TABLE sessions ("
    " id INTEGER PRIMARY KEY,"
    " profile_id INTEGER NOT NULL REFERENCES profiles(id),"
    " started_at INTEGER NOT NULL, ended_at INTEGER NOT NULL);"
    "CREATE INDEX sessions_by_time ON sessions (profile_id, started_at);"
    "ALTER TABLE attempts ADD COLUMN session_id INTEGER REFERENCES sessions(id);"
    "ALTER TABLE attempts ADD COLUMN practice_us INTEGER NOT NULL DEFAULT 0;"
    "ALTER TABLE attempts ADD COLUMN drill TEXT NOT NULL DEFAULT '';"
    "CREATE INDEX attempts_by_session ON attempts (session_id);"
    "PRAGMA user_version = 2;"
    "COMMIT;";

  bool Open(const string &path) {
    Close();

    if (path.empty() || sqlite3_open(path.c_str(), &db) != SQLITE_OK) {
      Fail("cannot open the database");
      Close();
      return false;
    }

    sqlite3_busy_timeout(db, 1000);

    long long version = -1;
    {
      Statement s("PRAGMA user_version");
      if (s.Row())
        version = s.Int(0);
    }

    bool ok = Exec("PRAGMA foreign_keys = ON");
    if (ok && version == 0) {
      ok = Exec(Schema);
      version = 1;
    }

    if (ok && version == 1) {
      ok = Exec(Upgrade2);
      version = 2;
    }

    // Without a new version: those from before this can go on using it, as
    // it's never needed
    if (ok && version == 2) {
      bool there = false;
      {
        Statement s("PRAGMA table_info(attempts)");
        while (s.Row())
          there = there || s.Str(1) == "ensemble";
      }
      ok = there || Exec("ALTER TABLE attempts ADD COLUMN ensemble TEXT NOT NULL DEFAULT ''");
    }

    if (!ok)
      sqlite3_exec(db, "ROLLBACK", 0, 0, 0);
    else if (version != 2) {
      // Made by a newer version: leave it alone
      cerr << "[WARNING] Progress: unknown database version " << version << endl;
      ok = false;
    }

    if (!ok)
      Close();

    return ok;
  }

  void Close() {
    sqlite3_close(db);
    db = 0;
  }

  bool IsOpen() {
    return db != 0;
  }

  vector<Profile> Profiles() {
    vector<Profile> result;
    if (!db)
      return result;

    Statement s("SELECT id, name FROM profiles ORDER BY name");
    while (s.Row()) {
      Profile p = { s.Int(0), s.Str(1) };
      result.push_back(p);
    }

    return result;
  }

  Profile Current() {
    Profile p = { 0, "" };
    if (!db)
      return p;

    Statement s("SELECT id, name FROM profiles WHERE id = (SELECT profile_id FROM current_profile)");
    if (s.Row()) {
      p.id = s.Int(0);
      p.name = s.Str(1);
    }

    return p;
  }

  bool Select(long long id) {
    if (!db)
      return false;

    Statement s("UPDATE current_profile SET profile_id = ?");
    s << id;
    return s.Done() || Fail("cannot select the profile");
  }

  static string Trim(const string &s) {
    const size_t first = s.find_first_not_of(" \t");
    if (first == string::npos)
      return "";
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
  }

  bool Create(const string &name) {
    if (!db || Trim(name).empty())
      return false;

    Statement s("INSERT INTO profiles (name) VALUES (?)");
    s << Trim(name);
    if (!s.Done())
      return false;

    return Select(sqlite3_last_insert_rowid(db));
  }

  bool Rename(long long id, const string &name) {
    if (!db || Trim(name).empty())
      return false;

    Statement s("UPDATE profiles SET name = ? WHERE id = ?");
    s << Trim(name) << id;
    return s.Done() && sqlite3_changes(db) == 1;
  }

  // The session the attempt belongs to, extended to include it. 0 if it fails.
  static long long SessionFor(long long profile, long long started, long long ended) {
    {
      Statement s("SELECT id FROM sessions WHERE profile_id = ? AND started_at <= ?"
                  " AND ended_at >= ? ORDER BY started_at DESC, id DESC LIMIT 1");
      s << profile << started << started - SessionBreak;
      if (s.Row()) {
        const long long id = s.Int(0);
        Statement u("UPDATE sessions SET ended_at = MAX(ended_at, ?) WHERE id = ?");
        u << ended << id;
        return u.Done() ? id : 0;
      }
    }

    Statement s("INSERT INTO sessions (profile_id, started_at, ended_at) VALUES (?,?,?)");
    s << profile << started << ended;
    return s.Done() ? sqlite3_last_insert_rowid(db) : 0;
  }

  static bool Insert(const Attempt &a, long long profile, long long session) {
    Statement s("INSERT INTO attempts (profile_id, song_id, song_title, started_at, hand, mode,"
                " tracks, speed, completed, notes_total, notes_hit, notes_missed, notes_correct,"
                " wrong_presses, on_time, early, late, timing_error_us, wait_us,"
                " replay_hits, replay_misses, replay_wrong, replay_wait_us,"
                " session_id, practice_us, drill, ensemble)"
                " VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    s << profile << a.song_id << a.song_title << a.started_at << a.hand << a.mode
      << a.tracks << (long long)a.Speed() << (long long)a.completed
      << (long long)a.notes_total << (long long)a.notes_hit << (long long)a.notes_missed
      << (long long)a.notes_correct << (long long)a.wrong_presses
      << (long long)a.on_time << (long long)a.early << (long long)a.late
      << a.timing_error_us << a.wait_us
      << (long long)a.replay_hits << (long long)a.replay_misses
      << (long long)a.replay_wrong << a.replay_wait_us
      << session << a.practice_us << a.drill << a.ensemble;
    return s.Done();
  }

  bool Save(const Attempt &a) {
    if (!db || !Exec("BEGIN IMMEDIATE"))
      return false;

    const long long profile = Current().id;
    const long long session = SessionFor(profile, a.started_at, max(a.started_at, a.ended_at));

    if (session && Insert(a, profile, session) && Exec("COMMIT"))
      return true;

    Fail("cannot save the attempt");
    sqlite3_exec(db, "ROLLBACK", 0, 0, 0);
    return false;
  }

  void History(const string &song_id, int &attempts, long long &practice_us) {
    if (!db)
      return;
    Statement s("SELECT COUNT(*), COALESCE(SUM(practice_us), 0) FROM attempts WHERE song_id = ?");
    s << song_id;
    if (s.Row()) {
      attempts += static_cast<int>(s.Int(0));
      practice_us += s.Int(1);
    }
  }

  bool Forget(const string &song_id) {
    // Without a database there's nothing to forget
    if (!db)
      return true;
    if (!Exec("BEGIN IMMEDIATE"))
      return false;

    bool ok;
    {
      // Attempts refer to their sessions, so they go first. Only sessions of this song.
      vector<long long> sessions;
      {
        Statement s("SELECT DISTINCT session_id FROM attempts WHERE song_id = ? AND session_id IS NOT NULL");
        s << song_id;
        while (s.Row())
          sessions.push_back(s.Int(0));
      }
      Statement a("DELETE FROM attempts WHERE song_id = ?");
      a << song_id;
      ok = a.Done();
      for (size_t i = 0; ok && i < sessions.size(); ++i) {
        Statement s("DELETE FROM sessions WHERE id = ? AND NOT EXISTS (SELECT 1 FROM attempts WHERE session_id = ?)");
        s << sessions[i] << sessions[i];
        ok = s.Done();
      }
    }
    if (ok && Exec("COMMIT"))
      return true;

    Fail("cannot forget a song");
    sqlite3_exec(db, "ROLLBACK", 0, 0, 0);
    return false;
  }

  void RenameSong(const string &song_id, const string &from, const string &to) {
    if (!db)
      return;
    Statement s("UPDATE attempts SET song_title = ? WHERE song_id = ? AND song_title = ?");
    s << to << song_id << from;
    s.Done();
  }

  string DrillType(const string &path) {
    vector<string> folders;
    istringstream in(path.substr(0, path.find_last_of('/') + 1));
    for (string name; getline(in, name, '/');)
      if (!name.empty())
        folders.push_back(name);

    for (size_t i = folders.size(); i-- > 0;) {
      if (StringLower(folders[i]) == "drills") {
        string type = (i + 1 < folders.size()) ? folders[i + 1] : "Drills";
        replace(type.begin(), type.end(), '_', ' ');
        return type;
      }
    }

    return "";
  }

  // SQL for the accuracy of an attempt, in %
  #define ACCURACY "(notes_correct * 100 / MAX(1, notes_hit + notes_missed))"

  // Midnight, some days before today
  static long long DayStart(int days_ago) {
    const time_t now = time(0);
    struct tm t = *localtime(&now);
    t.tm_mday -= days_ago;
    t.tm_hour = t.tm_min = t.tm_sec = 0;
    t.tm_isdst = -1;
    return static_cast<long long>(mktime(&t));
  }

  Summary Overall() {
    Summary r;
    if (!db)
      return r;

    const long long profile = Current().id;
    const long long week = DayStart(6);

    {
      Statement s("SELECT COUNT(*), SUM(completed), SUM(notes_hit + notes_missed), SUM(notes_correct),"
                  " SUM(practice_us),"
                  " SUM(CASE WHEN started_at >= ?1 THEN notes_hit + notes_missed ELSE 0 END),"
                  " SUM(CASE WHEN started_at >= ?1 THEN notes_correct ELSE 0 END),"
                  " SUM(CASE WHEN started_at >= ?1 THEN practice_us ELSE 0 END)"
                  " FROM attempts WHERE profile_id = ?2");
      s << week << profile;
      if (s.Row()) {
        r.attempts = s.Int(0);
        r.completed = s.Int(1);
        r.notes_played = s.Int(2);
        r.notes_correct = s.Int(3);
        r.practice_us = s.Int(4);
        r.week_played = s.Int(5);
        r.week_correct = s.Int(6);
        r.week_practice_us = s.Int(7);
      }
    }

    {
      Statement s("SELECT COUNT(*), SUM(ended_at - started_at), MAX(ended_at - started_at)"
                  " FROM sessions WHERE profile_id = ?");
      s << profile;
      if (s.Row()) {
        r.sessions = s.Int(0);
        r.session_seconds = s.Int(1);
        r.longest_session = s.Int(2);
      }
    }

    for (int drills = 0; drills < 2; ++drills) {
      const vector<Entry> songs = Songs(drills == 1);
      int learned = 0;
      for (size_t i = 0; i < songs.size(); ++i)
        learned += (songs[i].completed > 0 && songs[i].accuracy >= LearnedAccuracy);

      (drills ? r.drills : r.songs) = static_cast<int>(songs.size());
      (drills ? r.drills_learned : r.songs_learned) = learned;
    }

    for (int i = 13; i >= 0; --i) {
      Day day = { DayStart(i), 0 };
      Statement s("SELECT SUM(practice_us) FROM attempts WHERE profile_id = ?"
                  " AND started_at >= ? AND started_at < ?");
      s << profile << day.start << DayStart(i - 1);
      if (s.Row())
        day.practice_us = s.Int(0);
      r.days.push_back(day);
    }

    // Days are numbered, so that consecutive ones differ by one
    Statement s("SELECT DISTINCT CAST(julianday(date(started_at, 'unixepoch', 'localtime')) + 0.5 AS INTEGER),"
                " CAST(julianday(date('now', 'localtime')) + 0.5 AS INTEGER)"
                " FROM attempts WHERE profile_id = ? ORDER BY 1 DESC");
    s << profile;
    long long previous = 0;
    int run = 0;
    bool current = false;
    while (s.Row()) {
      const long long day = s.Int(0);
      if (run == 0)
        current = (s.Int(1) - day <= 1);  // today's practice may be yet to come
      else if (previous - day != 1) {
        current = false;
        run = 0;
      }

      ++run;
      previous = day;
      r.longest_streak = max(r.longest_streak, run);
      if (current)
        r.streak = run;
    }

    return r;
  }

  vector<Session> Sessions() {
    vector<Session> result;
    if (!db)
      return result;

    Statement s("SELECT s.id, s.started_at, s.ended_at, SUM(a.practice_us),"
                " COUNT(DISTINCT CASE WHEN a.drill = '' THEN a.song_id END),"
                " COUNT(DISTINCT CASE WHEN a.drill != '' THEN a.song_id END), COUNT(*)"
                " FROM sessions s JOIN attempts a ON a.session_id = s.id"
                " WHERE s.profile_id = ? GROUP BY s.id ORDER BY s.started_at DESC, s.id DESC");
    s << Current().id;
    while (s.Row()) {
      Session v = { s.Int(0), s.Int(1), s.Int(2), s.Int(3), (int)s.Int(4), (int)s.Int(5), (int)s.Int(6) };
      result.push_back(v);
    }

    return result;
  }

  static Entry ReadEntry(Statement &s) {
    Entry e;
    e.title = s.Str(0);
    e.drill = s.Str(1);
    e.hand = s.Str(2);
    e.mode = s.Str(3);
    e.speed = s.Int(4);
    e.attempts = s.Int(5);
    e.completed = s.Int(6);
    e.accuracy = s.Int(7);
    e.practice_us = s.Int(8);
    e.last_at = s.Int(9);
    e.song_id = s.Str(10);
    e.ensemble = s.Str(11);
    e.together = s.Int(12);
    return e;
  }

  vector<Entry> SessionEntries(long long session_id) {
    vector<Entry> result;
    if (!db)
      return result;

    Statement s("SELECT song_title, drill, hand, mode, speed, 1, completed, " ACCURACY ","
                " practice_us, started_at, song_id, ensemble, ensemble != '' FROM attempts"
                " WHERE session_id = ? AND profile_id = ? ORDER BY started_at, id");
    s << session_id << Current().id;
    while (s.Row())
      result.push_back(ReadEntry(s));

    return result;
  }

  vector<Entry> Songs(bool drills) {
    vector<Entry> result;
    if (!db)
      return result;

    // The latest attempt decides the title, and whether it's a drill. Until
    // one is completed, the best of the unfinished ones is shown.
    Statement s("SELECT l.song_title, l.drill, l.hand, l.mode, l.speed, t.attempts, t.completed,"
                " t.accuracy, t.practice, l.started_at, l.song_id, l.ensemble, t.together"
                " FROM (SELECT song_id, MAX(id) AS last_id, COUNT(*) AS attempts,"
                "   SUM(completed AND ensemble = '') AS completed, SUM(ensemble != '') AS together,"
                "   COALESCE(MAX(CASE WHEN completed AND ensemble = '' THEN " ACCURACY " END),"
                "            MAX(CASE WHEN ensemble = '' THEN " ACCURACY " END), MAX(" ACCURACY ")) AS accuracy,"
                "   SUM(practice_us) AS practice"
                "   FROM attempts WHERE profile_id = ? GROUP BY song_id) t"
                " JOIN attempts l ON l.id = t.last_id WHERE (l.drill != '') = ?"
                " ORDER BY l.started_at DESC, l.id DESC");
    s << Current().id << (long long)drills;
    while (s.Row())
      result.push_back(ReadEntry(s));

    return result;
  }

  // 64 bit FNV-1a
  static void Hash(uint64_t &h, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
      h ^= (v >> (i * 8)) & 0xFF;
      h *= 1099511628211ULL;
    }
  }

  string SongId(const TranslatedNoteSet &notes) {
    // The set's order includes the track, which depends on how
    // tracks were split, so only hash what is played
    multiset<pair<pair<long long, long long>, unsigned> > played;
    for (TranslatedNoteSet::const_iterator i = notes.begin(); i != notes.end(); ++i)
      played.insert(make_pair(make_pair((long long)i->start, (long long)i->end), i->note_id));

    uint64_t h = 14695981039346656037ULL;
    for (auto i = played.begin(); i != played.end(); ++i) {
      Hash(h, i->first.first);
      Hash(h, i->first.second);
      Hash(h, i->second);
    }

    char text[17];
    snprintf(text, sizeof(text), "%016llx", (unsigned long long)h);
    return text;
  }
};
