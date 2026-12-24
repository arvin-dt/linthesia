// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "FilePicker.h"
#include "SheetMusic.h"

#include <cstdlib>
#include <mutex>
#include <sstream>
#include <thread>

#include <glib.h>

using namespace std;

namespace FilePicker {

  const static int Timeout = 3600;  // seconds

  struct Shared {
    mutex lock;
    bool open = false;
    bool picture = false;
    vector<string> chosen;
  };

  // Never deleted, since a thread may be running when the game ends
  static Shared &State() {
    static Shared *state = new Shared;
    return *state;
  }

  static string Find(const char *name) {
    gchar *path = g_find_program_in_path(name);
    const string found = path ? path : "";
    g_free(path);
    return found;
  }

  static vector<string> Command(const string &folder, bool picture = false) {
    const char *Patterns = "*.mid *.midi *.musicxml *.mxl *.xml *.mscz *.mscx *.jpg *.jpeg *.png *.mp3 *.wav *.flac *.ogg "
                           "*.MID *.MIDI *.JPG *.JPEG *.PNG *.XML *.MXL *.MP3 *.WAV *.FLAC *.OGG";
    const char *chosen = getenv("LINTHESIA_PICKER");
    if (chosen)
      return *chosen ? vector<string>(1, chosen) : vector<string>();

    string program = Find("zenity");
    if (picture) {
      const char *Pictures = "*.jpg *.jpeg *.png *.bmp *.webp *.JPG *.JPEG *.PNG";
      if (!program.empty())
        return { program, "--file-selection", "--title=Choose a picture", "--filename=" + folder + "/",
                 string("--file-filter=Pictures | ") + Pictures };
      program = Find("kdialog");
      if (!program.empty())
        return { program, "--title", "Choose a picture", "--getopenfilename", folder, string(Pictures) + "|Pictures" };
      return vector<string>();
    }
    if (!program.empty())
      return { program, "--file-selection", "--multiple", "--separator=\n", "--title=Add music",
               "--filename=" + folder + "/", string("--file-filter=Songs, scores, photos and audio | ") + Patterns };
    program = Find("kdialog");
    if (!program.empty())
      return { program, "--title", "Add music", "--multiple", "--separate-output", "--getopenfilename", folder,
               string(Patterns) + "|Songs, scores, photos and audio" };
    return vector<string>();
  }

  bool Available() {
    return !Command("/").empty();
  }

  static bool Show(const string &folder, bool picture) {
    const vector<string> command = Command(folder, picture);
    if (command.empty())
      return false;

    lock_guard<mutex> guard(State().lock);
    if (State().open)
      return true;

    State().open = true;
    State().picture = picture;
    State().chosen.clear();
    thread([=] {
      string text;
      const bool ok = SheetMusic::Run(command, Timeout, &text);
      lock_guard<mutex> guard(State().lock);
      istringstream lines(ok ? text : "");
      for (string line; getline(lines, line);)
        if (!line.empty() && line[0] == '/')
          State().chosen.push_back(line);
      State().open = false;
    }).detach();
    return true;
  }

  bool Start(const string &folder) { return Show(folder, false); }
  bool StartPicture(const string &folder) { return Show(folder, true); }

  bool IsOpen() {
    lock_guard<mutex> guard(State().lock);
    return State().open;
  }

  vector<string> Take() {
    lock_guard<mutex> guard(State().lock);
    vector<string> taken;
    if (!State().picture)
      taken.swap(State().chosen);
    return taken;
  }

  string TakePicture() {
    lock_guard<mutex> guard(State().lock);
    if (!State().picture || State().chosen.empty())
      return "";
    const string path = State().chosen.front();
    State().chosen.clear();
    return path;
  }
};
