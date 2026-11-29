// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __MY_MUSIC_H
#define __MY_MUSIC_H

#include <string>
#include <vector>

// The user's own songs: a folder listed in the
// library along with the songs of the game
namespace MyMusic {

  // Creates the folder if needed. Empty if it can't be used.
  std::string Path();

  bool IsMidiName(const std::string &filename);
  bool IsDirectory(const std::string &path);

  struct Result {
    int added = 0;
    int already_there = 0;
    int failed = 0;       // not MIDI, or couldn't be copied
    bool limited = false; // the folder was too big

    std::string Message() const;
  };

  // Copies a file, or the MIDI files inside of a folder, into destination.
  // Never replaces anything, and doesn't follow links to folders.
  void Import(const std::string &source, const std::string &destination, Result &result);

  // Files dropped on the window, waiting to be imported
  void QueueDrop(const std::string &path);
  bool HasDrops();
  std::vector<std::string> TakeDrops();
};

#endif // __MY_MUSIC_H
