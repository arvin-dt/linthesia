// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "SongInstrument.h"
#include "MyMusic.h"
#include "ProfileSettings.h"
#include "Progress.h"
#include "SongFile.h"

#include <algorithm>
#include <map>
#include <unistd.h>

#include <glib.h>

using namespace std;
using namespace SongFile;

namespace SongInstrument {

  // Beside the modes of its tracks (see TrackStore), as pairs of channel and program
  const static char *FileName = "tracks.ini";
  const static char *Key = "instruments";

  static string SetOne(const string &path, Midi &midi, size_t track, int program);

  const vector<int> &Choices() {
    static const vector<int> choices = {
      0, 1, 2, 4, 5, 6, 8, 10,       // pianos, harpsichord, celesta, music box
      11, 12, 16, 19, 21, 22, 24, 25, // mallets, organs, accordion, harmonica, guitars
      27, 32, 40, 42, 48, 52, 56, 73  // electric guitar, bass, strings, choir, trumpet, flute
    };
    return choices;
  }

  // The channel its notes are on, or -1
  static int ChannelOf(const MidiTrack &track) {
    for (const MidiEvent &ev : track.Events())
      if (ev.Type() == MidiEventType_NoteOn && ev.NoteVelocity() > 0)
        return ev.Channel();
    return -1;
  }

  bool InFile(const string &path) {
    return !path.empty() && MyMusic::CanRename(path);
  }

  string Why(const string &, const Midi &midi, size_t track) {
    if (track >= midi.Tracks().size() || ChannelOf(midi.Tracks()[track]) < 0)
      return "This track has no notes.";
    if (midi.Tracks()[track].IsPercussion())
      return "Drums can't be another instrument.";
    return "";
  }

  string Name(const MidiTrack &track) {
    if (track.InstrumentId() != InstrumentIdVarious)
      return track.InstrumentName();
    string names;
    for (int program : track.Programs())
      names += (names.empty() ? "" : ", ") + InstrumentNames[program];
    return names.empty() ? track.InstrumentName() : "Various: " + names;
  }

  string Backup(const string &path) {
    const size_t slash = path.find_last_of('/');
    return path.substr(0, slash + 1) + "." + path.substr(slash + 1) + ".before-instrument";
  }

  // Those remembered for a song, by channel
  static map<int, int> Remembered(const string &song_id) {
    map<int, int> chosen;
    GKeyFile *file = g_key_file_new();
    gsize length = 0;
    gint *values = ProfileSettings::ReadOwn(file, FileName) ?
                   g_key_file_get_integer_list(file, song_id.c_str(), Key, &length, nullptr) : nullptr;
    for (gsize i = 0; values && i + 1 < length; i += 2)
      if (values[i] >= 0 && values[i] < 16 && values[i + 1] >= 0 && values[i + 1] < 128)
        chosen[values[i]] = values[i + 1];
    g_free(values);
    g_key_file_free(file);
    return chosen;
  }

  static bool Remember(const string &song_id, const map<int, int> &chosen) {
    GKeyFile *file = g_key_file_new();
    bool ok = ProfileSettings::ReadOwn(file, FileName);
    if (ok) {
      vector<gint> values;
      for (const auto &c : chosen) {
        values.push_back(c.first);
        values.push_back(c.second);
      }
      if (values.empty())
        g_key_file_remove_key(file, song_id.c_str(), Key, nullptr);
      else
        g_key_file_set_integer_list(file, song_id.c_str(), Key, values.data(), values.size());
      ok = ProfileSettings::WriteOwn(file, FileName);
    }
    g_key_file_free(file);
    return ok;
  }

  // A value of the song's, beside its instruments; or gone, with -1
  static int ReadValue(const string &song_id, const char *key, int none) {
    GKeyFile *file = g_key_file_new();
    GError *error = nullptr;
    int value = none;
    if (ProfileSettings::ReadOwn(file, FileName)) {
      const int read = g_key_file_get_integer(file, song_id.c_str(), key, &error);
      if (!error)
        value = read;
      else
        g_error_free(error);
    }
    g_key_file_free(file);
    return value;
  }

