// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "SheetTracks.h"
#include "Playability.h"
#include "ProfileSettings.h"

#include <algorithm>

#include <glib.h>

using namespace std;

namespace SheetTracks {

  // With what else is kept of the sheet (see SheetView)
  const static char *FileName = "sheet.ini";
  const static char *Group = "sheet";

  bool All() {
    GKeyFile *file = g_key_file_new();
    const bool all = ProfileSettings::ReadOwn(file, FileName) && g_key_file_get_boolean(file, Group, "all", nullptr);
    g_key_file_free(file);
    return all;
  }

  bool SetAll(bool all) {
    GKeyFile *file = g_key_file_new();
    bool ok = ProfileSettings::ReadOwn(file, FileName);
    if (ok) {
      g_key_file_set_boolean(file, Group, "all", all);
      ok = ProfileSettings::WriteOwn(file, FileName);
    }
    g_key_file_free(file);
    return ok;
  }

  static vector<bool> Written(const Midi &midi) {
    vector<bool> written;
    for (const MidiTrack &t : midi.Tracks())
      written.push_back(t.hasNotes() && !t.IsPercussion());
    return written;
  }

  static bool Any(const vector<bool> &tracks) { return find(tracks.begin(), tracks.end(), true) != tracks.end(); }

  vector<bool> Choose(const Midi &midi, const vector<Track::Properties> &tracks, bool all) {
    const vector<bool> written = Written(midi), piano = Playability::PianoTracks(midi);
    const vector<bool> &base = !all && Any(piano) ? piano : written;

    vector<bool> chosen = base;
    for (size_t i = 0; i < chosen.size() && i < tracks.size(); ++i)
      if (tracks[i].mode == Track::ModePlayedButHidden || tracks[i].mode == Track::ModeNotPlayed)
        chosen[i] = false;
    // A sheet was asked for, so it isn't empty
    return Any(chosen) ? chosen : base;
  }

  bool HasOthers(const Midi &midi) {
    const vector<bool> piano = Playability::PianoTracks(midi);
    return Any(piano) && piano != Written(midi);
  }
};
