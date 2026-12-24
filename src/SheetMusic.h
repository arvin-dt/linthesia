// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __SHEET_MUSIC_H
#define __SHEET_MUSIC_H

#include <functional>
#include <string>
#include <vector>

#include "Notation.h"

// Makes PDF files with MuseScore, a program of its own that may be installed.
// Everything slow happens in a thread, which goes on if the screen changes.
namespace SheetMusic {

  // Looks for MuseScore 4. Until it's found, or if it isn't, this is false.
  // LINTHESIA_MUSESCORE can name the program, or be empty not to use any.
  bool Available();

  // Whether it was looked for and isn't there, unless it's turned off
  bool IsMissing();

  // Maybe it was installed meanwhile
  void SearchAgain();
  bool IsSearching();

  // As if it was never found, for the tests
  void Forget();

  // What was found, or why it can't be used
  std::string Status();

  // Empty until it's found
  std::string Program();

  bool IsBusy();

  // Makes the file and opens it, or only opens it if it was made before
  // from the same notes. Says what is happening.
  std::string Make(const Notation::Score &score);

  // The file made from the same notes, whole path. Empty if there's none.
  std::string FileOf(const Notation::Score &score);

  // How it ended, once
  bool TakeMessage(std::string &message);

  // Where the files are. Empty if it can't be used.
  std::string Folder();

  // Runs a program. Whether it ended well, within some seconds.
  // Reads what it says, if output isn't null.
  // Stops it as soon as go_on, which is asked often, is false.
  bool Run(const std::vector<std::string> &command, int timeout, std::string *output,
           const std::function<bool()> &go_on = std::function<bool()>());

  // Shows a file or folder with the program of the desktop for it
  bool Open(const std::string &path);

  bool IsVersion4(const std::string &text);
};

#endif // __SHEET_MUSIC_H
