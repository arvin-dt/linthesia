// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __PROFILE_SETTINGS_H
#define __PROFILE_SETTINGS_H

#include <string>

// Theme, color, font, size and volume belong to the current profile
namespace ProfileSettings {

  // Where to read a settings file from. Until a profile has its own,
  // it uses the ones from before there were profiles.
  std::string ReadPath(const std::string &filename);

  // Where to write it, in a directory that exists
  std::string WritePath(const std::string &filename);

  // Use the settings of the current profile, after it changed
  void Apply();

  // Both create a profile and select it. Return false if the name can't be used.
  bool CreateWithDefaults(const std::string &name);
  bool SaveAs(const std::string &name);
};

#endif // __PROFILE_SETTINGS_H
