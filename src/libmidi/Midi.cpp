// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "Midi.h"

#include <cctype>
#include "MidiEvent.h"
#include "MidiTrack.h"
#include "MidiUtil.h"

#include <fstream>
#include <map>
#include <stdint.h>

using namespace std;

Midi Midi::ReadFromFile(const string &filename) {

  fstream file(filename.c_str(), ios::in | ios::binary);

  if (!file.good())
    throw MidiError(MidiError_BadFilename);

  Midi m;

  try {
    m = ReadFromStream(file);
  }

  catch (const MidiError &) {
    // Close our file resource before handing the error up
    file.close();
    throw;
  }

  return m;
}

Midi Midi::ReadFromStream(istream &stream) {
  Midi m;

  // header_id is always "MThd" by definition
  const static string MidiFileHeader = "MThd";
  const static string RiffFileHeader = "RIFF";

  // I could use (MidiFileHeader.length() + 1), but then this has to be
  // dynamically allocated.  More hassle than it's worth.  MIDI is well
  // defined and will always have a 4-byte header.  We use 5 so we get
  // free null termination.
  char           header_id[5] = { 0, 0, 0, 0, 0 };
  uint32_t header_length;
  unsigned short format;
  unsigned short track_count;
  unsigned short time_division;

  stream.read(header_id, static_cast<streamsize>(MidiFileHeader.length()));
  string header(header_id);
  if (header != MidiFileHeader) {
    if (header != RiffFileHeader)
      throw MidiError(MidiError_UnknownHeaderType);

    else {
      // We know how to support RIFF files
      unsigned long throw_away;
      stream.read(reinterpret_cast<char*>(&throw_away), sizeof(unsigned long)); // RIFF length
      stream.read(reinterpret_cast<char*>(&throw_away), sizeof(unsigned long)); // "RMID"
      stream.read(reinterpret_cast<char*>(&throw_away), sizeof(unsigned long)); // "data"
      stream.read(reinterpret_cast<char*>(&throw_away), sizeof(unsigned long)); // data size

      // Call this recursively, without the RIFF header this time
      return ReadFromStream(stream);
    }
  }

  stream.read(reinterpret_cast<char*>(&header_length), sizeof(uint32_t));
  stream.read(reinterpret_cast<char*>(&format),        sizeof(unsigned short));
  stream.read(reinterpret_cast<char*>(&track_count),   sizeof(unsigned short));
  stream.read(reinterpret_cast<char*>(&time_division), sizeof(unsigned short));

  if (stream.fail())
    throw MidiError(MidiError_NoHeader);

  // Chunk Size is always 6 by definition
  const static unsigned int MidiFileHeaderChunkLength = 6;

  header_length = BigToSystem32(header_length);
  if (header_length != MidiFileHeaderChunkLength)
    throw MidiError(MidiError_BadHeaderSize);

  enum MidiFormat { MidiFormat0 = 0, MidiFormat1, MidiFormat2 };

  format = BigToSystem16(format);
  if (format == MidiFormat2) {
    // MIDI 0: All information in 1 track
    // MIDI 1: Multiple tracks intended to be played simultaneously
    // MIDI 2: Multiple tracks intended to be played separately
    //
    // We do not support MIDI 2 at this time
    throw MidiError(MidiError_Type2MidiNotSupported);
  }

  track_count = BigToSystem16(track_count);
  if (format == 0 && track_count != 1)
    // MIDI 0 has only 1 track by definition
    throw MidiError(MidiError_BadType0Midi);

  // Time division can be encoded two ways based on a bit-flag:
  // - pulses per quarter note (15-bits)
  // - SMTPE frames per second (7-bits for SMPTE frame count and 8-bits for clock ticks per frame)
  time_division = BigToSystem16(time_division);
  bool in_smpte = ((time_division & 0x8000) != 0);

  if (in_smpte)
    throw MidiError(MidiError_SMTPETimingNotImplemented);

  // Times couldn't be calculated
  if (time_division == 0)
    throw MidiError(MidiError_BadHeaderSize);

  // We ignore the possibility of SMPTE timing, so we can
  // use the time division value directly as PPQN.
  unsigned short pulses_per_quarter_note = time_division;

   // Read in our tracks
  for (int i = 0; i < track_count; ++i) {
    m.m_tracks.push_back(MidiTrack::ReadFromStream(stream));
  }

  m.SplitHands();
  m.DiscoverHands();

  m.BuildTempoTrack();

  m.m_pulses_per_quarter_note = pulses_per_quarter_note;
  m.UpdateTracks();

   m.m_initialized = true;


   // Find out when the last note ends (it may not be the last to start)
   m.m_microsecond_base_song_length = 0;
   for (TranslatedNoteSet::const_iterator i = m.m_translated_notes.begin(); i != m.m_translated_notes.end(); ++i)
     m.m_microsecond_base_song_length = max(m.m_microsecond_base_song_length, i->end);

   // Eat everything up until *just* before the first note event
   m.m_microsecond_dead_start_air = m.GetEventPulseInMicroseconds(m.FindFirstNotePulse(), pulses_per_quarter_note) - 1;

   // Calculate positions for bar_lines
   MidiEventMicrosecondList bar_line_usecs;
   const microseconds_t len = m.m_microsecond_base_song_length;
   microseconds_t bar_usec = 0;
   int bar_no = 0;
   while (bar_usec <= len)
   {
       bar_usec = m.GetEventPulseInMicroseconds(bar_no*pulses_per_quarter_note*4, pulses_per_quarter_note);
       bar_line_usecs.push_back(bar_usec);
       bar_no++;
   }
   m.m_bar_line_usecs = bar_line_usecs;

   return m;
}

