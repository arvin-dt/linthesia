// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Uploads.h"
#include "MyMusic.h"
#include "StringUtil.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <mutex>
#include <unistd.h>

#include <glib.h>
#include <glib/gstdio.h>

using namespace std;

namespace Uploads {

  const static size_t MaxKept = 500;

  static const char *Keys[] = { "waiting", "working", "added", "there", "check", "failed", "missing", "interrupted", "cancelled" };
  static const char *Names[] = { "Waiting", "Reading...", "Added", "Already there", "Added, to check",
                                 "Not added", "Not added", "Interrupted", "Cancelled" };

  static const char *Origins[] = { "", "midi", "score", "photo", "piano", "cover", "easy", "matched", "fuller" };

  static mutex &Lock() {
    static mutex *lock = new mutex;
    return *lock;
  }
  static atomic<unsigned> s_version(1);

  const char *Name(Status status) { return Names[status]; }
  unsigned Version() { return s_version; }

  string OriginText(const Entry &e) {
    switch (e.origin) {
    case Score: return "From a score";
    case Photo: return "From a photo";
    case Piano: return "From audio: piano";
    case Cover: return "From audio: piano cover";
    case Simpler: return "Simpler version of a song";
    case Fuller: return "Fuller version of a song";
    case Matched: return "A song as it's played in a recording";
    case Midi: return "";
    case Unknown: break;
    }
    return MyMusic::IsAudioName(e.source) ? "From audio" : MyMusic::IsPhotoName(e.source) ? "From a photo" :
           MyMusic::IsScoreName(e.source) ? "From a score" : "";
  }

  static string FilePath() {
    const string folder = string(g_get_user_data_dir()) + "/linthesia";
    g_mkdir_with_parents(folder.c_str(), 0700);
    return folder + "/uploads.ini";
  }

  static string Relative(const string &path) {
    const string music = MyMusic::Path() + "/";
    return path.compare(0, music.size(), music) == 0 ? path.substr(music.size()) : "";
  }

  // Text as it is, though GLib only keeps UTF-8
  static string Valid(const string &text) {
    gchar *valid = g_utf8_make_valid(text.c_str(), -1);
    const string result = valid;
    g_free(valid);
    return result;
  }

  static string Get(GKeyFile *file, const string &id, const char *key) {
    gchar *value = g_key_file_get_string(file, id.c_str(), key, 0);
    const string result = value ? value : "";
    g_free(value);
    return result;
  }

  static bool Alive(long pid) { return pid > 0 && (kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM); }

  // With the lock
  static vector<Entry> Read(vector<long> &pids) {
    vector<Entry> entries;
    GKeyFile *file = g_key_file_new();
    if (g_key_file_load_from_file(file, FilePath().c_str(), G_KEY_FILE_NONE, 0)) {
      gchar **groups = g_key_file_get_groups(file, 0);
      for (gchar **g = groups; *g; ++g) {
        Entry e;
        e.id = *g;
        e.source = Get(file, e.id, "source");
        e.note = Get(file, e.id, "note");
        e.when = static_cast<time_t>(g_key_file_get_int64(file, *g, "when", 0));
        const string status = Get(file, e.id, "status");
        for (int i = Waiting; i <= Cancelled; ++i)
          if (status == Keys[i])
            e.status = static_cast<Status>(i);

        const string origin = Get(file, e.id, "origin");
        for (int i = Unknown; i <= Fuller; ++i)
          if (origin == Origins[i])
            e.origin = static_cast<Origin>(i);

        gsize count = 0;
        gchar **songs = g_key_file_get_string_list(file, *g, "songs", &count, 0);
        for (gsize i = 0; i < count; ++i)
          e.songs.push_back(songs[i]);
        g_strfreev(songs);

        const long pid = static_cast<long>(g_key_file_get_int64(file, *g, "pid", 0));
        if (e.Active() && !Alive(pid))
          e.status = Interrupted;
        entries.push_back(e);
        pids.push_back(pid);
      }
      g_strfreev(groups);
    }
    g_key_file_free(file);
    return entries;
  }

  static void Write(const vector<Entry> &entries, const vector<long> &pids) {
    GKeyFile *file = g_key_file_new();
    const size_t first = entries.size() > MaxKept ? entries.size() - MaxKept : 0;
    for (size_t i = first; i < entries.size(); ++i) {
      const Entry &e = entries[i];
      const char *id = e.id.c_str();
      g_key_file_set_string(file, id, "source", Valid(e.source).c_str());
      g_key_file_set_string(file, id, "note", Valid(e.note).c_str());
      g_key_file_set_string(file, id, "status", Keys[e.status]);
      if (e.origin != Unknown)
        g_key_file_set_string(file, id, "origin", Origins[e.origin]);
      g_key_file_set_int64(file, id, "when", static_cast<gint64>(e.when));
      g_key_file_set_int64(file, id, "pid", pids[i]);
      vector<const gchar *> songs;
      for (const string &s : e.songs)
        if (g_utf8_validate(s.c_str(), -1, 0))
          songs.push_back(s.c_str());
      if (!songs.empty())
        g_key_file_set_string_list(file, id, "songs", songs.data(), songs.size());
    }
    g_key_file_save_to_file(file, FilePath().c_str(), 0);
    g_key_file_free(file);
    ++s_version;
  }

