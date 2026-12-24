// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __SYNTHS_H
#define __SYNTHS_H

#include <string>
#include <cstddef>

#include "libmidi/MidiTypes.h"

class MidiEvent;

class Midi;
class MidiCommOut;

// What MIDI devices are known to do with sound: keyboards that make none
// (controllers), and pianos with voices of their own, which General MIDI's
// instruments are given as the nearest of them.
namespace Synths {

  // A keyboard without sound of its own, such as Arturia's MiniLab: as an
  // output it plays nothing. Its port for a socket (DIN, Thru) is left out.
  bool IsController(const std::string &device);

  // Whether a piano that's played makes the sound of its keys itself. If not,
  // the game plays every key, the wrong ones too.
  bool MakesSound(const std::string &input);

  // How many keys a controller has, by its name ("Launchkey 37", "MPK249",
  // MiniLab: 25), as one of the sizes the game knows. 0 if it isn't known.
  int KeysOf(const std::string &input);

  // How a device is asked for an instrument: bank select (MSB and LSB, -1
  // for none) and a program change. General MIDI's own, unless it has voices
  // of its own, such as Yamaha's P-155.
  struct Voice {
    int msb = -1, lsb = -1;
    int program = 0;
  };
  Voice For(const std::string &device, int channel, int program);

  // A Yamaha P-155: by its name, or because it sent the bank of one of its
  // own voices once (through a cable that names it USB MIDI). Kept.
  bool IsP155(const std::string &device);

  // What an input sent besides notes: bank selects and programs. True if
  // the piano chose another voice on its panel (it says so with them), and
  // not because the game asked it to.
  bool Heard(const std::string &input, const MidiEvent &ev);
  // A system exclusive message, whole (F0 to F7): the panel data a P-155
  // sends (Function F7.6) is kept, to send it back with another voice
  void HeardSysEx(const unsigned char *data, size_t size);

  // The voice on a piano's panel, as General MIDI's instrument, as far as
  // the game knows; -1 if not known. Your notes sound with it.
  int PanelVoice(const std::string &input);

  // Shows a voice on a P-155's panel, the nearest to an instrument, so the
  // keys play it. Nothing elsewhere, or if it shows that one already.
  void SetPanelVoice(const std::string &input, int program);

  // The instrument of each channel with notes of a song, at a time of it: its
  // last program change until then, or the piano, General MIDI's first. Only
  // the tracks for which played(track) is true.
  template <typename Played>
  void SendPrograms(MidiCommOut &out, const Midi &midi, microseconds_t until, Played played);
};

// Template's body
#include "libmidi/Midi.h"
#include "MidiComm.h"
#include <map>

template <typename Played>
void Synths::SendPrograms(MidiCommOut &out, const Midi &midi, microseconds_t until, Played played) {
  // Drums have no program to go back to
  const static int Drums = 9;
  std::map<int, std::pair<microseconds_t, int> > programs;
  for (size_t t = 0; t < midi.Tracks().size(); ++t) {
    if (!played(t))
      continue;
    const MidiTrack &track = midi.Tracks()[t];
    for (size_t i = 0; i < track.Events().size(); ++i) {
      const MidiEvent &ev = track.Events()[i];
      const microseconds_t when = i < track.EventUsecs().size() ? track.EventUsecs()[i] : 0;
      const int channel = ev.Channel();
      if (ev.Type() == MidiEventType_ProgramChange && when <= until) {
        if (!programs.count(channel) || programs[channel].first <= when)
          programs[channel] = std::make_pair(when, static_cast<int>(ev.ProgramNumber()));
      }
      else if (ev.Type() == MidiEventType_NoteOn && channel != Drums && !programs.count(channel))
        programs[channel] = std::make_pair(-1000000000000LL, 0);
    }
  }
  for (const auto &p : programs)
    out.Write(MidiEvent::Build(MidiEventSimple(static_cast<unsigned char>(0xC0 | p.first),
                                               static_cast<unsigned char>(p.second.second), 0)));
}

#endif // __SYNTHS_H
