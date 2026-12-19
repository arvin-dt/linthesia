// -*- mode: c++; coding: utf-8 -*-

// Linthesia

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
  std::string Schemas();

  // Moved with its files, so the paths it was built with don't count
  bool Relocated();
};

#endif // __DATA_PATHS_H
