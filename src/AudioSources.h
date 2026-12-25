// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __AUDIO_SOURCES_H
#define __AUDIO_SOURCES_H

#include <string>
#include <vector>

// Recordings that aren't files yet: what the computer plays or a microphone
// hears, and the sound of a song on a web page. They become files in My Music,
// which are then read like any recording.
namespace AudioCapture {

  enum Source { Playback, Microphone };

  // The programs that can record from it, the first one that's there first:
  // pw-record, parecord, ffmpeg, and for a microphone also arecord. On a Mac,
  // ffmpeg only, and for what the computer plays only with a loopback device
  // (such as BlackHole) installed.
  std::vector<std::string> Tools(Source source);

  // Looks at the sound devices again (a Mac's): when the recording panel opens
  void Refresh();
  // Clears the device cache so the next call re-scans (macOS only, for tests)
  void ResetDevices();

  // What to install when there's none
  std::string Missing(Source source);

  // Recordings this long are read no more
  const static int MaxSeconds = 20 * 60;
  // Once this much was heard, this much silence ends it. Before that any is fine.
  const static int HeardSeconds = 3, SilentSeconds = 8;

  // Records into folder/name, trying each program until one keeps going.
  // Says why none could, or nothing.
  std::string Start(Source source, const std::string &folder, const std::string &name);

  // Until it's stopped, or stops by itself
  bool IsRecording();
  // Also while the file is made, after that
  bool IsBusy();

  // The program that records, like "pw-record"
  std::string Tool();
  // Of what was recorded
  double Seconds();
  // Since the last that was heard
  double Silence();
  bool Heard();

  // Ends it. The file is made in a while, without the silence before and after.
  void Stop();
  // Ends it, and makes nothing
  void Cancel();

  // Once it's made: the file (wav, or flac if flac or ffmpeg can make it),
  // or empty and why. Why is also said of a file, if it ended by itself for a reason.
  bool Take(std::string &path, std::string &why);
};

namespace AudioLink {

  // yt-dlp, which also needs ffmpeg. Empty if it can't be used.
  std::string Program();
  // What's missing, empty if nothing is
  std::string Missing();

  bool IsLink(const std::string &text);

  // Takes the sound of a web page into folder, in a thread. Only one at a time.
  bool Start(const std::string &url, const std::string &folder);
  bool IsBusy();
  void Cancel();

  // How far it is
  int Percent();

  // Once it ended: the file, or empty and why
  bool Take(std::string &path, std::string &why);
};

#endif // __AUDIO_SOURCES_H
