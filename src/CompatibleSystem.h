// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __COMPATIBLE_SYSTEM_H
#define __COMPATIBLE_SYSTEM_H

#include <string>

#define PATH_MAX 1024

namespace Compatible {
  
  // Some monotonically increasing value tied to the system
  // clock (but not necessarily based on app-start)
  unsigned long GetMilliseconds();
   
  // Some monotonically increasing value tied to the system
  // clock (but not necessarily based on app-start)
  // in microseconds
  unsigned long GetMicroseconds();
  

  // Shows an error box with an OK button
  void ShowError(const std::string &err);

  // Window height in logical (unscaled) units
  int GetWindowHeight();

  // The whole interface is laid out in logical units, each of which covers
  // GetUIScale() window pixels. The requested scale is reduced when the window
  // is too small to hold the layout at that size.
  void SetRequestedUIScale(double scale);
  double GetUIScale();
  void UpdateUIScale();

  void HideMouseCursor();
  void ShowMouseCursor();
   
  // Send a message to terminate the application loop gracefully
  void GracefulShutdown();
};

#endif // __COMPATIBLE_SYSTEM_H
