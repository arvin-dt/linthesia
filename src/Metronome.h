// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __METRONOME_H
#define __METRONOME_H

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#include "libmidi/MidiTypes.h"
#include "MidiComm.h"

// Beats are counted from time 0, which may be anywhere
class Metronome {
public:
  const static int MinBpm = 30, MaxBpm = 300;

  // Settings of the current profile
  void Load();
  void Save() const;

  void ChangeBpm(int by);
  void NextBeats();

  microseconds_t BeatLength() const { return 60000000 / bpm; }
  microseconds_t BarLength() const { return BeatLength() * beats; }

  ~Metronome() { Stop(); }

  // It clicks from a thread, since a window in the background
  // may be drawn too rarely to keep the beat
  void Start(MidiCommOut *out);
  void Stop();

  // Tells where the time is now, and how fast it goes. Until the next
  // call it goes on like this, up to the end.
  void Sync(microseconds_t position, double rate, microseconds_t end, double volume);

  // Which beat of its bar it is, from 0
  int BeatAt(microseconds_t time) const;

  bool on = false;
  int bpm = 100;
  int beats = 4;

private:
  typedef std::chrono::steady_clock Clock;

  // What the thread goes by
  struct Timing {
    bool on = false;
    microseconds_t position = 0, end = 0, length = 1;
    Clock::time_point at;
    double rate = 1.0, volume = 1.0;
    int beats = 4;
  };

  long long BeatCount(microseconds_t time) const;
  void Run();

  MidiCommOut *m_out = 0;
  std::thread m_thread;
  std::mutex m_mutex;
  std::condition_variable m_changed;
  bool m_quit = false;
  Timing m_timing;
  long long m_next = 0;  // beat to click
};

#endif // __METRONOME_H
