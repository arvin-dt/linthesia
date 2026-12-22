// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __MIDI_H
#define __MIDI_H

#include <iostream>
#include <vector>

#include "Note.h"
#include "MidiTrack.h"
#include "MidiTypes.h"

class MidiError;
class MidiEvent;

typedef std::vector<MidiTrack> MidiTrackList;

typedef std::vector<MidiEvent> MidiEventList;
typedef std::vector<std::pair<size_t, MidiEvent> > MidiEventListWithTrackId;

// NOTE: This library's MIDI loading and handling is destructive.  Perfect
//       1:1 serialization routines will not be possible without quite a
//       bit of additional work.
class Midi {

public:
  static Midi ReadFromFile(const std::string &filename);
  static Midi ReadFromStream(std::istream &stream);

  const std::vector<MidiTrack> &Tracks() const {
    return m_tracks;
  }

  // Like the times of the notes
  microseconds_t TimeOfBeat(double beat) const {
    return GetEventPulseInMicroseconds(static_cast<unsigned long>(beat * m_pulses_per_quarter_note + 0.5),
                                       m_pulses_per_quarter_note);
  }

  unsigned short PulsesPerBeat() const {
    return m_pulses_per_quarter_note;
  }

  const TranslatedNoteSet &Notes() const {
    return m_translated_notes;
  }

  MidiEventListWithTrackId Update(microseconds_t delta_microseconds);
  void GoTo(microseconds_t microsecond_song_position);

  void Reset(microseconds_t lead_in_microseconds, 
	     microseconds_t lead_out_microseconds);

  microseconds_t GetSongPositionInMicroseconds() const {
    return m_microsecond_song_position;
  }

  microseconds_t GetSongInitialPositionInMicroseconds() const {
    return m_microsecond_dead_start_air - m_microsecond_lead_in;
  }


  microseconds_t GetSongLengthInMicroseconds() const;

  microseconds_t GetDeadAirStartOffsetMicroseconds() const {
    return m_microsecond_dead_start_air;
  }

  // This doesn't include lead-in (so it's perfect for a progress bar).
  // (It is also clamped to [0.0, 1.0], so lead-in and lead-out won't give any
  // unexpected results.)
  double GetSongPercentageComplete() const;

  // This will report when the lead-out period is complete.
  bool IsSongOver() const;

  unsigned int AggregateEventsRemain() const;
  unsigned int AggregateEventCount() const;

  unsigned int AggregateNotesRemain() const;
  unsigned int AggregateNoteCount() const;

  const MidiEventMicrosecondList & GetBarLines() const {
   return m_bar_line_usecs;
  }

  // A piano track with both hands can be split in two, at the lowest note of
  // the right hand. The left one becomes the track after it.
  bool CanSplit(size_t track) const;
  bool IsSplit() const { return !m_unsplit.empty(); }
  bool IsSplit(size_t track) const { return IsSplit() && (track == m_split_track || track == m_split_track + 1); }
  size_t SplitTrack() const { return m_split_track; }
  int SplitNote() const { return m_split_note; }

  // Also moves a split. Both hands keep at least a note.
  bool Split(size_t track, int note);

  // Plays a channel with one instrument, in all of its tracks, also those
  // the split hands are made of. The file isn't changed.
  void SetInstrument(int channel, int program);
  void Unsplit();

  // A track gets a channel of its own, which no track has, with the
  // instrument it had: -1 if there's none left. Its channel is moved back
  // with a split. The file isn't changed.
  int MoveToFreeChannel(size_t track);
  // That channel, or -1
  int MovedChannel() const { return m_moved_channel; }

  microseconds_t GetNextBarInMicroseconds(const microseconds_t point) const;

private:
  const static unsigned long DefaultBPM = 120;
  const static microseconds_t OneMinuteInMicroseconds = 60000000;
  const static microseconds_t DefaultUSTempo = OneMinuteInMicroseconds / DefaultBPM;

  static microseconds_t ConvertPulsesToMicroseconds(unsigned long pulses,
                                                    microseconds_t tempo,
                                                    unsigned short pulses_per_quarter_note);

  Midi():
    m_initialized(false), m_microsecond_dead_start_air(0) {

    Reset(0, 0);
  }

  // This is O(n) where n is the number of tempo changes (across all tracks) in
  // the song up to the specified time.  Tempo changes are usually a small number.
  // (Almost always 0 or 1, going up to maybe 30-100 in rare cases.)
  microseconds_t GetEventPulseInMicroseconds(unsigned long event_pulses,
                                             unsigned short pulses_per_quarter_note) const;

  unsigned long FindFirstNotePulse();

  void BuildTempoTrack();

  // Gives each hand its own track, if both share the only track with notes
  void SplitHands();

  // Finds out which hand plays each track
  void DiscoverHands();
  // Once the list of tracks changed
  void UpdateTracks();

  void TranslateNotes(const NoteSet &notes, unsigned short pulses_per_quarter_note);

  bool m_initialized;

  TranslatedNoteSet m_translated_notes;

  // Position can be negative (for lead-in).
  microseconds_t m_microsecond_song_position;
  microseconds_t m_microsecond_base_song_length;

  microseconds_t m_microsecond_lead_in;
  microseconds_t m_microsecond_lead_out;
  microseconds_t m_microsecond_dead_start_air;

  double m_playback_speed;
  MidiTrackList m_tracks;
  MidiEventMicrosecondList m_bar_line_usecs;
  unsigned short m_pulses_per_quarter_note = 1;

  // The track as it was before it was split, if one was
  MidiTrackList m_unsplit;
  size_t m_split_track = 0;
  int m_split_note = 0;
  int m_moved_channel = -1;
};

#endif
