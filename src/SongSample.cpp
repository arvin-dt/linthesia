// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "SongSample.h"
#include "SongInstrument.h"
#include "Synths.h"
#include "Devices.h"
#include "VolumeSlider.h"

#include "MidiComm.h"

using namespace std;

string SongSample::Start(SharedState &state, const string &path) {
  Stop(state);

  // Nothing chose an output yet, if no song was opened
  if (!state.midi_out) {
    MidiCommOut::UpdateDeviceList();
    state.midi_out = Devices::OpenLastOutput();
  }
  if (!state.midi_out)
    return "Open a song to choose a sound output";

  try {
    m_midi.reset(new Midi(Midi::ReadFromFile(path)));
  }
  catch (const MidiError &) {
    return "This song can't be read";
  }

  // With the instruments chosen for it, and not those of the last song
  SongInstrument::ApplyRemembered(*m_midi);
  const microseconds_t LeadIn = 250000;
  m_midi->Reset(LeadIn, LeadIn);
  Synths::SendPrograms(*state.midi_out, *m_midi, m_midi->GetSongPositionInMicroseconds(), [](size_t) { return true; });
  m_path = path;
  m_left = SampleLength + LeadIn;
  return "";
}

void SongSample::Update(SharedState &state, microseconds_t delta_microseconds) {
  if (!m_midi || !state.midi_out)
    return;

  const MidiEventListWithTrackId evs = m_midi->Update(delta_microseconds);
  for (MidiEventListWithTrackId::const_iterator i = evs.begin(); i != evs.end(); ++i) {
    MidiEvent ev = i->second;
    if (ev.Type() == MidiEventType_NoteOn)
      ev.SetVelocity(VolumeSlider::Velocity(ev.NoteVelocity(), state.base_volume));
    state.midi_out->Write(ev);
  }

  m_left -= delta_microseconds;
  if (m_left <= 0 || m_midi->IsSongOver())
    Stop(state);
}

void SongSample::Stop(SharedState &state) {
  if (!m_midi)
    return;

  m_midi.reset();
  m_path = "";
  if (state.midi_out)
    state.midi_out->Reset();
}
