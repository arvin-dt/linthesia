// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "TrackStore.h"
#include "ProfileSettings.h"
#include "MidiComm.h"
#include "Progress.h"
#include "SongInstrument.h"

#include <glib.h>

using namespace std;

namespace TrackStore {

  const static char *FileName = "tracks.ini";
  const static char *DefaultsGroup = "defaults";

  bool IsLearning(Track::Mode mode) {
    return mode == Track::ModeLearning || mode == Track::ModeLearningSilently;
  }

  // The channel of a track's notes, or -1
  static int ChannelOf(const MidiTrack &track) {
    for (const MidiEvent &ev : track.Events())
      if (ev.Type() == MidiEventType_NoteOn && ev.NoteVelocity() > 0)
        return ev.Channel();
    return -1;
  }

  set<int> PianoChannels(const Midi &midi, const vector<Track::Properties> &tracks) {
    set<int> channels;
    size_t right = 0, left = 0;
    const bool hands = SongInstrument::Hands(midi, right, left) && SongInstrument::Linked(midi);
    for (size_t t = 0; t < tracks.size() && t < midi.Tracks().size(); ++t) {
      if (!IsPlayedByUser(tracks[t].mode) || midi.Tracks()[t].IsPercussion())
        continue;
      channels.insert(ChannelOf(midi.Tracks()[t]));
      if (hands && (t == right || t == left))
        channels.insert(ChannelOf(midi.Tracks()[t == right ? left : right]));
    }
    channels.erase(-1);
    channels.erase(9);
    return channels;
  }

  int PartProgram(const Midi &midi, const vector<Track::Properties> &tracks) {
    size_t right = 0, left = 0;
    if (SongInstrument::Hands(midi, right, left) && right < tracks.size() && IsPlayedByUser(tracks[right].mode))
      return midi.Tracks()[right].InstrumentId();
    for (size_t t = 0; t < tracks.size() && t < midi.Tracks().size(); ++t) {
      const MidiTrack &track = midi.Tracks()[t];
      if (IsPlayedByUser(tracks[t].mode) && track.hasNotes() && !track.IsPercussion())
        return track.InstrumentId();
    }
    return -1;
  }

  bool IsPlayedByUser(Track::Mode mode) {
    return IsLearning(mode) || mode == Track::ModeYouPlay || mode == Track::ModeYouPlaySilently;
  }

  bool IsShown(Track::Mode mode) {
    return mode != Track::ModePlayedButHidden && mode != Track::ModeNotPlayed;
  }

  Track::TrackColor FreeColor(const vector<Track::Properties> &tracks, size_t except, Track::TrackColor preferred) {
    vector<bool> used(Track::UserSelectableColorCount, false);
    for (size_t i = 0; i < tracks.size(); ++i)
      if (i != except && IsShown(tracks[i].mode) && tracks[i].color < Track::UserSelectableColorCount)
        used[tracks[i].color] = true;
    if (preferred < Track::UserSelectableColorCount && !used[preferred])
      return preferred;
    for (int c = 0; c < Track::UserSelectableColorCount; ++c)
      if (!used[(preferred + c) % Track::UserSelectableColorCount])
        return static_cast<Track::TrackColor>((preferred + c) % Track::UserSelectableColorCount);
    return preferred;
  }

  // In turn: those that are shown first, so they differ if they can, then the others
  static void SpreadColors(const Midi &midi, vector<Track::Properties> &tracks) {
    int color = 0;
    for (int shown = 1; shown >= 0; --shown)
      for (size_t i = 0; i < tracks.size(); ++i)
        if (midi.Tracks()[i].hasNotes() && IsShown(tracks[i].mode) == (shown == 1))
          tracks[i].color = static_cast<Track::TrackColor>(color++ % Track::UserSelectableColorCount);
  }

  // For the tests, which have no devices
  static bool assume_piano = false;

  bool HasPiano(const MidiCommIn *in) { return assume_piano || (in && in->IsPiano()); }

  void AssumePiano(bool assume) { assume_piano = assume; }

  bool MakeAutomatic(vector<Track::Properties> &tracks) {
    bool any = false;
    for (Track::Properties &t : tracks)
      if (IsPlayedByUser(t.mode)) {
        t.mode = Track::ModePlayedAutomatically;
        any = true;
      }
    return any;
  }