  static bool WriteValue(const string &song_id, const char *key, int value) {
    GKeyFile *file = g_key_file_new();
    bool ok = ProfileSettings::ReadOwn(file, FileName);
    if (ok) {
      if (value < 0)
        g_key_file_remove_key(file, song_id.c_str(), key, nullptr);
      else
        g_key_file_set_integer(file, song_id.c_str(), key, value);
      ok = ProfileSettings::WriteOwn(file, FileName);
    }
    g_key_file_free(file);
    return ok;
  }

  // The left hand's instrument, on a channel of its own; -1 for none
  static int RememberedLeft(const string &song_id) { return ReadValue(song_id, "left-instrument", -1); }
  static bool RememberLeft(const string &song_id, int program) { return WriteValue(song_id, "left-instrument", program); }

  bool Hands(const Midi &midi, size_t &right, size_t &left) {
    bool has_right = false, has_left = false;
    for (size_t t = 0; t < midi.Tracks().size(); ++t) {
      const MidiTrack &track = midi.Tracks()[t];
      if (!track.hasNotes() || track.IsPercussion())
        continue;
      if (track.Hand() == HandRight && !has_right) {
        right = t;
        has_right = true;
      }
      if (track.Hand() == HandLeft && !has_left) {
        left = t;
        has_left = true;
      }
    }
    return has_right && has_left;
  }

  bool Linked(const Midi &midi) {
    size_t right, left;
    if (!Hands(midi, right, left))
      return false;
    const int chosen = ReadValue(Progress::SongId(midi.Notes()), "hands-linked", -1);
    if (chosen >= 0)
      return chosen == 1;
    return midi.Tracks()[right].InstrumentId() == midi.Tracks()[left].InstrumentId();
  }

  string SetLinked(const string &path, Midi &midi, bool linked) {
    size_t right, left;
    if (!Hands(midi, right, left))
      return "The song hasn't both hands.";
    const string id = Progress::SongId(midi.Notes());
    if (!WriteValue(id, "hands-linked", linked ? 1 : 0))
      return "It couldn't be remembered.";
    if (!linked)
      return "";

    // The left hand plays the right one's
    if (!RememberLeft(id, -1))
      return "It couldn't be remembered.";
    const int program = midi.Tracks()[right].InstrumentId();
    if (midi.MovedChannel() < 0 && program >= 0 && program < 128 &&
        ChannelOf(midi.Tracks()[right]) != ChannelOf(midi.Tracks()[left]) &&
        midi.Tracks()[left].InstrumentId() != program)
      return SetOne(path, midi, left, program);
    return "";
  }

  void ApplyHands(Midi &midi) {
    size_t right, left;
    if (midi.MovedChannel() >= 0 || !Hands(midi, right, left) || Linked(midi) ||
        ChannelOf(midi.Tracks()[right]) != ChannelOf(midi.Tracks()[left]))
      return;
    const int channel = midi.MoveToFreeChannel(left);
    const int program = RememberedLeft(Progress::SongId(midi.Notes()));
    if (channel >= 0 && program >= 0)
      midi.SetInstrument(channel, program);
  }

  void ApplyRemembered(Midi &midi) {
    for (const auto &c : Remembered(Progress::SongId(midi.Notes())))
      midi.SetInstrument(c.first, c.second);
  }

  static bool Copy(const string &from, const string &to) {
    gchar *contents = 0;
    gsize size = 0;
    const bool copied = g_file_get_contents(from.c_str(), &contents, &size, 0) &&
                        g_file_set_contents(to.c_str(), contents, static_cast<gssize>(size), 0);
    g_free(contents);
    return copied;
  }

  static bool IsProgram(const Event &e, int channel) {
    return e.bytes.size() == 2 && static_cast<unsigned char>(e.bytes[0]) == (0xC0 | channel);
  }

  string Set(const string &path, Midi &midi, size_t track, int program) {
    const string why = SetOne(path, midi, track, program);
    if (!why.empty())
      return why;

    // Tied hands, the other one too, unless it's on the same channel
    size_t right, left;
    if (Hands(midi, right, left) && (track == right || track == left) && Linked(midi)) {
      const size_t other = track == right ? left : right;
      if (ChannelOf(midi.Tracks()[other]) != ChannelOf(midi.Tracks()[track]))
        return SetOne(path, midi, other, program);
    }
    return "";
  }

