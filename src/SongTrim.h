// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __SONG_TRIM_H
#define __SONG_TRIM_H

#include <string>

#include "libmidi/Midi.h"

// Keeps only a part of a song of the user's, such as a recording that also
// caught the start of the next song. Notes that begin in it are kept whole.
// The file is kept as it was before the first trim, hidden beside it.
namespace SongTrim {

  // Why it can't be trimmed, or nothing
  std::string Why(const std::string &path);

  // To what's between two times of the song (as its notes have them).
  // Says why it couldn't, or nothing.
  std::string Trim(const std::string &path, const Midi &midi, microseconds_t from, microseconds_t to);

  // Where the song is kept as it was, and whether it is
  std::string Backup(const std::string &path);
  bool HasBackup(const std::string &path);

  // Back as it was before the first trim. Says why it couldn't, or nothing.
  std::string Restore(const std::string &path);
};

#endif // __SONG_TRIM_H
