// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Metronome.h"
#include "ProfileSettings.h"
#include "VolumeSlider.h"

#include <algorithm>

using namespace std;

const static char *FileName = "metronome.ini";
const static char *Group = "metronome";
const static int BeatChoices[] = { 2, 3, 4, 6 };

void Metronome::Load() {
  GKeyFile *file = g_key_file_new();
  if (ProfileSettings::ReadOwn(file, FileName)) {
    on = g_key_file_get_boolean(file, Group, "on", nullptr);

    const int saved_bpm = g_key_file_get_integer(file, Group, "bpm", nullptr);
    if (saved_bpm >= MinBpm && saved_bpm <= MaxBpm)
      bpm = saved_bpm;

    const int saved_beats = g_key_file_get_integer(file, Group, "beats", nullptr);
    if (find(begin(BeatChoices), end(BeatChoices), saved_beats) != end(BeatChoices))
      beats = saved_beats;
  }
  g_key_file_free(file);
}

void Metronome::Save() const {
  GKeyFile *file = g_key_file_new();
  if (ProfileSettings::ReadOwn(file, FileName)) {
    g_key_file_set_boolean(file, Group, "on", on);
    g_key_file_set_integer(file, Group, "bpm", bpm);
    g_key_file_set_integer(file, Group, "beats", beats);
    ProfileSettings::WriteOwn(file, FileName);
  }
  g_key_file_free(file);
}

void Metronome::ChangeBpm(int by) {
  bpm = max(int(MinBpm), min(int(MaxBpm), bpm + by));
}

void Metronome::NextBeats() {
  const int *next = upper_bound(begin(BeatChoices), end(BeatChoices), beats);
  beats = (next == end(BeatChoices)) ? BeatChoices[0] : *next;
}

// Rounded down, also before 0
long long Metronome::BeatCount(microseconds_t time) const {
  const long long length = BeatLength();
  return time >= 0 ? time / length : -((length - 1 - time) / length);
}

int Metronome::BeatAt(microseconds_t time) const {
  return static_cast<int>(((BeatCount(time) % beats) + beats) % beats);
}

void Metronome::Start(MidiCommOut *out) {
  Stop();
  if (!out)
    return;

  m_out = out;
  m_quit = false;
  m_timing = Timing();
  m_thread = thread(&Metronome::Run, this);
}

void Metronome::Stop() {
  if (!m_thread.joinable())
    return;

  {
    lock_guard<mutex> lock(m_mutex);
    m_quit = true;
  }
  m_changed.notify_one();
  m_thread.join();
  m_out = 0;
}

void Metronome::Sync(microseconds_t position, double rate, microseconds_t end, double volume) {
  // Further off than this, the time was changed
  const static microseconds_t Tolerance = 30000;

  {
    lock_guard<mutex> lock(m_mutex);
    const Clock::time_point now = Clock::now();
    Timing &t = m_timing;

    const double passed = chrono::duration<double, micro>(now - t.at).count();
    const double off = position - (t.position + passed * t.rate);
    const bool jumped = !t.on || t.length != BeatLength() || t.beats != beats ||
                        off > Tolerance || off < -Tolerance;

    t.on = on;
    t.position = position;
    t.end = end;
    t.length = BeatLength();
    t.at = now;
    t.rate = rate;
    t.volume = volume;
    t.beats = beats;

    // The first beat from here on
    if (jumped)
      m_next = BeatCount(position - 1) + 1;
  }
  m_changed.notify_one();
}

void Metronome::Run() {
  // Later than this, a beat is better left out
  const static chrono::milliseconds TooLate(100);

  unique_lock<mutex> lock(m_mutex);
  while (!m_quit) {
    const Timing &t = m_timing;
    const microseconds_t beat = m_next * t.length;
    if (!t.on || beat > t.end) {
      m_changed.wait(lock);
      continue;
    }

    const chrono::duration<double, micro> left((beat - t.position) / t.rate);
    const Clock::time_point due = t.at + chrono::duration_cast<Clock::duration>(left);
    if (Clock::now() < due) {
      m_changed.wait_until(lock, due);
      continue;
    }

    if (Clock::now() - due < TooLate) {
      // Wood blocks, on the percussion channel. They end by themselves.
      const int note = m_next % t.beats == 0 ? 76 : 77;
      m_out->Write(MidiEvent::Build(MidiEventSimple(0x99, note, VolumeSlider::Velocity(100, t.volume))));
      m_out->Write(MidiEvent::Build(MidiEventSimple(0x89, note, 0)));
    }
    ++m_next;
  }
}
