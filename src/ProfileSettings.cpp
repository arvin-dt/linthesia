// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "ProfileSettings.h"
#include "Appearance.h"
#include "CompatibleSystem.h"
#include "Progress.h"
#include "StringUtil.h"
#include "VolumeSlider.h"

#include <iostream>
#include <vector>

using namespace std;

namespace ProfileSettings {

  static string BaseDir() {
    return string(g_get_user_config_dir()) + "/linthesia";
  }

  static string Dir(long long id) {
    return id > 0 ? STRING(BaseDir() << "/profiles/" << id) : BaseDir();
  }

  static string Dir() { return Dir(Progress::Current().id); }

  string PathOf(long long profile, const string &filename) {
    return Dir(profile) + "/" + filename;
  }

  string ReadPath(const string &filename) {
    const string own = Dir() + "/" + filename;
    if (g_file_test(own.c_str(), G_FILE_TEST_EXISTS))
      return own;

    return BaseDir() + "/" + filename;
  }

  string WritePath(const string &filename) {
    const string dir = Dir();
    g_mkdir_with_parents(dir.c_str(), 0700);
    return dir + "/" + filename;
  }

  bool ReadOwn(GKeyFile *file, const string &filename) {
    GError *error = nullptr;
    const bool ok = g_key_file_load_from_file(file, WritePath(filename).c_str(), G_KEY_FILE_NONE, &error) ||
                    g_error_matches(error, G_FILE_ERROR, G_FILE_ERROR_NOENT);
    if (!ok)
      cerr << "Could not read " << filename << ": " << (error ? error->message : "") << endl;

    g_clear_error(&error);
    return ok;
  }

  bool WriteOwn(GKeyFile *file, const string &filename) {
    GError *error = nullptr;
    const bool ok = g_key_file_save_to_file(file, WritePath(filename).c_str(), &error);
    if (!ok)
      cerr << "Could not save " << filename << ": " << (error ? error->message : "") << endl;

    g_clear_error(&error);
    return ok;
  }

  static bool ForgetIn(const string &path, const string &song_id) {
    GKeyFile *file = g_key_file_new();
    bool ok = true;
    // A file that's damaged isn't replaced, and has nothing that's used
    if (g_key_file_load_from_file(file, path.c_str(), G_KEY_FILE_KEEP_COMMENTS, 0) &&
        g_key_file_remove_group(file, song_id.c_str(), 0))
      ok = g_key_file_save_to_file(file, path.c_str(), 0);
    g_key_file_free(file);
    return ok;
  }

  bool ForgetSong(const string &song_id) {
    vector<string> dirs(1, BaseDir());
    if (GDir *dir = g_dir_open((BaseDir() + "/profiles").c_str(), 0, 0)) {
      while (const gchar *name = g_dir_read_name(dir))
        dirs.push_back(BaseDir() + "/profiles/" + name);
      g_dir_close(dir);
    }
    bool ok = true;
    for (const string &d : dirs)
      for (const char *name : { "sections.ini", "tracks.ini", "songs.ini" })
        ok = ForgetIn(d + "/" + name, song_id) && ok;
    return ok;
  }

  void Apply() {
    Appearance::LoadScale();
    Appearance::Reload();
    Compatible::RequestLayout();
  }

  bool CreateWithDefaults(const string &name) {
    if (!Progress::Create(name))
      return false;

    Appearance::Reset();
    Appearance::Save();
    VolumeSlider::Save(1.0);
    Compatible::RequestLayout();
    return true;
  }

  bool SaveAs(const string &name) {
    const double volume = VolumeSlider::Load();
    if (!Progress::Create(name))
      return false;

    Appearance::Save();
    VolumeSlider::Save(volume);
    return true;
  }
};
