// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "HandEdit.h"
#include "MyMusic.h"
#include "StringUtil.h"

#include <algorithm>
#include <cstdio>
#include <unistd.h>

#include <glib.h>

using namespace std;

namespace HandEdit {

  struct Event {
    unsigned long pulse;
    string bytes;  // with its status, never a running one
  };

  struct File {
    unsigned short format = 1, division = 480;
    vector<vector<Event> > tracks;
  };

  static unsigned long Number(const string &data, size_t at, int bytes) {
    unsigned long n = 0;
    for (int i = 0; i < bytes; ++i)
      n = (n << 8) | static_cast<unsigned char>(data[at + i]);
    return n;
  }

  static bool Variable(const string &data, size_t &at, size_t end, unsigned long &n) {
    n = 0;
    for (int i = 0; i < 4; ++i) {
      if (at >= end)
        return false;
      const unsigned char b = data[at++];
      n = (n << 7) | (b & 0x7F);
      if (!(b & 0x80))
        return true;
    }
    return false;
  }

  static string Variable(unsigned long n) {
    string out(1, static_cast<char>(n & 0x7F));
    while (n >>= 7)
      out.insert(out.begin(), static_cast<char>((n & 0x7F) | 0x80));
    return out;
  }

  static bool Read(const string &data, File &file) {
    if (data.size() < 14 || data.compare(0, 4, "MThd") != 0)
      return false;
    const unsigned long length = Number(data, 4, 4);
    file.format = static_cast<unsigned short>(Number(data, 8, 2));
    const unsigned long count = Number(data, 10, 2);
    file.division = static_cast<unsigned short>(Number(data, 12, 2));
    if (file.division & 0x8000)
      return false;

    size_t at = 8 + length;
    for (unsigned long t = 0; t < count; ++t) {
      if (at + 8 > data.size() || data.compare(at, 4, "MTrk") != 0)
        return false;
      const size_t end = at + 8 + Number(data, at + 4, 4);
      if (end > data.size())
        return false;
      at += 8;
      vector<Event> events;
      unsigned long pulse = 0, delta = 0;
      unsigned char running = 0;
      while (at < end) {
        if (!Variable(data, at, end, delta) || at >= end)
          return false;
        pulse += delta;
        const unsigned char status = data[at];
        if (status == 0xFF || status == 0xF0 || status == 0xF7) {
          const size_t begin = at;
          at += status == 0xFF ? 2 : 1;
          unsigned long size = 0;
          if (at > end || !Variable(data, at, end, size) || at + size > end)
            return false;
          at += size;
          // The end of the track is written again
          if (!(status == 0xFF && static_cast<unsigned char>(data[begin + 1]) == 0x2F))
            events.push_back({ pulse, data.substr(begin, at - begin) });
          continue;
        }
        if (status & 0x80) {
          running = status;
          ++at;
        }
        if (!running)
          return false;
        const size_t size = ((running & 0xF0) == 0xC0 || (running & 0xF0) == 0xD0) ? 1 : 2;
        if (at + size > end)
          return false;
        events.push_back({ pulse, string(1, static_cast<char>(running)) + data.substr(at, size) });
        at += size;
      }
      file.tracks.push_back(events);
      at = end;
    }
    return true;
  }

  static string Write(const File &file) {
    string out = "MThd";
    const auto number = [&](unsigned long n, int bytes) {
      for (int i = bytes - 1; i >= 0; --i)
        out += static_cast<char>((n >> (8 * i)) & 0xFF);
    };
    number(6, 4);
    number(file.format, 2);
    number(file.tracks.size(), 2);
    number(file.division, 2);
    for (const vector<Event> &events : file.tracks) {
      string track;
      unsigned long at = 0;
      for (const Event &e : events) {
        track += Variable(e.pulse - at) + e.bytes;
        at = e.pulse;
      }
      track += string("\x00\xFF\x2F\x00", 4);
      out += "MTrk";
      number(track.size(), 4);
      out += track;
    }
    return out;
  }

  static bool IsOn(const Event &e) {
    return e.bytes.size() == 3 && (e.bytes[0] & 0xF0) == 0x90 && e.bytes[2] != 0;
  }

  static bool IsOff(const Event &e) {
    return e.bytes.size() == 3 && ((e.bytes[0] & 0xF0) == 0x80 || ((e.bytes[0] & 0xF0) == 0x90 && e.bytes[2] == 0));
  }

  static bool ReadFile(const string &path, File &file) {
    gchar *contents = 0;
    gsize size = 0;
    if (!g_file_get_contents(path.c_str(), &contents, &size, 0))
      return false;
    const string data(contents, size);
    g_free(contents);
    return Read(data, file);
  }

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

  // Replaces a file, so that it's either all old or all new
  static bool Replace(const string &path, const string &data) {
    const string temporary = path.substr(0, path.find_last_of('/') + 1) + ".linthesia-hands-" + STRING(getpid());
    if (!g_file_set_contents(temporary.c_str(), data.data(), static_cast<gssize>(data.size()), 0))
      return false;
    if (rename(temporary.c_str(), path.c_str()) != 0) {
      unlink(temporary.c_str());
      return false;
    }
    return true;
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
