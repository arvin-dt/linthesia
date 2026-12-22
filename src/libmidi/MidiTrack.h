// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __MIDI_TRACK_H
#define __MIDI_TRACK_H

#include <vector>
#include <iostream>

#include "Note.h"
#include "MidiEvent.h"
#include "MidiUtil.h"

class MidiEvent;

typedef std::vector<MidiEvent> MidiEventList;
typedef std::vector<unsigned long> MidiEventPulsesList;
typedef std::vector<microseconds_t> MidiEventMicrosecondList;

// Which hand a track is meant to be played with
enum TrackHand {
  HandUnknown,
  HandLeft,
  HandRight
};

class MidiTrack {
public:
  static MidiTrack ReadFromStream(std::istream &stream);
  static MidiTrack CreateBlankTrack() {
    return MidiTrack();
  }

  MidiEventList &Events() {
    return m_events;
  }

  MidiEventPulsesList &EventPulses() {
    return m_event_pulses;
  }

  MidiEventMicrosecondList &EventUsecs() {
    return m_event_usecs;
  }

  const MidiEventList &Events() const {
    return m_events;
  }

  const MidiEventPulsesList &EventPulses() const {
    return m_event_pulses;
  }

  const MidiEventMicrosecondList &EventUsecs() const {
    return m_event_usecs;
  }

  void SetEventUsecs(const MidiEventMicrosecondList &event_usecs) {
    m_event_usecs = event_usecs;
  }

  const std::string InstrumentName() const {
    return InstrumentNames[m_instrument_id];
  }

  // A General MIDI program, or InstrumentIdVarious or InstrumentIdPercussion
  int InstrumentId() const {
    return m_instrument_id;
  }

  // Each instrument it changes to, in the order it first does (for Various)
  std::vector<int> Programs() const;

  // Plays the notes of a channel with one instrument, from the start on
  void SetProgram(int channel, int program);

  // Its events of one channel go to another
  void MoveChannel(int from, int to);

  bool IsPercussion() const {
    return m_instrument_id == InstrumentIdPercussion;
  }

  bool IsPiano() const {
    // The first General MIDI family: programs 0 to 7
    return m_instrument_id >= 0 && m_instrument_id < 8;
  }

  // First (non-empty) name given to the track in the file
  std::string TrackName() const;

  // MIDI notes have no hand, so this is set one level up (see Midi)
  void SetHand(TrackHand hand, bool guessed) {
    m_hand = hand;
    m_hand_guessed = guessed;
  }

  TrackHand Hand() const {
    return m_hand;
  }

  // Text to show to the user, empty if unknown.  Guesses end with a "?"
  std::string HandLabel() const;

  double AverageNote() const;

  // If the track is a piano playing on exactly two channels, moves the lower
  // channel to lower_track (leaving the higher one here) and returns true.
  bool SplitPianoChannels(MidiTrack &lower_track);

  // Moves the notes below one to lower_track, for a hand each
  void SplitAt(NoteId note, MidiTrack &lower_track);

  // Both are 0 if there are no notes
  NoteId LowestNote() const;
  NoteId HighestNote() const;

  const NoteSet &Notes() const {
    return m_note_set;
  }

  const std::string LastText() const
  {
    return m_last_event == -1 ? "" : m_events[m_last_event].Text();
  }

  void SetTrackId(size_t track_id);

  // Reports whether this track contains any Note-On MIDI events
  // (vs. just being an information track with a title or copyright)
  bool hasNotes() const {
    return (m_note_set.size() > 0);
  }

  void Reset();
  MidiEventList Update(microseconds_t delta_microseconds);
  void GoTo(microseconds_t microsecond_song_position);

  unsigned int AggregateEventsRemain() const {
    return static_cast<unsigned int>(m_events.size() - (m_last_event + 1));
  }

  unsigned int AggregateEventCount() const {
    return static_cast<unsigned int>(m_events.size());
  }

  unsigned int AggregateNotesRemain() const {
    return m_notes_remaining;
  }

  unsigned int AggregateNoteCount() const {
    return static_cast<unsigned int>(m_note_set.size());
  }

private:
  MidiTrack() :
    m_instrument_id(0),
    m_hand(HandUnknown),
    m_hand_guessed(false) {

    Reset();
  }

  void BuildNoteSet();
  void DiscoverInstrument();

  MidiEventList m_events;
  MidiEventPulsesList m_event_pulses;
  MidiEventMicrosecondList m_event_usecs;

  NoteSet m_note_set;

  int m_instrument_id;

  TrackHand m_hand;
  bool m_hand_guessed;

  microseconds_t m_running_microseconds;
  long m_last_event;

  unsigned int m_notes_remaining;
};

#endif