  // A song that was just written there, or moved there, is no other entry's: what
  // those had there before was gone already. Those that found it there already keep it.
  static void Claim(vector<Entry> &entries, const string &id, const vector<string> &songs) {
    for (Entry &e : entries) {
      if (e.id == id || e.status == AlreadyThere)
        continue;
      e.songs.erase(remove_if(e.songs.begin(), e.songs.end(), [&](const string &s) {
        return any_of(songs.begin(), songs.end(), [&](const string &mine) {
          return s == mine || s.compare(0, mine.size() + 1, mine + "/") == 0;
        });
      }), e.songs.end());
    }
  }

  static bool Writes(Status status) {
    return status == Added || status == Check;
  }

  static void Set(Entry &e, Status status, const string &note, const vector<string> &paths) {
    e.status = status;
    e.note = note;
    e.songs.clear();
    for (const string &p : paths)
      if (!Relative(p).empty())
        e.songs.push_back(Relative(p));
  }

  string Add(const string &source, Status status, const string &note, const vector<string> &paths, Origin origin) {
    static atomic<unsigned> count(0);
    lock_guard<mutex> guard(Lock());
    vector<long> pids;
    vector<Entry> entries = Read(pids);
    Entry e;
    e.id = STRING(time(0) << "-" << getpid() << "-" << ++count);
    e.when = time(0);
    e.source = source;
    e.origin = origin;
    Set(e, status, note, paths);
    if (Writes(status))
      Claim(entries, e.id, e.songs);
    entries.push_back(e);
    pids.push_back(getpid());
    Write(entries, pids);
    return e.id;
  }

  void Update(const string &id, Status status, const string &note, const vector<string> &paths) {
    lock_guard<mutex> guard(Lock());
    vector<long> pids;
    vector<Entry> entries = Read(pids);
    for (Entry &e : entries)
      if (e.id == id) {
        Set(e, status, note, paths);
        if (Writes(status))
          Claim(entries, e.id, e.songs);
        Write(entries, pids);
        return;
      }
  }

  vector<Entry> List() {
    lock_guard<mutex> guard(Lock());
    vector<long> pids;
    vector<Entry> entries = Read(pids);
    reverse(entries.begin(), entries.end());
    return entries;
  }

  bool Of(const string &path, Entry &entry) {
    const string song = Relative(path);
    if (song.empty())
      return false;
    for (const Entry &e : List())
      // That it was there already says nothing new about it
      if (e.status != AlreadyThere && find(e.songs.begin(), e.songs.end(), song) != e.songs.end()) {
        entry = e;
        return true;
      }
    return false;
  }

  void Renamed(const string &from, const string &to) {
    const string old_path = Relative(from), new_path = Relative(to);
    if (old_path.empty() || new_path.empty())
      return;

    lock_guard<mutex> guard(Lock());
    vector<long> pids;
    vector<Entry> entries = Read(pids);
    // Whatever was listed by the new name was gone already, or it couldn't have been renamed so
    for (Entry &e : entries)
      e.songs.erase(remove_if(e.songs.begin(), e.songs.end(), [&](const string &s) {
        return s == new_path || s.compare(0, new_path.size() + 1, new_path + "/") == 0;
      }), e.songs.end());
    bool changed = true;
    for (Entry &e : entries)
      for (string &s : e.songs)
        if (s == old_path || s.compare(0, old_path.size() + 1, old_path + "/") == 0) {
          s = new_path + s.substr(old_path.size());
          changed = true;
        }
    if (changed)
      Write(entries, pids);
  }

  bool Replaced(const Entry &entry) {
    for (const Entry &e : List())
      if (e.id != entry.id && e.when >= entry.when && e.status != AlreadyThere && !(e.when == entry.when && e.id < entry.id))
        for (const string &s : e.songs)
          if (find(entry.songs.begin(), entry.songs.end(), s) != entry.songs.end())
            return true;
    return false;
  }

  void Removed(const vector<string> &paths) {
    lock_guard<mutex> guard(Lock());
    vector<long> pids, kept_pids;
    vector<Entry> entries = Read(pids), kept;
    for (size_t i = 0; i < entries.size(); ++i) {
      Entry &e = entries[i];
      const size_t before = e.songs.size();
      e.songs.erase(remove_if(e.songs.begin(), e.songs.end(), [&](const string &s) {
        return any_of(paths.begin(), paths.end(), [&](const string &p) {
          const string gone = Relative(p);
          return !gone.empty() && (s == gone || s.compare(0, gone.size() + 1, gone + "/") == 0);
        });
      }), e.songs.end());
      if (e.Active() || !e.songs.empty() || before == 0) {
        kept.push_back(e);
        kept_pids.push_back(pids[i]);
      }
    }
    Write(kept, kept_pids);
  }

  void Remove(const string &id) {
    lock_guard<mutex> guard(Lock());
    vector<long> pids;
    vector<Entry> entries = Read(pids);
    for (size_t i = 0; i < entries.size(); ++i)
      if (entries[i].id == id && !entries[i].Active()) {
        entries.erase(entries.begin() + i);
        pids.erase(pids.begin() + i);
        Write(entries, pids);
        return;
      }
  }

  void Clear() {
    lock_guard<mutex> guard(Lock());
    vector<long> pids, kept_pids;
    vector<Entry> entries = Read(pids), kept;
    for (size_t i = 0; i < entries.size(); ++i)
      if (entries[i].Active()) {
        kept.push_back(entries[i]);
        kept_pids.push_back(pids[i]);
      }
    Write(kept, kept_pids);
  }
};
