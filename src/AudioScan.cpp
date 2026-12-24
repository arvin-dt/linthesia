// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "AudioScan.h"
#include "MyMusic.h"
#include "SheetMusic.h"
#include "StringUtil.h"

#include <atomic>
#include <cstdlib>
#include <sstream>
#include <unistd.h>

#include <glib.h>

using namespace std;

namespace AudioScan {

  // It shows how far it is and can be cancelled, so this is only for when it hangs
  const static int Timeout = 3 * 3600;  // seconds

  string Program() {
    const char *chosen = getenv("LINTHESIA_AUDIO");
    if (chosen && !*chosen)
      return "";

    gchar *path = g_find_program_in_path(chosen ? chosen : "linthesia-audio");
    string program = path ? path : "";
    g_free(path);

    // Where uv puts it, which may not be searched when started from the desktop
    if (program.empty() && !chosen) {
      const string local = string(g_get_home_dir()) + "/.local/bin/linthesia-audio";
      if (g_file_test(local.c_str(), G_FILE_TEST_IS_EXECUTABLE))
        program = local;
    }
    return program;
  }

  string Status() {
    const char *chosen = getenv("LINTHESIA_AUDIO");
    if (chosen && !*chosen)
      return "linthesia-audio is turned off by LINTHESIA_AUDIO.";
    const string program = Program();
    return program.empty() ? "linthesia-audio wasn't found." : "linthesia-audio was found: " + program;
  }

  bool IsMissing() {
    const char *chosen = getenv("LINTHESIA_AUDIO");
    return (!chosen || *chosen) && Program().empty();
  }

  static vector<string> Lines(const string &said, const string &key) {
    vector<string> found;
    istringstream in(said.substr(0, said.find_last_of('\n') + 1));
    for (string line; getline(in, line);)
      if (line.compare(0, key.size() + 1, key + " ") == 0)
        found.push_back(line.substr(key.size() + 1));
    return found;
  }

  int Percent(const string &said) {
    const vector<string> lines = Lines(said, "progress");
    return lines.empty() ? 0 : max(0, min(100, atoi(lines.back().c_str())));
  }

  Reading Understand(const string &said) {
    Reading r;
    r.checks = Lines(said, "check");
    const vector<string> reasons = Lines(said, "failed");
    if (!reasons.empty())
      r.reason = reasons.back();
    return r;
  }

  Reading Read(const string &program, const string &audio, bool cover, const string &folder,
               const function<bool(int)> &go_on, const string &follow) {
    static atomic<int> count(0);
    const string out = STRING(folder << "/audio" << getpid() << "-" << ++count << ".mid");
    string said;
    vector<string> command = { "nice", "-n", "15", program, audio, out };
    if (!follow.empty())
      command.insert(command.begin() + 4, { "--follow", follow });
    else if (cover)
      command.insert(command.begin() + 4, "--cover");
    const bool ok = SheetMusic::Run(command, Timeout, &said, [&] { return go_on(Percent(said)); });
    Reading r = Understand(said);
    if (!ok || !MyMusic::ReadMidi(out, r.midi))
      r.midi = "";
    unlink(out.c_str());
    return r;
  }
};
