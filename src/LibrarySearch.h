// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __LIBRARY_SEARCH_H
#define __LIBRARY_SEARCH_H

#include <string>
#include <vector>

// Songs anywhere in the library
namespace LibrarySearch {

  // In the folder and those in it
  int CountSongs(const std::string &folder, const std::string &skip);

  // "12 songs"
  std::string CountText(int count);
};

#endif // __LIBRARY_SEARCH_H
