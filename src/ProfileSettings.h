// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __PROFILE_SETTINGS_H
#define __PROFILE_SETTINGS_H

#include <glib.h>
#include <string>

// Theme, color, font, size and volume belong to the current profile
namespace ProfileSettings {

  // Where to read a settings file from. Until a profile has its own,
  // it uses the ones from before there were profiles.
  std::string ReadPath(const std::string &filename);

  // The file of any profile, which may not exist
  std::string PathOf(long long profile, const std::string &filename);

  // Where to write it, in a directory that exists
  std::string WritePath(const std::string &filename);

  // For what each profile only has of its own. Reading
  // succeeds if there is no file yet, but not if it's damaged.
  bool ReadOwn(GKeyFile *file, const std::string &filename);
  bool WriteOwn(GKeyFile *file, const std::string &filename);

  // What all profiles keep of a song: its section, its tracks and where it is
  bool ForgetSong(const std::string &song_id);

  // Use the settings of the current profile, after it changed
  void Apply();

  // Both create a profile and select it. Return false if the name can't be used.
  bool CreateWithDefaults(const std::string &name);
  bool SaveAs(const std::string &name);
};

#endif // __PROFILE_SETTINGS_H
