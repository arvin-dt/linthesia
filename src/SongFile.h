// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __SONG_FILE_H
#define __SONG_FILE_H

#include <string>
#include <vector>

// A MIDI file as its events, to change songs of the user's in place
// (see HandEdit and SongTrim). Every other event is kept as it was.
namespace SongFile {

  struct Event {
    unsigned long pulse;
    std::string bytes;  // with its status, never a running one
  };

  struct File {
    unsigned short format = 1, division = 480;
    std::vector<std::vector<Event> > tracks;
  };

  // Of the file's bytes. False if it's not one that can be changed.
  bool Read(const std::string &data, File &file);
  bool ReadFile(const std::string &path, File &file);
  std::string Write(const File &file);

  // Where a note begins, and where it ends (also a note on of no velocity)
  bool IsOn(const Event &e);
  bool IsOff(const Event &e);

  // Replaces a file, so that it's either all old or all new
  bool Replace(const std::string &path, const std::string &data);
};

#endif // __SONG_FILE_H
