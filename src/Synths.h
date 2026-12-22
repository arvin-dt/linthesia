// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __SYNTHS_H
#define __SYNTHS_H

#include <string>

#include "libmidi/MidiTypes.h"

class Midi;
class MidiCommOut;

// What MIDI devices are known to do with sound: keyboards that make none
// (controllers), and the instruments a song's channels have.
namespace Synths {

  // A keyboard without sound of its own, such as Arturia's MiniLab: as an
  // output it plays nothing. Its port for a socket (DIN, Thru) is left out.
  bool IsController(const std::string &device);

  // Whether a piano that's played makes the sound of its keys itself. If not,
  // the game plays every key, the wrong ones too.
  bool MakesSound(const std::string &input);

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
