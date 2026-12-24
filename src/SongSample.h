// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __SONG_SAMPLE_H
#define __SONG_SAMPLE_H

#include <memory>
#include <string>

#include "SharedState.h"
#include "libmidi/Midi.h"

// The first few seconds of a song, on the output, as Sample beside a song
// in the library or in Progress plays it
class SongSample {
public:
  // Empty if it plays, or else why not
  std::string Start(SharedState &state, const std::string &path);

  // Once per frame
  void Update(SharedState &state, microseconds_t delta_microseconds);

  void Stop(SharedState &state);

  bool IsPlaying() const { return m_midi != nullptr; }
  bool IsPlaying(const std::string &path) const { return m_midi && m_path == path; }

private:
  std::unique_ptr<Midi> m_midi;
  std::string m_path;
  microseconds_t m_left = 0;
};

#endif // __SONG_SAMPLE_H