  // What a track's default is stored as. Empty if it isn't for the user:
  // one of many tracks, with no known hand, is most likely accompaniment.
  static string Part(const Midi &midi, size_t track) {
    const MidiTrack &t = midi.Tracks()[track];
    if (!t.hasNotes() || t.IsPercussion())
      return "";

    if (t.Hand() == HandLeft) return "left";
    if (t.Hand() == HandRight) return "right";

    int with_notes = 0;
    for (size_t i = 0; i < midi.Tracks().size(); ++i)
      with_notes += midi.Tracks()[i].hasNotes();

    return with_notes == 1 ? "single" : "";
  }

  static bool ReadList(GKeyFile *file, const string &group, const char *key, size_t size, int limit, vector<int> &result) {
    gsize length = 0;
    gint *values = g_key_file_get_integer_list(file, group.c_str(), key, &length, nullptr);
    bool ok = values && length == size;
    if (ok)
      result.assign(values, values + length);
    g_free(values);

    for (size_t i = 0; ok && i < result.size(); ++i)
      ok = result[i] >= 0 && result[i] < limit;

    return ok;
  }

  static bool LoadSong(GKeyFile *file, const string &song_id, vector<Track::Properties> &tracks) {
    vector<int> modes, colors, retries;
    if (!ReadList(file, song_id, "modes", tracks.size(), Track::ModeCount, modes) ||
        !ReadList(file, song_id, "colors", tracks.size(), Track::UserSelectableColorCount, colors) ||
        !ReadList(file, song_id, "retry", tracks.size(), 2, retries))
      return false;

    for (size_t i = 0; i < tracks.size(); ++i) {
      tracks[i].mode = static_cast<Track::Mode>(modes[i]);
      tracks[i].color = static_cast<Track::TrackColor>(colors[i]);
      tracks[i].is_retry_on = (retries[i] == 1);
    }
    return true;
  }

  vector<Track::Properties> Load(const Midi &midi, bool has_piano) {
    vector<Track::Properties> tracks(midi.Tracks().size());

    int color = 0;
    for (size_t i = 0; i < tracks.size(); ++i) {
      const MidiTrack &t = midi.Tracks()[i];
      if (!t.hasNotes())
        continue;

      tracks[i].mode = t.IsPercussion() ? Track::ModePlayedButHidden : Track::ModePlayedAutomatically;
      tracks[i].color = static_cast<Track::TrackColor>(color++ % Track::UserSelectableColorCount);
    }

    GKeyFile *file = g_key_file_new();
    ProfileSettings::ReadOwn(file, FileName);

    if (!LoadSong(file, Progress::SongId(midi.Notes()), tracks)) {
      bool user_plays = false;
      for (size_t i = 0; i < tracks.size(); ++i) {
        const string part = Part(midi, i);
        if (part.empty())
          continue;

        vector<int> value;
        if (ReadList(file, DefaultsGroup, part.c_str(), 2, Track::ModeCount, value)) {
          tracks[i].mode = static_cast<Track::Mode>(value[0]);
          tracks[i].is_retry_on = (value[1] == 1);
        }
        user_plays |= IsPlayedByUser(tracks[i].mode);
      }

      for (size_t i = 0; has_piano && !user_plays && i < tracks.size(); ++i)
        if (!Part(midi, i).empty())
          tracks[i].mode = Track::ModeLearning;

      // Once it's known which are shown. The hands as they were the last
      // time, and the others not as those.
      SpreadColors(midi, tracks);
      vector<bool> kept(tracks.size(), false);
      for (size_t i = 0; i < tracks.size(); ++i) {
        const string part = Part(midi, i);
        vector<int> color;
        if (!part.empty() && ReadList(file, DefaultsGroup, (part + "-color").c_str(), 1, Track::UserSelectableColorCount, color)) {
          tracks[i].color = static_cast<Track::TrackColor>(color[0]);
          kept[i] = true;
        }
      }
      for (size_t i = 0; i < tracks.size(); ++i)
        if (!kept[i] && midi.Tracks()[i].hasNotes())
          tracks[i].color = FreeColor(tracks, i, tracks[i].color);
    }

    g_key_file_free(file);
    return tracks;
  }

  void LoadSplit(Midi &midi) {
    GKeyFile *file = g_key_file_new();
    ProfileSettings::ReadOwn(file, FileName);

    // The track, and the lowest note of the right hand
    vector<int> split;
    if (ReadList(file, Progress::SongId(midi.Notes()), "split", 2, 65536, split))
      midi.Split(split[0], split[1]);
    // Untied hands, each on its own channel
    SongInstrument::ApplyHands(midi);

    g_key_file_free(file);
  }

