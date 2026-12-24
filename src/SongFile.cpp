// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "SongFile.h"
#include "StringUtil.h"

#include <cstdio>
#include <unistd.h>

#include <glib.h>

using namespace std;

namespace SongFile {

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

  bool Read(const string &data, File &file) {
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

  string Write(const File &file) {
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

  bool IsOn(const Event &e) {
    return e.bytes.size() == 3 && (e.bytes[0] & 0xF0) == 0x90 && e.bytes[2] != 0;
  }

  bool IsOff(const Event &e) {
    return e.bytes.size() == 3 && ((e.bytes[0] & 0xF0) == 0x80 || ((e.bytes[0] & 0xF0) == 0x90 && e.bytes[2] == 0));
  }

  bool ReadFile(const string &path, File &file) {
    gchar *contents = 0;
    gsize size = 0;
    if (!g_file_get_contents(path.c_str(), &contents, &size, 0))
      return false;
    const string data(contents, size);
    g_free(contents);
    return Read(data, file);
  }

  bool Replace(const string &path, const string &data) {
    const string temporary = path.substr(0, path.find_last_of('/') + 1) + ".linthesia-edit-" + STRING(getpid());
    if (!g_file_set_contents(temporary.c_str(), data.data(), static_cast<gssize>(data.size()), 0))
      return false;
    if (rename(temporary.c_str(), path.c_str()) != 0) {
      unlink(temporary.c_str());
      return false;
    }
    return true;
  }

};
