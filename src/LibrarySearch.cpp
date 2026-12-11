// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "LibrarySearch.h"
#include "MyMusic.h"
#include "StringUtil.h"

#include <dirent.h>

using namespace std;

namespace LibrarySearch {

  // Links may go round in circles
  const static int MaxDepth = 12;

  // Calls back with each song under the folder, and the folders it's in below it
  template <typename Found>
  static void Walk(const string &dir, const string &skip, const string &inside, int depth, Found found) {
    DIR *d = opendir(dir.c_str());
    if (!d)
      return;

    vector<string> folders;
    while (struct dirent *ent = readdir(d)) {
      const string name = ent->d_name, path = dir + "/" + name;
      if (name[0] == '.' || path == skip)
        continue;
      if (MyMusic::IsDirectory(path))
        folders.push_back(name);
      else if (MyMusic::IsMidiName(name))
        found(path, name, inside);
    }
    closedir(d);

    if (depth < MaxDepth)
      for (const string &f : folders)
        Walk(dir + "/" + f, skip, inside.empty() ? f : inside + "/" + f, depth + 1, found);
  }

  int CountSongs(const string &folder, const string &skip) {
    int count = 0;
    Walk(folder, skip, "", 0, [&](const string &, const string &, const string &) { ++count; });
    return count;
  }

  string CountText(int count) {
    return count == 0 ? "No songs" : count == 1 ? "1 song" : STRING(count << " songs");
  }
};