  bool PianoCommands(const Midi &midi) {
    GKeyFile *file = g_key_file_new();
    ProfileSettings::ReadOwn(file, FileName);
    const string song_id = Progress::SongId(midi.Notes());
    GError *error = nullptr;
    const gboolean on = g_key_file_get_boolean(file, song_id.c_str(), "piano-commands", &error);
    g_key_file_free(file);
    if (error) {
      g_error_free(error);
      return true;
    }
    return on;
  }

  void SetPianoCommands(const Midi &midi, bool on) {
    GKeyFile *file = g_key_file_new();

    // A file that can't be read is left alone
    if (ProfileSettings::ReadOwn(file, FileName)) {
      const string song_id = Progress::SongId(midi.Notes());
      if (on)
        g_key_file_remove_key(file, song_id.c_str(), "piano-commands", nullptr);
      else
        g_key_file_set_boolean(file, song_id.c_str(), "piano-commands", FALSE);
      ProfileSettings::WriteOwn(file, FileName);
    }

    g_key_file_free(file);
  }

  bool HasSong(const Midi &midi) {
    GKeyFile *file = g_key_file_new();
    const bool has = ProfileSettings::ReadOwn(file, FileName) &&
                     g_key_file_has_key(file, Progress::SongId(midi.Notes()).c_str(), "modes", nullptr);
    g_key_file_free(file);
    return has;
  }

  Roles RolesOf(const Midi &midi, const vector<Track::Properties> &tracks) {
    Roles roles;
    for (size_t i = 0; i < tracks.size() && i < midi.Tracks().size(); ++i) {
      const string part = Part(midi, i);
      if (!part.empty())
        roles[part] = tracks[i].mode;
    }
    return roles;
  }

  void ApplyRoles(const Midi &midi, const Roles &roles, vector<Track::Properties> &tracks) {
    for (size_t i = 0; i < tracks.size() && i < midi.Tracks().size(); ++i) {
      const auto role = roles.find(Part(midi, i));
      if (role != roles.end())
        tracks[i].mode = role->second;
    }
  }

  void Save(const Midi &midi, const vector<Track::Properties> &tracks) {
    GKeyFile *file = g_key_file_new();

    // A file that can't be read is left alone
    if (ProfileSettings::ReadOwn(file, FileName) && !tracks.empty()) {
      vector<gint> modes, colors, retries;
      bool user_plays = false;
      for (size_t i = 0; i < tracks.size(); ++i) {
        modes.push_back(tracks[i].mode);
        colors.push_back(tracks[i].color);
        retries.push_back(tracks[i].is_retry_on);
        user_plays |= IsPlayedByUser(tracks[i].mode);
      }

      const string song_id = Progress::SongId(midi.Notes());
      g_key_file_set_integer_list(file, song_id.c_str(), "modes", modes.data(), modes.size());
      g_key_file_set_integer_list(file, song_id.c_str(), "colors", colors.data(), colors.size());
      g_key_file_set_integer_list(file, song_id.c_str(), "retry", retries.data(), retries.size());

      gint split[] = { static_cast<gint>(midi.SplitTrack()), midi.SplitNote() };
      if (midi.IsSplit())
        g_key_file_set_integer_list(file, song_id.c_str(), "split", split, 2);
      else
        g_key_file_remove_key(file, song_id.c_str(), "split", nullptr);

      // Just listening to one song shouldn't change the others
      for (size_t i = tracks.size(); user_plays && i-- > 0;) {
        const string part = Part(midi, i);
        gint value[] = { tracks[i].mode, tracks[i].is_retry_on };
        if (!part.empty())
          g_key_file_set_integer_list(file, DefaultsGroup, part.c_str(), value, 2);
      }

      // But the colors of the hands are for the next songs, whatever plays them
      for (size_t i = 0; i < tracks.size(); ++i) {
        const string part = Part(midi, i);
        if (!part.empty() && tracks[i].color < Track::UserSelectableColorCount)
          g_key_file_set_integer(file, DefaultsGroup, (part + "-color").c_str(), tracks[i].color);
      }

      ProfileSettings::WriteOwn(file, FileName);
    }

    g_key_file_free(file);
  }
};