void Midi::UpdateTracks() {
  m_translated_notes.clear();

  for (size_t i = 0; i < m_tracks.size(); ++i) {
    MidiTrack &t = m_tracks[i];

    // Tell our tracks their IDs
    t.SetTrackId(i);

    // Translate each track's list of notes and list
    // of events into microseconds.
    t.Reset();
    TranslateNotes(t.Notes(), m_pulses_per_quarter_note);

    MidiEventMicrosecondList event_usecs;
    for (MidiEventPulsesList::const_iterator j = t.EventPulses().begin(); j != t.EventPulses().end(); ++j)
      event_usecs.push_back(GetEventPulseInMicroseconds(*j, m_pulses_per_quarter_note));

    t.SetEventUsecs(event_usecs);
  }
}

bool Midi::CanSplit(size_t track) const {
  if (IsSplit() || track >= m_tracks.size())
    return false;

  const MidiTrack &t = m_tracks[track];
  return t.IsPiano() && t.Hand() == HandUnknown && t.LowestNote() < t.HighestNote();
}

bool Midi::Split(size_t track, int note) {
  if (IsSplit() && track == m_split_track)
    Unsplit();
  if (!CanSplit(track))
    return false;

  const MidiTrack whole = m_tracks[track];
  note = max(static_cast<int>(whole.LowestNote()) + 1, min(static_cast<int>(whole.HighestNote()), note));

  MidiTrack lower = MidiTrack::CreateBlankTrack();
  m_tracks[track].SplitAt(note, lower);
  m_tracks.insert(m_tracks.begin() + track + 1, lower);

  m_unsplit.assign(1, whole);
  m_split_track = track;
  m_split_note = note;

  UpdateTracks();
  GoTo(m_microsecond_song_position);
  return true;
}

void Midi::SetInstrument(int channel, int program) {
  for (MidiTrack &t : m_tracks)
    t.SetProgram(channel, program);
  for (MidiTrack &t : m_unsplit)
    t.SetProgram(channel, program);
  GoTo(m_microsecond_song_position);
}

