// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __BUILT_IN_SYNTH_H
#define __BUILT_IN_SYNTH_H

// A General MIDI synth of the game's own, for where the system has none that
// is a MIDI device (Android): TinySoundFont, with a soundfont, through
// AAudio on Android, else SDL's audio. macOS has its own (MidiCommMac.cpp),
// Linux FluidSynth.
namespace BuiltInSynth {

  // Loads the soundfont (a file, or on Android one in the APK's assets)
  // and opens the speakers. False if either can't be done.
  bool Start(const char *soundfont);
  void Stop();
  bool Started();

  // A message of MIDI 1.0: notes and programs; others are left out
  void Send(unsigned char status, unsigned char b1, unsigned char b2);

  // Every note stops, as when a key is let go
  void AllOff();
}

#endif // __BUILT_IN_SYNTH_H
