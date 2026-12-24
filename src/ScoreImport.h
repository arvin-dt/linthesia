// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __SCORE_IMPORT_H
#define __SCORE_IMPORT_H

#include <string>

#include "MyMusic.h"

// Turns written scores (MusicXML, or those of MuseScore) and photos of them into
// songs, with MuseScore. Also recordings, without it. In a thread, which goes on if the screen changes.
namespace ScoreImport {

  // Takes the scores of the result, and adds to its counts
  void Start(const MyMusic::Result &result);

  bool IsBusy();

  // By its entry in the uploads: those that wait, and a recording that's being read
  bool CanCancel(const std::string &upload);
  void Cancel(const std::string &upload);

  // What is happening or how it ended, if that's new.
  // Added is set once at the end, if there are new songs.
  bool TakeMessage(std::string &message, bool &added);
};

#endif // __SCORE_IMPORT_H