int Midi::MoveToFreeChannel(size_t track) {
  if (track >= m_tracks.size())
    return -1;

  // The channel of its notes, and those that are taken
  int from = -1;
  bool used[16] = {};
  used[9] = true;   // drums
  for (size_t t = 0; t < m_tracks.size(); ++t)
    for (const MidiEvent &ev : m_tracks[t].Events())
      if (ev.Type() != MidiEventType_Meta && ev.Type() != MidiEventType_SysEx && ev.Type() != MidiEventType_Unknown) {
        used[ev.Channel() & 0x0F] = true;
        if (t == track && from < 0 && ev.Type() == MidiEventType_NoteOn)
          from = ev.Channel();
      }
  int to = -1;
  for (int c = 0; c < 16 && to < 0; ++c)
    if (!used[c])
      to = c;
  if (from < 0 || to < 0)
    return -1;

  // The instrument it starts with there, wherever it's chosen
  int program = 0;
  unsigned long first = ~0UL;
  for (const MidiTrack &t : m_tracks)
    for (size_t i = 0; i < t.Events().size(); ++i)
      if (t.Events()[i].Type() == MidiEventType_ProgramChange && t.Events()[i].Channel() == from && t.EventPulses()[i] < first) {
        first = t.EventPulses()[i];
        program = t.Events()[i].ProgramNumber();
      }

  m_tracks[track].MoveChannel(from, to);
  m_tracks[track].SetProgram(to, program);
  m_moved_channel = to;
  UpdateTracks();
  GoTo(m_microsecond_song_position);
  return to;
}

void Midi::Unsplit() {
  if (!IsSplit())
    return;
  // The hands are made again from the whole, on its channels
  m_moved_channel = -1;

  m_tracks.erase(m_tracks.begin() + m_split_track + 1);
  m_tracks[m_split_track] = m_unsplit[0];
  m_unsplit.clear();

  UpdateTracks();
  GoTo(m_microsecond_song_position);
}

void Midi::SplitHands() {
  size_t with_notes = 0;
  size_t index = 0;
  for (size_t i = 0; i < m_tracks.size(); ++i) {
    if (m_tracks[i].hasNotes()) {
      with_notes++;
      index = i;
    }
  }

  if (with_notes != 1)
    return;

  MidiTrack lower = MidiTrack::CreateBlankTrack();
  if (m_tracks[index].SplitPianoChannels(lower))
    m_tracks.insert(m_tracks.begin() + index + 1, lower);
}

// Lower case words of a name, with a space around each of them
static string NameWords(const string &name) {
  string words = " ";
  for (size_t i = 0; i < name.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(name[i]);
    if (isalnum(c))
      words += static_cast<char>(tolower(c));
    else if (words[words.size() - 1] != ' ')
      words += ' ';
  }

  if (words[words.size() - 1] != ' ')
    words += ' ';

  return words;
}

static bool HasWord(const string &words, const string &word) {
  return words.find(" " + word + " ") != string::npos;
}

void Midi::DiscoverHands() {
  vector<size_t> playable, high, low;

  bool any_named = false;
  for (size_t i = 0; i < m_tracks.size(); ++i) {
    MidiTrack &t = m_tracks[i];
    if (!t.hasNotes())
      continue;

    playable.push_back(i);
    if (t.IsPercussion())
      continue;

    const string words = NameWords(t.TrackName());
    const bool right = HasWord(words, "right hand") || HasWord(words, "rh") ||
                       HasWord(words, "r h") || words == " right ";
    const bool left = HasWord(words, "left hand") || HasWord(words, "lh") ||
                      HasWord(words, "l h") || words == " left ";

    // A track naming both hands doesn't tell us anything
    if (right != left) {
      t.SetHand(right ? HandRight : HandLeft, false);
      any_named = true;
    }

    if (t.IsPiano() && (HasWord(words, "high") || HasWord(words, "upper")))
      high.push_back(i);
    if (t.IsPiano() && (HasWord(words, "low") || HasWord(words, "lower")))
      low.push_back(i);
  }

  // Two staves of a score may both have the name of their part, which
  // then can be that of one hand
  if (any_named && playable.size() == 2 && m_tracks[playable[0]].IsPiano() && m_tracks[playable[1]].IsPiano() &&
      m_tracks[playable[0]].TrackName() == m_tracks[playable[1]].TrackName()) {
    for (size_t i : playable)
      m_tracks[i].SetHand(HandUnknown, false);
    any_named = false;
  }

  if (any_named)
    return;

  // Names of the staves in a piano score
  if (high.size() == 1 && low.size() == 1 && high[0] != low[0]) {
    m_tracks[high[0]].SetHand(HandRight, false);
    m_tracks[low[0]].SetHand(HandLeft, false);
    return;
  }

  // Otherwise, guess that the higher track is for the right hand
  if (playable.size() != 2)
    return;

  MidiTrack &a = m_tracks[playable[0]];
  MidiTrack &b = m_tracks[playable[1]];
  if (!a.IsPiano() || !b.IsPiano() || a.AverageNote() == b.AverageNote())
    return;

  const bool a_is_right = a.AverageNote() > b.AverageNote();
  a.SetHand(a_is_right ? HandRight : HandLeft, true);
  b.SetHand(a_is_right ? HandLeft : HandRight, true);
}

