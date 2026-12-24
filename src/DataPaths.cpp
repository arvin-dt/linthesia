// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "DataPaths.h"

#include <climits>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

using namespace std;

namespace DataPaths {

  static string ProgramFolder() {
    char path[PATH_MAX] = "";
#ifdef __APPLE__
    uint32_t size = sizeof(path);
    if (_NSGetExecutablePath(path, &size) != 0)
      return "";
#else
    const ssize_t count = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (count <= 0)
      return "";
    path[count] = 0;
#endif
    char resolved[PATH_MAX];
    string full = realpath(path, resolved) ? resolved : path;
    const size_t slash = full.rfind('/');
    return slash == string::npos ? "" : full.substr(0, slash);
  }

  // The share folder that came with the program: bin/../share in an
  // AppImage, MacOS/../Resources/share in the app, the app's own folder on
  // Android. Empty if there's none.
  static const string &Share() {
    static string share = [] {
#ifdef __ANDROID__
      // Unpacked from the APK into the app's folder (AndroidFiles)
      const char *home = getenv("HOME");
      return home ? string(home) + "/share" : string();
#endif
      const string folder = ProgramFolder();
      if (folder.empty())
        return string();
      for (const char *relative : { "/../share", "/../Resources/share" }) {
        const string candidate = folder + relative;
        struct stat st;
        if (stat((candidate + "/linthesia/graphics/linthesia.png").c_str(), &st) == 0) {
          char resolved[PATH_MAX];
          return string(realpath(candidate.c_str(), resolved) ? resolved : candidate.c_str());
        }
      }
      return string();
    }();
    return share;
  }

  bool Relocated() {
    return !Share().empty() && Share() + "/linthesia/graphics" != GRAPHDIR;
  }

  string Graphics() {
    return Relocated() ? Share() + "/linthesia/graphics" : GRAPHDIR;
  }

  string Music() {
    return Relocated() ? Share() + "/linthesia/music" : MUSICDIR;
  }

  string Sheets() {
    if (const char *chosen = getenv("LINTHESIA_SHEETS"))
      return chosen;
    return Relocated() ? Share() + "/linthesia/sheets" : SHEETDIR;
  }
};