  static string SetOne(const string &path, Midi &midi, size_t track, int program) {
    const string why = Why(path, midi, track);
    if (!why.empty())
      return why;
    if (program < 0 || program > 127)
      return "That isn't an instrument.";
    const int channel = ChannelOf(midi.Tracks()[track]);

    // A hand on a channel of its own, which the file hasn't
    if (channel == midi.MovedChannel()) {
      if (!RememberLeft(Progress::SongId(midi.Notes()), program))
        return "It couldn't be remembered.";
      midi.SetInstrument(channel, program);
      return "";
    }

    if (!InFile(path)) {
      map<int, int> chosen = Remembered(Progress::SongId(midi.Notes()));
      chosen[channel] = program;
      if (!Remember(Progress::SongId(midi.Notes()), chosen))
        return "It couldn't be remembered.";
      midi.SetInstrument(channel, program);
      return "";
    }

    File file;
    if (!ReadFile(path, file))
      return "The song can't be read.";

    // Every change of it on that channel, in whichever track of the file
    bool found = false;
    for (vector<Event> &events : file.tracks)
      for (Event &e : events)
        if (IsProgram(e, channel)) {
          e.bytes[1] = static_cast<char>(program);
          found = true;
        }

    // Or one at the start, in the track of its first note
    if (!found) {
      vector<Event> *first = 0;
      unsigned long pulse = 0;
      for (vector<Event> &events : file.tracks)
        for (const Event &e : events)
          if (IsOn(e) && (e.bytes[0] & 0x0F) == channel && (!first || e.pulse < pulse)) {
            first = &events;
            pulse = e.pulse;
            break;
          }
      if (!first)
        return "Its notes aren't in the file as they are.";
      first->insert(first->begin(), Event{ 0, string(1, static_cast<char>(0xC0 | channel)) + static_cast<char>(program) });
    }

    // As it was before the first change
    if (!g_file_test(Backup(path).c_str(), G_FILE_TEST_IS_REGULAR) && !Copy(path, Backup(path)))
      return "A copy of it couldn't be kept, so it wasn't changed.";
    if (!Replace(path, Write(file)))
      return "It couldn't be written.";
    midi.SetInstrument(channel, program);
    return "";
  }

  // The changes of instrument of a channel, in each track of a file
  static vector<vector<Event> > ProgramsOf(const File &file, int channel) {
    vector<vector<Event> > programs;
    for (const vector<Event> &events : file.tracks) {
      programs.push_back({});
      for (const Event &e : events)
        if (IsProgram(e, channel))
          programs.back().push_back(e);
    }
    return programs;
  }

  // The same notes at the same times, so what it had can go back where it was
  static bool SameNotes(const File &a, const File &b) {
    if (a.tracks.size() != b.tracks.size() || a.division != b.division)
      return false;
    for (size_t t = 0; t < a.tracks.size(); ++t) {
      vector<pair<unsigned long, string> > x, y;
      for (const Event &e : a.tracks[t]) if (IsOn(e)) x.push_back({ e.pulse, e.bytes });
      for (const Event &e : b.tracks[t]) if (IsOn(e)) y.push_back({ e.pulse, e.bytes });
      if (x != y)
        return false;
    }
    return true;
  }

  bool Changed(const string &path, const Midi &midi, size_t track) {
    if (track >= midi.Tracks().size())
      return false;
    const int channel = ChannelOf(midi.Tracks()[track]);
    if (channel < 0)
      return false;
    if (channel == midi.MovedChannel())
      return RememberedLeft(Progress::SongId(midi.Notes())) >= 0;
    if (!InFile(path))
      return Remembered(Progress::SongId(midi.Notes())).count(channel) > 0;

    File before, now;
    if (!ReadFile(Backup(path), before) || !ReadFile(path, now))
      return false;
    const auto a = ProgramsOf(before, channel), b = ProgramsOf(now, channel);
    if (a.size() != b.size())
      return true;
    for (size_t t = 0; t < a.size(); ++t) {
      if (a[t].size() != b[t].size())
        return true;
      for (size_t i = 0; i < a[t].size(); ++i)
        if (a[t][i].pulse != b[t][i].pulse || a[t][i].bytes != b[t][i].bytes)
          return true;
    }
    return false;
  }