// NOTE: This is required for much of the other functionality provided
// by this class, however, this causes a destructive change in the way
// the MIDI is represented internally which means we can never save the
// file back out to disk exactly as we loaded it.
//
// This adds an extra track dedicated to tempo change events.  Tempo events
// are extracted from every other track and placed in the new one.
//
// This allows quick(er) calculation of wall-clock event times
void Midi::BuildTempoTrack() {
  // This map will help us get rid of duplicate events if
  // the tempo is specified in every track (as is common).
  //
  // It also does sorting for us so we can just copy the
  // events right over to the new track.
  map<unsigned long, MidiEvent> tempo_events;

  // Run through each track looking for tempo events
  for (MidiTrackList::iterator t = m_tracks.begin(); t != m_tracks.end(); ++t) {
    for (size_t i = 0; i < t->Events().size(); ++i) {
      MidiEvent ev = t->Events()[i];
      unsigned long ev_pulses = t->EventPulses()[i];

      if (ev.Type() == MidiEventType_Meta &&
          ev.MetaType() == MidiMetaEvent_TempoChange) {

        // Pull tempo event out of both lists
        //
        // Vector is kind of a hassle this way -- we have to
        // walk an iterator to that point in the list because
        // erase MUST take an iterator... but erasing from a
        // list invalidates iterators.  bleah.
        MidiEventList::iterator event_to_erase = t->Events().begin();
        MidiEventPulsesList::iterator event_pulse_to_erase = t->EventPulses().begin();
        for (size_t j = 0; j < i; ++j) {
          ++event_to_erase;
          ++event_pulse_to_erase;
        }

        t->Events().erase(event_to_erase);
        t->EventPulses().erase(event_pulse_to_erase);

        // Adjust next event's delta time
        if (t->Events().size() > i) {
          // (We just erased the element at i, so
          // now i is pointing to the next element)
          unsigned long next_dt = t->Events()[i].GetDeltaPulses();

          t->Events()[i].SetDeltaPulses(ev.GetDeltaPulses() + next_dt);
        }

        // We have to roll i back for the next loop around
        --i;

        // Insert our newly stolen event into the auto-sorting map
        tempo_events[ev_pulses] = ev;
      }
    }
  }

  // Create a new track (always the last track in the track list)
  m_tracks.push_back(MidiTrack::CreateBlankTrack());

  MidiEventList &tempo_track_events = m_tracks[m_tracks.size()-1].Events();
  MidiEventPulsesList &tempo_track_event_pulses = m_tracks[m_tracks.size()-1].EventPulses();

  // Copy over all our tempo events
  unsigned long previous_absolute_pulses = 0;
  for (map<unsigned long, MidiEvent>::const_iterator i = tempo_events.begin(); 
       i != tempo_events.end(); ++i) {

    unsigned long absolute_pulses = i->first;
    MidiEvent ev = i->second;

    // Reset each of their delta times while we go
    ev.SetDeltaPulses(absolute_pulses - previous_absolute_pulses);
    previous_absolute_pulses = absolute_pulses;

    // Add them to the track
    tempo_track_event_pulses.push_back(absolute_pulses);
    tempo_track_events.push_back(ev);
  }
}

