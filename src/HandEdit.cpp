// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "HandEdit.h"
#include "SongFile.h"
#include "MyMusic.h"
#include "StringUtil.h"

#include <algorithm>
#include <cstdio>
#include <unistd.h>

#include <glib.h>

using namespace std;

namespace HandEdit {

  using namespace SongFile;

  string Backup(const string &path) {
    const size_t slash = path.find_last_of('/');
    return path.substr(0, slash + 1) + "." + path.substr(slash + 1) + ".before-hands";
  }

  bool HasBackup(const string &path) {
    return g_file_test(Backup(path).c_str(), G_FILE_TEST_IS_REGULAR);
  }

  string Why(const Midi &midi, const string &path) {
    if (path.empty() || !MyMusic::CanRename(path))
      return "Only songs of yours in My Music can be changed.";
    if (midi.IsSplit())
      return "The hands are split by the game here: Join them in Choose tracks first.";

    File file;
    if (!ReadFile(path, file))
      return "The song can't be read.";
    // The game keeps the file's tracks in order, and adds one for the tempo
    if (file.tracks.size() + 1 != midi.Tracks().size())
      return "Its hands aren't tracks of its own: use Split hands in Choose tracks.";

    bool left = false, right = false;
    for (const MidiTrack &t : midi.Tracks())
      if (t.hasNotes() && !t.IsPercussion()) {
        left = left || t.Hand() == HandLeft;
        right = right || t.Hand() == HandRight;
      }
    return left && right ? "" : "It doesn't have a track for each hand.";
  }

  int OtherHand(const Midi &midi, size_t track) {
    if (track >= midi.Tracks().size())
      return -1;
    const TrackHand mine = midi.Tracks()[track].Hand();
    if (mine == HandUnknown)
      return -1;
    int found = -1;
    for (size_t i = 0; i < midi.Tracks().size(); ++i) {
      const MidiTrack &t = midi.Tracks()[i];
      if (i != track && t.hasNotes() && !t.IsPercussion() && t.Hand() != HandUnknown && t.Hand() != mine) {
        if (found >= 0)
          return -1;
        found = static_cast<int>(i);
      }
    }
    return found;
  }

  string Move(const string &path, const Midi &midi, const TranslatedNote &note, size_t to) {
    const string why = Why(midi, path);
    if (!why.empty())
      return why;
    const size_t from = note.track_id;
    File file;
    if (!ReadFile(path, file) || from >= file.tracks.size() || to >= file.tracks.size() || from == to)
      return "The song can't be read.";

    // Where the note begins in the file
    long long pulse = -1;
    const double per_beat = midi.PulsesPerBeat();
    for (const Note &n : midi.Tracks()[from].Notes())
      if (n.note_id == note.note_id && midi.TimeOfBeat(n.start / per_beat) == note.start) {
        pulse = static_cast<long long>(n.start);
        break;
      }
    if (pulse < 0)
      return "That note isn't in the file as it is.";

    vector<Event> &mine = file.tracks[from];
    size_t on = mine.size(), off = mine.size();
    for (size_t i = 0; i < mine.size() && on == mine.size(); ++i)
      if (static_cast<long long>(mine[i].pulse) == pulse && IsOn(mine[i]) &&
          static_cast<unsigned char>(mine[i].bytes[1]) == note.note_id)
        on = i;
    for (size_t i = on + 1; i < mine.size(); ++i)
      if (IsOff(mine[i]) && mine[i].bytes[1] == mine[on].bytes[1] && (mine[i].bytes[0] & 0x0F) == (mine[on].bytes[0] & 0x0F)) {
        off = i;
        break;
      }
    if (on == mine.size() || off == mine.size())
      return "That note isn't in the file as it is.";

    // On the channel the other hand plays on
    vector<Event> &other = file.tracks[to];
    int channel = mine[on].bytes[0] & 0x0F;
    for (const Event &e : other)
      if (IsOn(e)) {
        channel = e.bytes[0] & 0x0F;
        break;
      }
    Event start = mine[on], end = mine[off];
    start.bytes[0] = static_cast<char>((start.bytes[0] & 0xF0) | channel);
    end.bytes[0] = static_cast<char>((end.bytes[0] & 0xF0) | channel);
    mine.erase(mine.begin() + off);
    mine.erase(mine.begin() + on);

    // Ends before what begins at the same time, and begins after
    const auto at_end = [&](unsigned long p, bool ends) {
      size_t i = 0;
      while (i < other.size() && (other[i].pulse < p || (other[i].pulse == p && (!ends || !IsOn(other[i])))))
        ++i;
      return i;
    };
    other.insert(other.begin() + at_end(start.pulse, false), start);
    other.insert(other.begin() + at_end(end.pulse, true), end);

    // As it was before the first change
    if (!HasBackup(path)) {
      gchar *contents = 0;
      gsize size = 0;
      if (!g_file_get_contents(path.c_str(), &contents, &size, 0) ||
          !g_file_set_contents(Backup(path).c_str(), contents, static_cast<gssize>(size), 0)) {
        g_free(contents);
        return "A copy of it couldn't be kept, so it wasn't changed.";
      }
      g_free(contents);
    }
    return Replace(path, Write(file)) ? "" : "It couldn't be written.";
  }

  string Restore(const string &path) {
    if (!HasBackup(path))
      return "It wasn't changed.";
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
