// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __PLAYLISTS_H
#define __PLAYLISTS_H

#include <string>
#include <vector>

// Songs gathered from anywhere in the library, by name. The same for every
// profile. Songs are kept by their files, in the order they were added.
namespace Playlists {

  // Sorted
  std::vector<std::string> Names();

  // Those that are still there
  std::vector<std::string> Songs(const std::string &name);
  bool Contains(const std::string &name, const std::string &path);

  // Why the name can't be used, or empty
  std::string Check(const std::string &name);

  // Makes the playlist if there's none of that name. False if the name can't be used.
  bool Add(const std::string &name, const std::string &path);
  void Remove(const std::string &name, const std::string &path);
  void Delete(const std::string &name);

  // A song or a folder that was renamed or moved
  void Renamed(const std::string &from, const std::string &to);

  // Copies its songs, numbered in their order, into a folder of its own beside My Music,
  // with an .m3u playlist of them. Again, it replaces them. Says why, if it can't.
  std::string Export(const std::string &name, std::string &folder);
};

#endif // __PLAYLISTS_H