unsigned long Midi::FindFirstNotePulse() {
  unsigned long first_note_pulse = 0;

  // Find the very last value it could ever possibly be, to start with
  for (MidiTrackList::const_iterator t = m_tracks.begin(); t != m_tracks.end(); ++t) {
    if (t->EventPulses().size() == 0)
      continue;

    unsigned long pulses = t->EventPulses().back();

    if (pulses > first_note_pulse)
      first_note_pulse = pulses;
  }

  // Now run through each event in each track looking for the very
  // first note_on event
  for (MidiTrackList::const_iterator t = m_tracks.begin(); t != m_tracks.end(); ++t) {
    for (size_t ev_id = 0; ev_id < t->Events().size(); ++ev_id) {
      if (t->Events()[ev_id].Type() == MidiEventType_NoteOn) {
        unsigned long note_pulse = t->EventPulses()[ev_id];

        if (note_pulse < first_note_pulse)
          first_note_pulse = note_pulse;

        // We found the first note event in this
        // track.  No need to keep searching.
        break;
      }
    }
  }

  return first_note_pulse;
}

microseconds_t Midi::ConvertPulsesToMicroseconds(unsigned long pulses,
                                                 microseconds_t tempo,
                                                 unsigned short pulses_per_quarter_note) {
  // Here's what we have to work with:
  //   pulses is given
  //   tempo is given (units of microseconds/quarter_note)
  //   (pulses/quarter_note) is given as a constant in this object file
  const double quarter_notes = static_cast<double>(pulses) / static_cast<double>(pulses_per_quarter_note);
  const double microseconds = quarter_notes * static_cast<double>(tempo);

  return static_cast<microseconds_t>(microseconds);
}

microseconds_t Midi::GetEventPulseInMicroseconds(unsigned long event_pulses,
                                                 unsigned short pulses_per_quarter_note) const {
  if (m_tracks.size() == 0)
    return 0;

  const MidiTrack &tempo_track = m_tracks.back();

  microseconds_t running_result = 0;

  bool hit = false;
  unsigned long last_tempo_event_pulses = 0;
  microseconds_t running_tempo = DefaultUSTempo;

  for (size_t i = 0; i < tempo_track.Events().size(); ++i) {
    unsigned long tempo_event_pulses = tempo_track.EventPulses()[i];

    // If the time we're asking to convert is still beyond
    // this tempo event, just add the last time slice (at
    // the previous tempo) to the running wall-clock time.
    unsigned long delta_pulses = 0;
    if (event_pulses > tempo_event_pulses)
      delta_pulses = tempo_event_pulses - last_tempo_event_pulses;

    else {
      hit = true;
      delta_pulses = event_pulses - last_tempo_event_pulses;
    }

    running_result += ConvertPulsesToMicroseconds(delta_pulses, running_tempo, pulses_per_quarter_note);

    // If the time we're calculating is before the tempo event we're
    // looking at, we're done.
    if (hit)
      break;

    running_tempo = tempo_track.Events()[i].GetTempoInUsPerQn();
    last_tempo_event_pulses = tempo_event_pulses;
  }

  // The requested time may be after the very last tempo event
  if (!hit) {
    unsigned long remaining_pulses = event_pulses - last_tempo_event_pulses;
    running_result += ConvertPulsesToMicroseconds(remaining_pulses, running_tempo, pulses_per_quarter_note);
  }

  return running_result;
}

void Midi::Reset(microseconds_t lead_in_microseconds, microseconds_t lead_out_microseconds) {
  m_microsecond_lead_in = lead_in_microseconds;
  m_microsecond_lead_out = lead_out_microseconds;
  m_microsecond_song_position = GetSongInitialPositionInMicroseconds();

  for (MidiTrackList::iterator i = m_tracks.begin(); i != m_tracks.end(); ++i) {
    i->GoTo(m_microsecond_song_position);
  }
}

void Midi::TranslateNotes(const NoteSet &notes, unsigned short pulses_per_quarter_note) {
  for (NoteSet::const_iterator i = notes.begin(); i != notes.end(); ++i) {
    TranslatedNote trans;

    trans.note_id = i->note_id;
    trans.track_id = i->track_id;
    trans.channel = i->channel;
    trans.velocity = i->velocity;
    trans.start = GetEventPulseInMicroseconds(i->start, pulses_per_quarter_note);
    trans.end = GetEventPulseInMicroseconds(i->end, pulses_per_quarter_note);

    m_translated_notes.insert(trans);
  }
}

