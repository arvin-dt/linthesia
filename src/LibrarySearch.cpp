// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "LibrarySearch.h"
#include "FileSelector.h"
#include "MyMusic.h"
#include "StringUtil.h"

#include <glib.h>
#include <algorithm>
#include <dirent.h>

using namespace std;

namespace LibrarySearch {

  // Links may go round in circles
  const static int MaxDepth = 12;

  static string Fold(const string &text) {
    gchar *folded = g_utf8_casefold(text.c_str(), -1);
    const string result = folded ? folded : text;
    g_free(folded);
    return result;
  }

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

  vector<Song> AllSongs(const vector<Root> &roots, const string &skip) {
    vector<Song> songs;
    for (const Root &root : roots) {
      // Not twice, if one is inside another
      const bool inside_other = any_of(roots.begin(), roots.end(), [&](const Root &r) {
        return &r != &root && root.path.compare(0, r.path.size() + 1, r.path + "/") == 0;
      });
      if (root.path.empty() || inside_other)
        continue;

      Walk(root.path, skip, "", 0, [&](const string &path, const string &name, const string &inside) {
        Song s;
        s.path = path;
        s.name = FileSelector::TrimFilename(name);
        s.where = root.title.empty() ? inside : inside.empty() ? root.title : root.title + "/" + inside;
        s.words = Fold(s.where + "/" + s.name);
        songs.push_back(s);
      });
    }

    sort(songs.begin(), songs.end(), [](const Song &a, const Song &b) {
      const string x = Fold(a.name), y = Fold(b.name);
      return x != y ? x < y : a.where < b.where;
    });
    return songs;
  }

  vector<const Song *> Find(const vector<Song> &songs, const string &query, int level, double seconds) {
    vector<string> words;
    const string folded = Fold(query);
    size_t start = 0;
    while (start < folded.size()) {
      const size_t end = folded.find(' ', start);
      const string word = folded.substr(start, end == string::npos ? string::npos : end - start);
      if (!word.empty())
        words.push_back(word);
      if (end == string::npos)
        break;
      start = end + 1;
    }

    vector<const Song *> found;
    for (const Song &s : songs)
      if ((level < 0 || s.level == level) && (seconds <= 0 || s.seconds >= seconds) &&
          all_of(words.begin(), words.end(), [&](const string &w) { return s.words.find(w) != string::npos; }))
        found.push_back(&s);
    return found;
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
