// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Playlists.h"

#include <glib.h>
#include <glib/gstdio.h>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>

using namespace std;

namespace Playlists {

  // Each playlist is a group, with its songs in one key
  const static char *Key = "songs";
  const static size_t MaxNameLength = 40;

  static string FilePath() {
    return string(g_get_user_config_dir()) + "/linthesia/playlists.ini";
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
      cerr << "Could not save playlists.ini: " << (error ? error->message : "") << endl;
    g_clear_error(&error);
  }

  static vector<string> Read(GKeyFile *file, const string &name) {
    vector<string> songs;
    gchar **list = g_key_file_get_string_list(file, name.c_str(), Key, nullptr, nullptr);
    for (gchar **s = list; s && *s; ++s)
      songs.push_back(*s);
    g_strfreev(list);
    return songs;
  }

  static void Write(GKeyFile *file, const string &name, const vector<string> &songs) {
    vector<const gchar *> list;
    for (const string &s : songs)
      list.push_back(s.c_str());
    g_key_file_set_string_list(file, name.c_str(), Key, list.data(), list.size());
  }

  vector<string> Names() {
    GKeyFile *file = Load();
    vector<string> names;
    gchar **groups = g_key_file_get_groups(file, nullptr);
    for (gchar **g = groups; g && *g; ++g)
      names.push_back(*g);
    g_strfreev(groups);
    g_key_file_free(file);

    sort(names.begin(), names.end(), [](const string &a, const string &b) {
      gchar *x = g_utf8_casefold(a.c_str(), -1), *y = g_utf8_casefold(b.c_str(), -1);
      const bool less = g_utf8_collate(x, y) < 0;
      g_free(x);
      g_free(y);
      return less;
    });
    return names;
  }

  vector<string> Songs(const string &name) {
    GKeyFile *file = Load();
    vector<string> songs = Read(file, name);
    g_key_file_free(file);

    songs.erase(remove_if(songs.begin(), songs.end(), [](const string &path) {
      return !g_file_test(path.c_str(), G_FILE_TEST_IS_REGULAR);
    }), songs.end());
    return songs;
  }

  bool Contains(const string &name, const string &path) {
    const vector<string> songs = Songs(name);
    return find(songs.begin(), songs.end(), path) != songs.end();
  }

  string Check(const string &name) {
    if (name.find_first_not_of(' ') == string::npos)
      return "Type a name for the playlist";
    if (name.find_first_of("[]") != string::npos)
      return "A name can't have [ or ]";
    if (g_utf8_strlen(name.c_str(), -1) > static_cast<glong>(MaxNameLength))
      return "That name is too long";
    return "";
  }

  bool Add(const string &name, const string &path) {
    if (!Check(name).empty() || path.empty())
      return false;

    GKeyFile *file = Load();
    vector<string> songs = Read(file, name);
    if (find(songs.begin(), songs.end(), path) == songs.end()) {
      songs.push_back(path);
      Write(file, name, songs);
      Save(file);
    }
    g_key_file_free(file);
    return true;
  }

  void Remove(const string &name, const string &path) {
    GKeyFile *file = Load();
    vector<string> songs = Read(file, name);
    const auto end = remove(songs.begin(), songs.end(), path);
    if (end != songs.end()) {
      songs.erase(end, songs.end());
      // An empty one is kept, until it's deleted
      Write(file, name, songs);
      Save(file);
    }
    g_key_file_free(file);
  }

  void Delete(const string &name) {
    GKeyFile *file = Load();
    if (g_key_file_remove_group(file, name.c_str(), nullptr))
      Save(file);
    g_key_file_free(file);
  }

  void Renamed(const string &from, const string &to) {
    GKeyFile *file = Load();
    bool changed = false;

    gchar **groups = g_key_file_get_groups(file, nullptr);
    for (gchar **g = groups; g && *g; ++g) {
      vector<string> songs = Read(file, *g);
      bool here = false;
      for (string &path : songs)
        // The song itself, or one in the folder
        if (path == from || path.compare(0, from.size() + 1, from + "/") == 0) {
          path = to + path.substr(from.size());
          here = true;
        }
      if (here) {
        Write(file, *g, songs);
        changed = true;
      }
    }
    g_strfreev(groups);

    if (changed)
      Save(file);
    g_key_file_free(file);
  }

  // Of the playlist, as a file name
  static string FolderName(const string &name) {
    string result = name;
    for (char &c : result)
      if (c == '/' || c == '\\')
        c = '-';
    if (!result.empty() && result[0] == '.')
      result[0] = '_';
    return result;
  }

  static bool IsExported(const string &file) {
    const size_t dot = file.find_last_of('.');
    if (dot == string::npos)
      return false;
    gchar *ext = g_ascii_strdown(file.c_str() + dot, -1);
    const string e = ext;
    g_free(ext);
    return e == ".mid" || e == ".midi" || e == ".m3u";
  }

  string Export(const string &name, string &folder) {
    const vector<string> songs = Songs(name);
    if (songs.empty())
      return "The playlist " + name + " has no songs";

    const char *music = g_get_user_special_dir(G_USER_DIRECTORY_MUSIC);
    folder = (music ? string(music) : string(g_get_home_dir()) + "/Music") + "/Linthesia Playlists/" + FolderName(name);
    if (g_mkdir_with_parents(folder.c_str(), 0755) != 0)
      return "The folder " + folder + " can't be made";

    // What was exported before, as the songs may have changed
    if (GDir *d = g_dir_open(folder.c_str(), 0, nullptr)) {
      vector<string> old;
      while (const gchar *file = g_dir_read_name(d))
        if (IsExported(file))
          old.push_back(folder + "/" + file);
      g_dir_close(d);
      for (const string &path : old)
        g_remove(path.c_str());
    }

    ofstream list(folder + "/" + FolderName(name) + ".m3u");
    list << "#EXTM3U\n";
    const int digits = songs.size() >= 100 ? 3 : 2;
    for (size_t i = 0; i < songs.size(); ++i) {
      const string base = songs[i].substr(songs[i].find_last_of('/') + 1);
      char number[8];
      snprintf(number, sizeof(number), "%0*d", digits, static_cast<int>(i + 1));
      const string file = string(number) + " - " + base;

      ifstream in(songs[i], ios::binary);
      ofstream out(folder + "/" + file, ios::binary);
      out << in.rdbuf();
      if (!in || !out)
        return "The song " + base + " couldn't be copied";

      list << "#EXTINF:-1," << base.substr(0, base.find_last_of('.')) << "\n" << file << "\n";
    }
    return list ? "" : "The playlist file couldn't be written";
  }
};
