// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __SHEET_PAGES_H
#define __SHEET_PAGES_H

#include <atomic>
#include <map>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Notation.h"

// The pages of a score as pictures, and where its measures are on them
struct SheetPages {

  // How dark each point is
  struct Page {
    int width = 0, height = 0;
    std::vector<unsigned char> ink;
  };

  // Measures are counted from 0, and all of these are points of the page
  struct Measure {
    double beat;
    int line;
    int x, y, w, h;
  };

  // All staves that are played together, up to the lines around it
  struct Line {
    int page;
    int left, right, top, bottom;
  };

  std::vector<Page> pages;
  std::vector<Measure> measures;  // as they're played
  std::vector<Line> lines;

  // Of the measures, as MuseScore writes it. Takes times at a tempo.
  bool ReadMeasures(const std::string &xml, double bpm);

  // Needs the pages. Leaves out the space around what is written.
  void FindLines();
};

// They're made in a thread, unless they were made before. Whoever
// waits for them can forget about it.
class SheetJob {
public:
  static std::shared_ptr<SheetJob> Start(Notation::Score score);

  // The name of its pages, from all that changes them: the same here, in
  // the cache and in those that come with the game
  static std::string Key(Notation::Score score);

  // Whether they came with the game
  static bool IsBundled(const Notation::Score &score);

  // Whether they were made here before, or came from another device
  static bool IsKept(const Notation::Score &score);

  // The files of those kept, by name, and to keep those of another device:
  // only if they're what such files are. Whether they're there now.
  typedef std::map<std::string, std::string> FileData;
  static FileData Kept(const std::string &key);
  static bool Keep(const std::string &key, const FileData &files);

  // Made at once into a folder of their own in another, unless they're
  // there already: for those that come with the game. Whether they are now.
  static bool Bundle(const Notation::Score &score, const std::string &folder);

  bool IsDone() const { return m_done; }

  // Once it's done. Without any pages, if it failed.
  const SheetPages &Pages() const { return m_pages; }

private:
  static bool Make(const std::string &program, const std::string &folder, const Notation::Score &score,
                   const std::string &cache);
  static bool Load(const std::string &cache, double bpm, SheetPages &pages);

  std::atomic<bool> m_done { false };
  SheetPages m_pages;
};

#endif // __SHEET_PAGES_H
