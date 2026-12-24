// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __SONG_REMOVAL_H
#define __SONG_REMOVAL_H

#include <string>
#include <vector>

// Removes songs of the user, with all that's kept of them
namespace SongRemoval {

  struct Plan {
    // To the trash: songs (or whole folders), their scores and sheet music
    std::vector<std::string> files;
    // The songs among them, also those in the folders
    std::vector<std::string> songs;

    // Whose practice, sections and tracks are forgotten, for all profiles
    std::vector<std::string> ids;
    int attempts = 0;
    long long practice_us = 0;

    // Other songs with the same notes, which need those
    std::vector<std::string> copies;

    bool Empty() const { return files.empty(); }
  };

  // Whole paths, of songs or folders in My Music. Others are left out, like
  // My Music itself. Looks for copies there and in the library.
  Plan Find(const std::vector<std::string> &paths, const std::string &library);

  // Says what couldn't be done, or nothing. If a song can't go to the trash,
  // nothing of it is forgotten.
  std::string Apply(const Plan &plan);
};

#endif // __SONG_REMOVAL_H
