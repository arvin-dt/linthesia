// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __DATA_PATHS_H
#define __DATA_PATHS_H

#include <string>

// Where the game's own files are. Beside the program when it was moved
// together with them (an AppImage, or Linthesia.app), otherwise where
// make install put them.
namespace DataPaths {
  std::string Graphics();
  std::string Music();
  // The sheet music made for those songs, which may not be there.
  // LINTHESIA_SHEETS can name another folder.
  std::string Sheets();

  // Moved with its files, so the paths it was built with don't count
  bool Relocated();
};

#endif // __DATA_PATHS_H