MidiEventListWithTrackId Midi::Update(microseconds_t delta_microseconds) {
  MidiEventListWithTrackId aggregated_events;
  if (!m_initialized)
    return aggregated_events;

  if (delta_microseconds == 0)
    return aggregated_events;

  // Move everything forward (fallen keys, the screen keyboard)
  // These variable is used on redraw later
  m_microsecond_song_position += delta_microseconds;

  const size_t track_count = m_tracks.size();
  // These code is not related to fallen keys
  for (size_t i = 0; i < track_count; ++i) {
    MidiEventList track_events = m_tracks[i].Update(delta_microseconds);

    const size_t event_count = track_events.size();
    // Collect events to be passed to a screen keyboard
    for (size_t j = 0; j < event_count; ++j) {
      aggregated_events.insert(aggregated_events.end(), make_pair(i, track_events[j]));
    }
  }

  // Pass to a keyboard
  return aggregated_events;
}

void Midi::GoTo(microseconds_t microsecond_song_position) {
  if (!m_initialized)
    return;

  // Do not let go back too far (causes bugs)
  // There is some black magic for negative values of
  // microsecond_song_position, just skip it
//if (microsecond_song_position <= 0)
//{
//    Reset(m_microsecond_lead_in, m_microsecond_lead_out);
//    return;
//}
  microsecond_song_position = max(GetSongInitialPositionInMicroseconds(), microsecond_song_position);


  m_microsecond_song_position = microsecond_song_position;

  const size_t track_count = m_tracks.size();
  for (size_t i = 0; i < track_count; ++i) {
    m_tracks[i].GoTo(microsecond_song_position);
  }
}

microseconds_t Midi::GetSongLengthInMicroseconds() const {
  if (!m_initialized)
    return 0;

  return m_microsecond_base_song_length - m_microsecond_dead_start_air;
}


// Gets next bar after point of time
microseconds_t Midi::GetNextBarInMicroseconds(const microseconds_t point) const {
   MidiEventMicrosecondList::const_iterator j = m_bar_line_usecs.begin();
   microseconds_t first_bar_usec = *j;
   for (; j != m_bar_line_usecs.end(); ++j) {
     microseconds_t bar_usec = *j;
     // Add offset
     bar_usec -= first_bar_usec + 1;
     if (bar_usec > point)
       return bar_usec;
   }
   return 0; // not found
}

unsigned int Midi::AggregateEventsRemain() const {
  if (!m_initialized)
    return 0;

  unsigned int aggregate = 0;
  for (MidiTrackList::const_iterator i = m_tracks.begin(); i != m_tracks.end(); ++i)
    aggregate += i->AggregateEventsRemain();

  return aggregate;
}

unsigned int Midi::AggregateNotesRemain() const {
  if (!m_initialized)
    return 0;

  unsigned int aggregate = 0;
  for (MidiTrackList::const_iterator i = m_tracks.begin(); i != m_tracks.end(); ++i)
    aggregate += i->AggregateNotesRemain();

  return aggregate;
}

unsigned int Midi::AggregateEventCount() const {
  if (!m_initialized)
    return 0;

  unsigned int aggregate = 0;
  for (MidiTrackList::const_iterator i = m_tracks.begin(); i != m_tracks.end(); ++i)
    aggregate += i->AggregateEventCount();

  return aggregate;
}

unsigned int Midi::AggregateNoteCount() const {
  if (!m_initialized)
    return 0;

  unsigned int aggregate = 0;
  for (MidiTrackList::const_iterator i = m_tracks.begin(); i != m_tracks.end(); ++i)
    aggregate += i->AggregateNoteCount();

  return aggregate;
}

// This function is used for the progress bar
double Midi::GetSongPercentageComplete() const {
  if (!m_initialized)
    return 0.0;

  const double pos = static_cast<double>(m_microsecond_song_position - m_microsecond_dead_start_air);
  const double len = static_cast<double>(GetSongLengthInMicroseconds());

  if (pos < 0)
    return 0.0;

  if (len == 0)
    return 1.0;

  return min( (pos / len), 1.0 );
}

bool Midi::IsSongOver() const {
  if (!m_initialized)
    return true;

  return (m_microsecond_song_position - m_microsecond_dead_start_air) >=
    GetSongLengthInMicroseconds() + m_microsecond_lead_out;
}
