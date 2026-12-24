// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __HAND_EDIT_H
#define __HAND_EDIT_H

#include <string>

#include "libmidi/Midi.h"

// Gives notes of a song to the other hand, in its file. For songs of the user's
// whose file has a track for each hand, such as those read from recordings.
// The file is kept as it was before the first change, hidden beside it.
namespace HandEdit {

  // Why notes of it can't be given to the other hand, or nothing
  std::string Why(const Midi &midi, const std::string &path);

  // The track of the other hand, or -1
  int OtherHand(const Midi &midi, size_t track);

  // Moves a note of the song as it was read to another track. Says why it couldn't, or nothing.
  std::string Move(const std::string &path, const Midi &midi, const TranslatedNote &note, size_t to);

  // Where the song is kept as it was, and whether it is
  std::string Backup(const std::string &path);
  bool HasBackup(const std::string &path);

  // Back as it was before the first change. Says why it couldn't, or nothing.
  std::string Restore(const std::string &path);
};

#endif // __HAND_EDIT_H
