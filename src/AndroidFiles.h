// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __ANDROID_FILES_H
#define __ANDROID_FILES_H

// What Android needs before the game starts, from main()
namespace AndroidFiles {

  // What's printed goes to the log (adb logcat -s linthesia): there's no terminal
  void LogOutput();

  // HOME and XDG's folders in the app's own folder, the only one it can
  // write to. GLib's (g_get_user_config_dir...) follow them.
  void AppFolders();

  // The game's files, which are in the APK, into HOME/share/linthesia
  // where DataPaths finds them: those that changed since the last time.
  void Unpack();
};

#endif // __ANDROID_FILES_H
