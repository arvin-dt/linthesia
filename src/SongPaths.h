// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __SONG_PATHS_H
#define __SONG_PATHS_H

#include <string>

// Where the file of a song is, by its notes (Progress::SongId), so that what
// was played can be played again. The same for every profile.
namespace SongPaths {

  // When it's opened
  void Remember(const std::string &song_id, const std::string &path);

  // Empty if it isn't known, or isn't there any more. Songs from before this
  // was kept are looked for in the library, by their title.
  std::string Find(const std::string &song_id, const std::string &title);

  // A song or a folder that was renamed or moved
  void Renamed(const std::string &from, const std::string &to);
};

#endif // __SONG_PATHS_H
