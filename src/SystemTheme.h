// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __SYSTEM_THEME_H
#define __SYSTEM_THEME_H

#include <glib.h>

// Whether the desktop is light or dark, from the settings portal, or on Android the phone's dark theme, or on macOS its appearance
namespace SystemTheme {

  enum Scheme { Unknown, Dark, Light };

  // Starts listening on the first call, and waits a moment for the answer
  Scheme Get();

  // Takes in changes of the desktop. Doesn't wait.
  void Poll();

  // What a color-scheme of the portal means
  Scheme FromPortal(guint32 value);
};

#endif // __SYSTEM_THEME_H
