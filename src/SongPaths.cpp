// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "SongPaths.h"
#include "DataPaths.h"
#include "FileSelector.h"
#include "MyMusic.h"
#include "Progress.h"
#include "UserSettings.h"

#include "libmidi/Midi.h"
#include "libmidi/MidiUtil.h"

#include <glib.h>
#include <iostream>
#include <vector>

using namespace std;

namespace SongPaths {

  // Removed with the rest of a song by ProfileSettings::ForgetSong
  const static char *Group = "paths";

  static string FilePath() {
    return string(g_get_user_config_dir()) + "/linthesia/songs.ini";
  }

  static GKeyFile *Load() {
    GKeyFile *file = g_key_file_new();
    g_key_file_load_from_file(file, FilePath().c_str(), G_KEY_FILE_NONE, nullptr);
    return file;
  }

  static void Save(GKeyFile *file) {
    const string dir = string(g_get_user_config_dir()) + "/linthesia";
    g_mkdir_with_parents(dir.c_str(), 0700);
    GError *error = nullptr;
    if (!g_key_file_save_to_file(file, FilePath().c_str(), &error))
      cerr << "Could not save songs.ini: " << (error ? error->message : "") << endl;
    g_clear_error(&error);
  }

  void Remember(const string &song_id, const string &path) {
    if (song_id.empty() || path.empty())
      return;

    GKeyFile *file = Load();
    gchar *before = g_key_file_get_string(file, song_id.c_str(), Group, nullptr);
    if (!before || path != before) {
      g_key_file_set_string(file, song_id.c_str(), Group, path.c_str());
      Save(file);
    }
    g_free(before);
    g_key_file_free(file);
  }

  static bool IsFile(const string &path) {
    return g_file_test(path.c_str(), G_FILE_TEST_IS_REGULAR);
  }

  static bool SameSong(const string &path, const string &song_id) {
    try {
      return Progress::SongId(Midi::ReadFromFile(path).Notes()) == song_id;
    }
    catch (...) {
      return false;
    }
  }

  // A file called like the title, with the same notes
  static string Search(const string &dir, const string &song_id, const string &title, int depth) {
    GDir *d = g_dir_open(dir.c_str(), 0, nullptr);
    if (!d)
      return "";

    vector<string> folders;
    string found;
    while (const gchar *name = g_dir_read_name(d)) {
      const string path = dir + "/" + name;
      if (MyMusic::IsDirectory(path))
        folders.push_back(path);
      else if (MyMusic::IsMidiName(name) && FileSelector::TrimFilename(path) == title && SameSong(path, song_id)) {
        found = path;
        break;
      }
    }
    g_dir_close(d);

    for (size_t i = 0; found.empty() && depth > 0 && i < folders.size(); ++i)
      found = Search(folders[i], song_id, title, depth - 1);
    return found;
  }

  string Find(const string &song_id, const string &title) {
    GKeyFile *file = Load();
    gchar *kept = g_key_file_get_string(file, song_id.c_str(), Group, nullptr);
    string path = kept ? kept : "";
    g_free(kept);
    g_key_file_free(file);

    if (!path.empty() && IsFile(path))
      return path;

    for (const string &root : { MyMusic::Path(), UserSetting::Get(SONG_LIB_PATH_KEY, DataPaths::Music()), DataPaths::Music() }) {
      path = Search(root, song_id, title, 4);
      if (!path.empty()) {
        Remember(song_id, path);
        return path;
      }
    }
    return "";
  }

  void Renamed(const string &from, const string &to) {
    GKeyFile *file = Load();
    bool changed = false;

    gchar **ids = g_key_file_get_groups(file, nullptr);
    for (gchar **id = ids; id && *id; ++id) {
      gchar *kept = g_key_file_get_string(file, *id, Group, nullptr);
      const string path = kept ? kept : "";
      g_free(kept);

      // The song itself, or one in the folder
      if (path == from || path.compare(0, from.size() + 1, from + "/") == 0) {
        g_key_file_set_string(file, *id, Group, (to + path.substr(from.size())).c_str());
        changed = true;
      }
    }
    g_strfreev(ids);

    if (changed)
      Save(file);
    g_key_file_free(file);
  }
};
