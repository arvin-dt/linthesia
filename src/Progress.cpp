// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "Progress.h"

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
      if (!ok)
        sqlite3_exec(db, "ROLLBACK", 0, 0, 0);
    }
    else if (version != 1) {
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

  bool Save(const Attempt &a) {
    if (!db)
      return false;

    Statement s("INSERT INTO attempts (profile_id, song_id, song_title, started_at, hand, mode,"
                " tracks, speed, completed, notes_total, notes_hit, notes_missed, notes_correct,"
                " wrong_presses, on_time, early, late, timing_error_us, wait_us,"
                " replay_hits, replay_misses, replay_wrong, replay_wait_us)"
                " VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    s << Current().id << a.song_id << a.song_title << a.started_at << a.hand << a.mode
      << a.tracks << (long long)a.Speed() << (long long)a.completed
      << (long long)a.notes_total << (long long)a.notes_hit << (long long)a.notes_missed
      << (long long)a.notes_correct << (long long)a.wrong_presses
      << (long long)a.on_time << (long long)a.early << (long long)a.late
      << a.timing_error_us << a.wait_us
      << (long long)a.replay_hits << (long long)a.replay_misses
      << (long long)a.replay_wrong << a.replay_wait_us;
    return s.Done() || Fail("cannot save the attempt");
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
