// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __FILE_PICKER_H
#define __FILE_PICKER_H

#include <string>
#include <vector>

// A window of the desktop to choose files in, shown by zenity or kdialog.
// LINTHESIA_PICKER can name another program, which prints their paths.
namespace FilePicker {

  // Whether there's a program for it
  bool Available();

  // False if there's no program for it. Only one at a time is shown.
  bool Start(const std::string &folder);
  // One picture instead, which TakePicture gives
  bool StartPicture(const std::string &folder);
  bool IsOpen();

  // What was chosen, once
  std::vector<std::string> Take();
  std::string TakePicture();
};

#endif // __FILE_PICKER_H
