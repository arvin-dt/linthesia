// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Tape.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <iostream>
#include <unistd.h>

using namespace std;

const microseconds_t Tape::Forever = numeric_limits<microseconds_t>::max();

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

  // The split at the end goes on
  m_splits.erase(m_length > 0 ? m_splits.lower_bound(m_length) : m_splits.begin(), m_splits.end());
}

void Tape::Overwrite(microseconds_t from, microseconds_t to, const vector<TapeNote> &notes) {
  EraseBetween(from, to);
  m_notes.insert(m_notes.end(), notes.begin(), notes.end());
  stable_sort(m_notes.begin(), m_notes.end(),
              [](const TapeNote &a, const TapeNote &b) { return a.start < b.start; });
  m_length = max(m_length, to);
}

int Tape::SplitAt(microseconds_t time, int otherwise) const {
  auto i = m_splits.upper_bound(time);
  return i == m_splits.begin() ? otherwise : (--i)->second;
}

void Tape::MoveSplit(microseconds_t from, microseconds_t to, int note) {
  if (from >= to)
    return;

  if (to < m_length) {
    const int after = SplitAt(to, -1);
    if (after >= 0)
      m_splits[to] = after;
  }
  else
    to = Forever;

  m_splits.erase(m_splits.lower_bound(from), m_splits.lower_bound(to));
  m_splits[from] = note;
}

void Tape::SetSplit(microseconds_t from, microseconds_t to, int note) {
  MoveSplit(from, to, note);
  for (TapeNote &n : m_notes)
    if (n.start >= from && n.start < to)
      n.left = (n.note < note);
}

bool Tape::SwapHand(microseconds_t start, microseconds_t end, int note) {
  for (TapeNote &n : m_notes) {
    if (n.start == start && n.end == end && n.note == note) {
      n.left = !n.left;
      return true;
    }
  }
  return false;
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

const static int PulsesPerBeat = 480;

static void Name(string &out, const string &name) {
  out += string("\x00\xFF\x03", 3);
  Delta(out, name.size());
  out += name;
}

static void WriteNotes(string &out, const vector<TapeNote> &notes, unsigned long tempo, int channel = 0, int program = 0) {
  struct Event { unsigned long pulse; bool on; TapeNote note; };
  vector<Event> events;
  for (const TapeNote &n : notes) {
    const unsigned long on = static_cast<unsigned long>(n.start * PulsesPerBeat / static_cast<long long>(tempo));
    const unsigned long off = static_cast<unsigned long>(n.end * PulsesPerBeat / static_cast<long long>(tempo));
    events.push_back({ on, true, n });
    events.push_back({ max(off, on + 1), false, n });
  }

  // Notes end before others start
  stable_sort(events.begin(), events.end(), [](const Event &a, const Event &b) {
    return a.pulse != b.pulse ? a.pulse < b.pulse : a.on < b.on;
  });

  // Its instrument, the piano unless another was chosen
  out += string(1, '\0');
  Number(out, 0xC0 | channel, 1);
  Number(out, program & 0x7F, 1);

  unsigned long last = 0;
  for (const Event &e : events) {
    Delta(out, e.pulse - last);
    last = e.pulse;
    Number(out, (e.on ? 0x90 : 0x80) | channel, 1);
    Number(out, e.note.note, 1);
    Number(out, e.on ? e.note.velocity : 0, 1);
  }
}

bool Tape::Save(const string &path, int bpm, int beats, bool hands, int right_program, int left_program) const {
  const unsigned long tempo = 60000000 / bpm;

  vector<TapeNote> left, right;
  for (const TapeNote &n : m_notes)
    (n.left ? left : right).push_back(n);

  // Tempo and time signature, before everything else
  vector<string> tracks(1, string("\x00\xFF\x51\x03", 4));
  Number(tracks[0], tempo, 3);
  tracks[0] += string("\x00\xFF\x58\x04", 4);
  Number(tracks[0], beats, 1);
  tracks[0] += string("\x02\x18\x08", 3);

  if (hands && !left.empty() && !right.empty()) {
    tracks.resize(3);
    Name(tracks[1], "Right Hand");
    WriteNotes(tracks[1], right, tempo, 0, right_program);
    Name(tracks[2], "Left Hand");
    WriteNotes(tracks[2], left, tempo, left_program == right_program ? 0 : 1, left_program);
  }
  else
    WriteNotes(tracks[0], m_notes, tempo, 0, hands && right.empty() ? left_program : right_program);

  string file = "MThd";
  Number(file, 6, 4);
  Number(file, tracks.size() > 1 ? 1 : 0, 2);
  Number(file, tracks.size(), 2);
  Number(file, PulsesPerBeat, 2);
  for (string &track : tracks) {
    track += string("\x00\xFF\x2F\x00", 4);
    file += "MTrk";
    Number(file, track.size(), 4);
    file += track;
  }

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
