// -*- mode: c++; coding: utf-8 -*-

// Linthesia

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

  static vector<string> Command(const string &folder) {
    const char *Patterns = "*.mid *.midi *.musicxml *.mxl *.xml *.mscz *.mscx *.jpg *.jpeg *.png *.mp3 *.wav *.flac *.ogg "
                           "*.MID *.MIDI *.JPG *.JPEG *.PNG *.XML *.MXL *.MP3 *.WAV *.FLAC *.OGG";
    const char *chosen = getenv("LINTHESIA_PICKER");
    if (chosen)
      return *chosen ? vector<string>(1, chosen) : vector<string>();

    string program = Find("zenity");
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

  bool Start(const string &folder) {
    const vector<string> command = Command(folder);
    if (command.empty())
      return false;

    lock_guard<mutex> guard(State().lock);
    if (State().open)
      return true;

    State().open = true;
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

  bool IsOpen() {
    lock_guard<mutex> guard(State().lock);
    return State().open;
  }

  vector<string> Take() {
    lock_guard<mutex> guard(State().lock);
    vector<string> taken;
    taken.swap(State().chosen);
    return taken;
  }
};
