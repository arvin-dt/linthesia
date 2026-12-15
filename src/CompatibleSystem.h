// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __COMPATIBLE_SYSTEM_H
#define __COMPATIBLE_SYSTEM_H

#include <string>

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

  // Chosen by the user inside of the game. Takes precedence over
  // the requested one, unless it's 0.
  void SetUIScaleOverride(double scale);
  double GetUIScaleOverride();

  // Whichever of them applies, which may not fit in the window
  double GetRequestedUIScale();

  bool IsFullscreen();

  // Also remembers it for the next launch
  void SetFullscreen(bool fullscreen);
  bool WasFullscreen();

  // Lays everything out again, like when the window is resized
  void RequestLayout();

  // The largest scale that fits in the window
  double GetLargestUIScale();
  double GetUIScale();
  void UpdateUIScale();

  // Pixels drawn per logical unit: GetUIScale() times the screen's own scale,
  // which is 2 on a Retina Mac, where the window is measured in points. Text
  // is rasterized at this size, so it's sharp. Elsewhere it's GetUIScale().
  double GetPixelScale();

  void HideMouseCursor();
  void ShowMouseCursor();
   
  // Send a message to terminate the application loop gracefully
  void GracefulShutdown();
};

#endif // __COMPATIBLE_SYSTEM_H
