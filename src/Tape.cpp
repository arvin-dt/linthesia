// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "Tape.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <iostream>
#include <unistd.h>

using namespace std;

void Tape::EraseBetween(microseconds_t from, microseconds_t to) {
  vector<TapeNote> kept;
  for (TapeNote n : m_notes) {
    if (n.start >= from && n.start < to)
      continue;

    // Held into what is erased
    if (n.start < from)
      n.end = min(n.end, from);
    kept.push_back(n);
  }
  m_notes = kept;
}

void Tape::EraseFrom(microseconds_t from) {
  EraseBetween(from, m_length + 1);
  m_length = min(m_length, max<microseconds_t>(0, from));
}

void Tape::Overwrite(microseconds_t from, microseconds_t to, const vector<TapeNote> &notes) {
  EraseBetween(from, to);
  m_notes.insert(m_notes.end(), notes.begin(), notes.end());
  stable_sort(m_notes.begin(), m_notes.end(),
              [](const TapeNote &a, const TapeNote &b) { return a.start < b.start; });
  m_length = max(m_length, to);
}

static void Number(string &out, unsigned long value, int bytes) {
  while (bytes-- > 0)
    out += static_cast<char>((value >> (8 * bytes)) & 0xFF);
}

static void Delta(string &out, unsigned long value) {
  string bytes(1, static_cast<char>(value & 0x7F));
  while (value >>= 7)
    bytes.insert(bytes.begin(), static_cast<char>((value & 0x7F) | 0x80));
  out += bytes;
}

bool Tape::Save(const string &path, int bpm, int beats) const {
  const static int PulsesPerBeat = 480;
  const unsigned long tempo = 60000000 / bpm;

  // (pulse, on, index): notes end before others start
  struct Event { unsigned long pulse; bool on; TapeNote note; };
  vector<Event> events;
  for (const TapeNote &n : m_notes) {
    const unsigned long on = static_cast<unsigned long>(n.start * PulsesPerBeat / static_cast<long long>(tempo));
    const unsigned long off = static_cast<unsigned long>(n.end * PulsesPerBeat / static_cast<long long>(tempo));
    events.push_back({ on, true, n });
    events.push_back({ max(off, on + 1), false, n });
  }
  stable_sort(events.begin(), events.end(), [](const Event &a, const Event &b) {
    return a.pulse != b.pulse ? a.pulse < b.pulse : a.on < b.on;
  });

  // Tempo, time signature and a piano
  string track("\x00\xFF\x51\x03", 4);
  Number(track, tempo, 3);
  track += string("\x00\xFF\x58\x04", 4);
  Number(track, beats, 1);
  track += string("\x02\x18\x08", 3);
  track += string("\x00\xC0\x00", 3);

  unsigned long last = 0;
  for (const Event &e : events) {
    Delta(track, e.pulse - last);
    last = e.pulse;
    Number(track, e.on ? 0x90 : 0x80, 1);
    Number(track, e.note.note, 1);
    Number(track, e.on ? e.note.velocity : 0, 1);
  }
  track += string("\x00\xFF\x2F\x00", 4);

  string file = "MThd";
  Number(file, 6, 4);
  Number(file, 0, 2);
  Number(file, 1, 2);
  Number(file, PulsesPerBeat, 2);
  file += "MTrk";
  Number(file, track.size(), 4);
  file += track;

  // Fails if it exists
  const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
  FILE *f = fd < 0 ? 0 : fdopen(fd, "wb");
  if (!f) {
    if (fd >= 0)
      close(fd);
    return false;
  }

  const bool written = fwrite(file.data(), 1, file.size(), f) == file.size();
  const bool closed = fclose(f) == 0;
  if (!written || !closed) {
    cerr << "Could not write " << path << endl;
    remove(path.c_str());
  }
  return written && closed;
}
