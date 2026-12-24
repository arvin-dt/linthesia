// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "AndroidFiles.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <unistd.h>

#include <android/log.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <SDL.h>

using namespace std;

namespace AndroidFiles {

  void LogOutput() {
    static int pipes[2];
    if (pipe(pipes) != 0)
      return;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
    dup2(pipes[1], STDOUT_FILENO);
    dup2(pipes[1], STDERR_FILENO);
    thread([] {
      FILE *in = fdopen(pipes[0], "r");
      char line[1024];
      while (in && fgets(line, sizeof(line), in)) {
        line[strcspn(line, "\n")] = 0;
        __android_log_write(ANDROID_LOG_INFO, "linthesia", line);
      }
    }).detach();
  }

  void AppFolders() {
    const char *internal = SDL_AndroidGetInternalStoragePath();
    if (!internal)
      return;
    const string home = internal;
    setenv("HOME", home.c_str(), 1);
    setenv("XDG_CONFIG_HOME", (home + "/config").c_str(), 1);
    setenv("XDG_DATA_HOME", (home + "/data").c_str(), 1);
    setenv("XDG_CACHE_HOME", (home + "/cache").c_str(), 1);
  }

  // An asset of the APK, whole. False if it isn't there.
  static bool ReadAsset(const string &path, string &out) {
    SDL_RWops *in = SDL_RWFromFile(path.c_str(), "rb");
    if (!in)
      return false;
    out.clear();
    char buffer[65536];
    size_t count;
    while ((count = SDL_RWread(in, buffer, 1, sizeof(buffer))) > 0)
      out.append(buffer, count);
    SDL_RWclose(in);
    return true;
  }

  // files.txt, made by make android: for each file, its checksum-size, a
  // space, then its path (which may have spaces)
  static map<string, string> Listed(const string &text) {
    map<string, string> files;
    istringstream lines(text);
    string line;
    while (getline(lines, line)) {
      const size_t space = line.find(' ');
      if (space != string::npos && space + 1 < line.size())
        files[line.substr(space + 1)] = line.substr(0, space);
    }
    return files;
  }

  void Unpack() {
    const char *home = getenv("HOME");
    string list;
    if (!home || !ReadAsset("linthesia/files.txt", list)) {
      cerr << "No files in the APK: " << SDL_GetError() << endl;
      return;
    }

    const string target = string(home) + "/share/linthesia";
    const string done = target + "/files.txt";
    gchar *old_text = nullptr;
    gsize old_size = 0;
    const string old = g_file_get_contents(done.c_str(), &old_text, &old_size, nullptr) ? string(old_text, old_size) : "";
    g_free(old_text);
    if (old == list)
      return;

    const map<string, string> files = Listed(list), before = Listed(old);
    int copied = 0;
    for (const auto &file : files) {
      const string path = target + "/" + file.first;
      auto was = before.find(file.first);
      if (was != before.end() && was->second == file.second && g_file_test(path.c_str(), G_FILE_TEST_EXISTS))
        continue;

      string data;
      if (!ReadAsset("linthesia/" + file.first, data)) {
        cerr << "Not in the APK: " << file.first << endl;
        continue;
      }
      gchar *folder = g_path_get_dirname(path.c_str());
      g_mkdir_with_parents(folder, 0700);
      g_free(folder);
      if (!g_file_set_contents(path.c_str(), data.data(), data.size(), nullptr))
        cerr << "Could not write " << path << endl;
      ++copied;
    }

    // Those that aren't in this version any more
    for (const auto &file : before)
      if (!files.count(file.first))
        g_remove((target + "/" + file.first).c_str());

    // Last, so that it's done again if it was stopped
    g_file_set_contents(done.c_str(), list.data(), list.size(), nullptr);
    cout << "Unpacked " << copied << " files into " << target << endl;
  }

};