  string Revert(const string &path, size_t track, Midi &midi) {
    if (track >= midi.Tracks().size())
      return "There's no such track.";
    const int channel = ChannelOf(midi.Tracks()[track]);
    if (channel < 0)
      return "This track has no notes.";

    // Read again, it has the other hand's
    if (channel == midi.MovedChannel())
      return RememberLeft(Progress::SongId(midi.Notes()), -1) ? "" : "It couldn't be forgotten.";

    if (!InFile(path)) {
      map<int, int> chosen = Remembered(Progress::SongId(midi.Notes()));
      chosen.erase(channel);
      return Remember(Progress::SongId(midi.Notes()), chosen) ? "" : "It couldn't be forgotten.";
    }

    File before, now;
    if (!ReadFile(Backup(path), before))
      return "It wasn't changed.";
    if (!ReadFile(path, now))
      return "The song can't be read.";
    if (!SameNotes(before, now))
      return "The song was changed in other ways since, so what it had can't be put back.";

    // As it was, with what was changed since of the other channels
    const auto Differs = [&](int c) {
      const auto a = ProgramsOf(before, c), b = ProgramsOf(now, c);
      for (size_t t = 0; t < a.size(); ++t) {
        if (a[t].size() != b[t].size())
          return true;
        for (size_t i = 0; i < a[t].size(); ++i)
          if (a[t][i].pulse != b[t][i].pulse || a[t][i].bytes != b[t][i].bytes)
            return true;
      }
      return false;
    };
    vector<int> others;
    for (int c = 0; c < 16; ++c)
      if (c != channel && Differs(c))
        others.push_back(c);

    // Nothing else was changed: the copy is the song, and needn't be kept
    if (others.empty()) {
      gchar *contents = 0;
      gsize size = 0;
      if (!g_file_get_contents(Backup(path).c_str(), &contents, &size, 0))
        return "The copy can't be read.";
      const string data(contents, size);
      g_free(contents);
      if (!Replace(path, data))
        return "It couldn't be written.";
      unlink(Backup(path).c_str());
      return "";
    }

    File result = before;
    for (int c : others) {
      const auto programs = ProgramsOf(now, c);
      for (size_t t = 0; t < result.tracks.size(); ++t) {
        vector<Event> &events = result.tracks[t];
        events.erase(remove_if(events.begin(), events.end(), [&](const Event &e) { return IsProgram(e, c); }), events.end());
        for (const Event &p : programs[t]) {
          size_t at = 0;
          while (at < events.size() && events[at].pulse < p.pulse)
            ++at;
          events.insert(events.begin() + at, p);
        }
      }
    }
    return Replace(path, Write(result)) ? "" : "It couldn't be written.";
  }
  bool AnyChanged(const string &path, const Midi &midi) {
    if (midi.MovedChannel() >= 0 && RememberedLeft(Progress::SongId(midi.Notes())) >= 0)
      return true;
    if (!InFile(path))
      return !Remembered(Progress::SongId(midi.Notes())).empty();
    // A copy is only kept while something is changed
    return g_file_test(Backup(path).c_str(), G_FILE_TEST_IS_REGULAR);
  }

  string RevertAll(const string &path, const Midi &midi) {
    if (midi.MovedChannel() >= 0 && !RememberLeft(Progress::SongId(midi.Notes()), -1))
      return "It couldn't be forgotten.";
    if (!InFile(path))
      return Remember(Progress::SongId(midi.Notes()), {}) ? "" : "It couldn't be forgotten.";

    File before, now;
    if (!ReadFile(Backup(path), before))
      return "It wasn't changed.";
    if (!ReadFile(path, now))
      return "The song can't be read.";
    if (!SameNotes(before, now))
      return "The song was changed in other ways since, so what it had can't be put back.";

    gchar *contents = 0;
    gsize size = 0;
    if (!g_file_get_contents(Backup(path).c_str(), &contents, &size, 0))
      return "The copy can't be read.";
    const string data(contents, size);
    g_free(contents);
    if (!Replace(path, data))
      return "It couldn't be written.";
    unlink(Backup(path).c_str());
    return "";
  }
};
