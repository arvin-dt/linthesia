// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __LIBRARY_SEARCH_H
#define __LIBRARY_SEARCH_H

#include <string>
#include <vector>

// Songs anywhere in the library, found by words of their names or folders
namespace LibrarySearch {

  struct Song {
    std::string path;
    std::string name;   // as shown
    std::string where;  // its folder, as shown
    std::string words;  // folder and name, folded for comparing
    int level = -1;     // how hard (a Playability::Grade::Level), -1 until it's known
    double seconds = -1; // how long, -1 until it's known
  };

  struct Root {
    std::string path;
    std::string title;  // empty for the library itself
  };

  // Every song under the roots, sorted by name. What is made from songs isn't songs.
  std::vector<Song> AllSongs(const std::vector<Root> &roots, const std::string &skip);

  // Those that have every word of the query, in any order. All of them for no words.
  // Only those known to be as hard as the level, unless it's -1, and known to be as long
  // as the seconds at least, unless they're 0.
  std::vector<const Song *> Find(const std::vector<Song> &songs, const std::string &query, int level = -1,
                                 double seconds = 0);

  // In the folder and those in it
  int CountSongs(const std::string &folder, const std::string &skip);

  // "12 songs"
  std::string CountText(int count);
};

#endif // __LIBRARY_SEARCH_H
