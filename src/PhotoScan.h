// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __PHOTO_SCAN_H
#define __PHOTO_SCAN_H

#include <string>
#include <vector>

// Reads photos and scans of sheet music with homr, a program of its own
// that may be installed. It's slow, and nothing here is in a thread.
namespace PhotoScan {

  // LINTHESIA_HOMR can name the program, or be empty not to use any.
  // Empty if there's none. Looks each time, which is quick.
  std::string Program();

  // What was found, or why it can't be used
  std::string Status();

  // What seems wrong with what was read
  struct Check {
    int bars = 0, notes = 0;
    std::vector<int> odd_bars;   // longer or shorter than the meter. A pickup isn't.
    std::vector<int> octaves;    // bars with an octave mark, often not in the photo
    bool small = false;          // the picture
    bool cut = false;            // only read without its edges

    bool Hopeless() const;
    // Empty if there's nothing to say, else like "bars 3 and 7 (length)"
    std::string Text() const;
  };

  Check CheckMusicXml(const std::string &xml);

  // homr calls every part a voice, which sounds like a choir. Sheet music
  // photographed for the game is for the piano.
  std::string AsPiano(const std::string &xml);

  // The place between the pages of an open book, in pixels, or 0
  int FindGutter(const std::vector<unsigned char> &gray, int width, int height);

  struct Page {
    std::string xml;
    int number = 0;   // 0 if it's all of them
    Check check;
  };

  // Of all pages together, if they could be joined. Otherwise one for each
  // page that could be read, with its number. Files are only left in the
  // folder while this runs. Count is how many pages there are.
  std::vector<Page> Read(const std::string &program, const std::vector<std::string> &photos, const std::string &folder,
                         int &count);

  // Whether there's none, unless it's turned off
  bool IsMissing();

  // What installs the optional programs, or empty if the source isn't there.
  // LINTHESIA_SOURCE can name its folder.
  std::string MakeCommand(const std::string &target);

  // How to install it without that
  const std::vector<std::string> &Commands();
};

#endif // __PHOTO_SCAN_H
