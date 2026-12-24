// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "SongTrim.h"
#include "HandEdit.h"
#include "MyMusic.h"
#include "SongFile.h"

#include <deque>
#include <map>
#include <unistd.h>

#include <glib.h>

using namespace std;
using namespace SongFile;

namespace SongTrim {

  string Backup(const string &path) {
    const size_t slash = path.find_last_of('/');
    return path.substr(0, slash + 1) + "." + path.substr(slash + 1) + ".before-trim";
  }

  bool HasBackup(const string &path) {
    return g_file_test(Backup(path).c_str(), G_FILE_TEST_IS_REGULAR);
  }

  string Why(const string &path) {
    if (path.empty() || !MyMusic::CanRename(path))
      return "Only songs of yours in My Music can be trimmed.";
    File file;
    return ReadFile(path, file) ? "" : "The song can't be read.";
  }

  // The first pulse at or after a time
  static unsigned long PulseAt(const Midi &midi, microseconds_t time, unsigned long last) {
    const double per_beat = midi.PulsesPerBeat();
    unsigned long low = 0, high = last + 1;
    while (low < high) {
      const unsigned long middle = low + (high - low) / 2;
      if (midi.TimeOfBeat(middle / per_beat) < time)
        low = middle + 1;
      else
        high = middle;
    }
    return low;
  }

  // What starts before is dropped, but what it sets (tempo, sounds, pedals)
  // is kept at the start. Notes that begin before the end are kept whole.
  static bool Cut(File &file, unsigned long from, unsigned long to) {
    bool notes = false;
    for (vector<Event> &events : file.tracks) {
      vector<Event> kept;
      // Of each channel and key, whether the notes that sound were kept, in order
      map<int, deque<bool> > sounding;
      for (Event e : events) {
        const int key = e.bytes.size() == 3 ? ((e.bytes[0] & 0x0F) << 8) | static_cast<unsigned char>(e.bytes[1]) : -1;
        if (IsOn(e)) {
          const bool keep = e.pulse >= from && e.pulse < to;
          sounding[key].push_back(keep);
          if (!keep)
            continue;
          notes = true;
        }
        else if (IsOff(e)) {
          deque<bool> &waiting = sounding[key];
          const bool keep = !waiting.empty() && waiting.front();
          if (!waiting.empty())
            waiting.pop_front();
          if (!keep)
            continue;
        }
        else if (e.pulse >= to)
          continue;

        e.pulse = e.pulse < from ? 0 : e.pulse - from;
        kept.push_back(e);
      }
      events = kept;
    }
    return notes;
  }

  static bool Copy(const string &from, const string &to) {
    gchar *contents = 0;
    gsize size = 0;
    const bool copied = g_file_get_contents(from.c_str(), &contents, &size, 0) &&
                        g_file_set_contents(to.c_str(), contents, static_cast<gssize>(size), 0);
    g_free(contents);
    return copied;
  }

  string Trim(const string &path, const Midi &midi, microseconds_t from, microseconds_t to) {
    const string why = Why(path);
    if (!why.empty())
      return why;
    File file;
    if (!ReadFile(path, file))
      return "The song can't be read.";

    unsigned long last = 0;
    for (const vector<Event> &events : file.tracks)
      if (!events.empty())
        last = max(last, events.back().pulse);
    const unsigned long first_pulse = PulseAt(midi, from, last), end_pulse = PulseAt(midi, to, last);
    if (first_pulse == 0 && end_pulse > last)
      return "That's the whole song already.";
    if (!Cut(file, first_pulse, end_pulse))
      return "There would be no notes left.";

    // As it was before the first trim
    if (!HasBackup(path) && !Copy(path, Backup(path)))
      return "A copy of it couldn't be kept, so it wasn't trimmed.";
    if (!Replace(path, Write(file)))
      return "It couldn't be written.";

    // So that undoing the hands keeps it trimmed
    File before;
    if (HandEdit::HasBackup(path) && ReadFile(HandEdit::Backup(path), before) && Cut(before, first_pulse, end_pulse))
      Replace(HandEdit::Backup(path), Write(before));
    return "";
  }

  string Restore(const string &path) {
    if (!HasBackup(path))
      return "It wasn't trimmed.";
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
