// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "PlayingState.h"
#include "Synths.h"
#include "Ensemble.h"
#include "ProfileSettings.h"
#include "HandEdit.h"
#include "SongTrim.h"
#include "LearnState.h"
#include "SongLibState.h"
#include "SectionStore.h"
#include "SheetMusic.h"
#include "TrackStore.h"
#include "Notation.h"
#include "Appearance.h"
#include "TrackSelectionState.h"
#include "StatsState.h"
#include "Renderer.h"
#include "Textures.h"
#include "CompatibleSystem.h"

#include <stdio.h>
#include <cmath>
#include <ctime>
#include <string>
#include <iomanip>

#include "StringUtil.h"
#include "MenuLayout.h"
#include "TextWriter.h"
#include "UserSettings.h"

#include "libmidi/Midi.h"
#include "libmidi/MidiTrack.h"
#include "libmidi/MidiEvent.h"
#include "libmidi/MidiUtil.h"

#include "MidiComm.h"
#include "Keyboard.h"

using namespace std;

// The input log, for telling a key that wasn't played from one the game
// mishandled. Turned on by LINTHESIA_INPUT_LOG: set to a file to append to,
// or to nothing (or "-") for the terminal.
static FILE *inputLog() {
  static bool opened = false;
  static FILE *log = nullptr;
  if (opened)
    return log;
  opened = true;

  const char *where = getenv("LINTHESIA_INPUT_LOG");
  if (!where)
    return nullptr;
  if (!*where || string(where) == "-")
    log = stderr;
  else if (!(log = fopen(where, "a"))) {
    fprintf(stderr, "linthesia: can't open input log %s\n", where);
    return nullptr;
  }
  setvbuf(log, nullptr, _IOLBF, 0);
  fprintf(log, "--- input log, times are song positions in ms ---\n");
  return log;
}

static string noteLabel(int note_number) {
  return MidiEvent::NoteName(note_number) + "(" + to_string(note_number) + ")";
}

static string noteSet(const set<int> &notes) {
  string text;
  for (int n : notes)
    text += (text.empty() ? "" : " ") + noteLabel(n);
  return text.empty() ? "-" : text;
}

static const char *stateName(NoteState state) {
  switch (state) {
  case AutoPlayed:   return "auto-played";
  case UserPlayable: return "playable";
  case UserHit:      return "already hit";
  case UserMissed:   return "missed";
  }
  return "?";
}

void PlayingState::logRequired(const char *what) const {
  FILE *log = inputLog();
  if (!log)
    return;
  fprintf(log, "%10.1f  %s  waiting for: %s  held: %s  chord: %s\n",
          m_state.midi->GetSongPositionInMicroseconds() / 1000.0, what,
          noteSet(m_required_notes).c_str(), noteSet(m_pressed_notes).c_str(),
          noteSet(m_chord_notes).c_str());
}

// hit: the song note the press was matched to; again: a re-press of a chord
// note already hit. Otherwise it's a wrong note, and why is told.
void PlayingState::logPress(int note_number, const TranslatedNote *hit, bool again) const {
  FILE *log = inputLog();
  if (!log)
    return;
  const microseconds_t now = m_state.midi->GetSongPositionInMicroseconds();
  fprintf(log, "%10.1f  press   %-9s", now / 1000.0, noteLabel(note_number).c_str());
  if (m_note_offset)
    fprintf(log, " (octave slide %+d)", m_note_offset);

  if (hit) {
    fprintf(log, "  HIT track %zu note at %.1f (%+.1f ms)\n", hit->track_id,
            hit->start / 1000.0, (now - hit->start) / 1000.0);
    return;
  }
  if (again) {
    fprintf(log, "  AGAIN  pressed again while its chord is waited for\n");
    return;
  }

  // The nearest note of that pitch still known, to tell why it wasn't it
  const microseconds_t half = KeyboardDisplay::NoteWindowLength / 2;
  const TranslatedNote *nearest = nullptr;
  for (const TranslatedNote &n : m_notes) {
    if (static_cast<int>(n.note_id) != note_number)
      continue;
    if (!nearest || llabs(n.start - now) < llabs(nearest->start - now))
      nearest = &n;
  }
  if (!nearest) {
    fprintf(log, "  WRONG  no such note left in the song\n");
    return;
  }
  const microseconds_t off = now - nearest->start;
  const char *why = nearest->state != UserPlayable ? stateName(nearest->state)
                  : off < -half ? "too early"
                  : off >= half ? "too late"
                  : "in window but not matched";
  fprintf(log, "  WRONG  nearest %s at %.1f (%+.1f ms, window +-%.0f ms, track %zu): %s\n",
          MidiEvent::NoteName(note_number).c_str(), nearest->start / 1000.0, off / 1000.0,
          half / 1000.0, nearest->track_id, why);
}


void PlayingState::SetupNoteState() {

  TranslatedNoteSet old = m_notes;
  m_notes.clear();

  for (TranslatedNoteSet::const_iterator i = old.begin(); i != old.end(); ++i) {
    TranslatedNote n = *i;

    n.state = AutoPlayed;
    n.retry_state = AutoPlayed;
    if (isUserPlayableTrack(n.track_id) && isNoteInPlayableRange(n.note_id))
    {
      n.state = UserPlayable;
      n.retry_state = UserPlayable;
    }
    m_notes.insert(n);
  }

  // Where your hands go is shown until then
  m_first_own_note = 0;
  for (const TranslatedNote &n : m_notes)
    if (n.state == UserPlayable) {
      m_first_own_note = n.start;
      break;
    }
}

// As the file has it, or else by how its notes are spread
static string SongKey(const Midi &midi) {
  const static char *Major[15] = { "Cb", "Gb", "Db", "Ab", "Eb", "Bb", "F", "C", "G", "D", "A", "E", "B", "F#", "C#" };
  const static char *Minor[15] = { "Ab", "Eb", "Bb", "F", "C", "G", "D", "A", "E", "B", "F#", "C#", "G#", "D#", "A#" };
  const Notation::Score score = Notation::FromMidi(midi, "");
  if (score.keys.empty())
    return "";
  const Notation::Key &key = score.keys.front();
  const int sharps = max(-7, min(7, key.sharps));
  const string name = string(key.minor ? Minor[sharps + 7] : Major[sharps + 7]) + (key.minor ? " minor" : " major");
  const int count = abs(sharps);
  return name + (count == 0 ? "" : STRING(", " << count << (sharps > 0 ? " sharp" : " flat") << (count > 1 ? "s" : "")));
}

bool PlayingState::isNoteInPlayableRange(int note_number) {
  return note_number >= m_shown_keyboard.GetMinPlayableNote() && note_number <= m_shown_keyboard.GetMaxPlayableNote();
}

void PlayingState::rebuildKeyboard() {
  delete m_keyboard;
  m_shown_octaves = m_state.keyboard.ShiftedOctaves(m_note_offset / 12);
  m_shown_keyboard = m_state.keyboard.Shifted(m_note_offset / 12);
  m_keyboard = new KeyboardDisplay(m_shown_keyboard, GetStateWidth() - Layout::ScreenMarginX*2, CalcKeyboardHeight() - m_notes_top);
}

// The octave was slid: a smaller keyboard moves with it, and the notes still
// to come are asked for, or played for you, by the keys there are now
void PlayingState::followOctave() {
  if (m_state.keyboard.ShiftedOctaves(m_note_offset / 12) == m_shown_octaves)
    return;
  rebuildKeyboard();
  const microseconds_t now = m_state.midi->GetSongPositionInMicroseconds();
  TranslatedNoteSet old = m_notes;
  m_notes.clear();
  for (TranslatedNote n : old) {
    if (n.start > now && isUserPlayableTrack(n.track_id) && (n.state == UserPlayable || n.state == AutoPlayed))
      n.state = n.retry_state = isNoteInPlayableRange(n.note_id) ? UserPlayable : AutoPlayed;
    m_notes.insert(n);
  }
}

// Where the most of your part's notes are, on a smaller keyboard: nearest
// to where it is, if several have as many
int PlayingState::bestOctaves() {
  const Keyboard &k = m_state.keyboard;
  if (k.GetSize() == KeyboardSize::Size88)
    return 0;
  int best = 0, most = -1;
  for (const int o : { 0, -1, 1, -2, 2, -3, 3, -4, 4 }) {
    if (k.ShiftedOctaves(o) != o)
      continue;
    const int low = k.GetMinPlayableNote() + 12*o, high = k.GetMaxPlayableNote() + 12*o;
    int count = 0;
    for (const TranslatedNote &n : m_state.midi->Notes())
      count += isUserPlayableTrack(n.track_id) && static_cast<int>(n.note_id) >= low && static_cast<int>(n.note_id) <= high;
    if (count > most) {
      most = count;
      best = o;
    }
  }
  return best;
}

void PlayingState::ResetSong() {

  if (m_state.midi_out)
    m_state.midi_out->Reset();

  if (m_state.midi_in)
    m_state.midi_in->Reset();

  // TODO: These should be moved to a configuration file
  // along with ALL other "const static something" variables.
  const static microseconds_t LeadIn = 5500000;
  const static microseconds_t LeadOut = 1000000;

  if (!m_state.midi)
    return;

  m_state.midi->Reset(LeadIn, LeadOut);
  sendProgramsUntil(m_state.midi->GetSongPositionInMicroseconds());

  // The piano shows the instrument of your part, if it can
  if (m_state.midi_in)
    Synths::SetPanelVoice(m_state.midi_in->GetDeviceDescription().name,
                          TrackStore::PartProgram(*m_state.midi, m_state.track_properties));

  m_notes = m_state.midi->Notes();
  m_notes_history.clear();

  // A smaller keyboard where most of your part is
  m_note_offset = 12 * bestOctaves();
  rebuildKeyboard();
  SetupNoteState();

  m_state.stats = SongStatistics();
  m_state.stats.total_note_count = static_cast<int>(m_notes.size());

  m_current_combo = 0;
  m_streak = Streak();
  m_praise_left = 0;

  m_max_allowed_title_alpha = 1.0;

  m_should_retry = false;
  m_should_wait_after_retry = false;
  m_retry_start = m_state.midi->GetNextBarInMicroseconds(-1000000000);

  m_bars.clear();
  const MidiEventMicrosecondList &lines = m_state.midi->GetBarLines();

  // A bar of the song's beats before its first note, or as many as fit
  const microseconds_t first_note = m_state.midi->GetDeadAirStartOffsetMicroseconds();
  double first_beat = 0;
  while (first_beat < 10000 && m_state.midi->TimeOfBeat(first_beat) < first_note)
    ++first_beat;
  m_count_length = max<microseconds_t>(100000, m_state.midi->TimeOfBeat(first_beat + 1) -
                                               m_state.midi->TimeOfBeat(first_beat));
  m_count_beats = 4;
  if (lines.size() > 1 && lines[1] > lines[0])
    m_count_beats = max(2, min(6, static_cast<int>((lines[1] - lines[0]) / double(m_count_length) + 0.5)));
  m_count_beats = min(m_count_beats, static_cast<int>(LeadIn / m_count_length));
  m_counted = 0;

  const microseconds_t song_end = m_state.midi->GetDeadAirStartOffsetMicroseconds() +
                                  m_state.midi->GetSongLengthInMicroseconds();
  for (MidiEventMicrosecondList::const_iterator i = lines.begin(); i != lines.end(); ++i)
    if (m_bars.empty() || *i < song_end)
      m_bars.push_back(*i);

  // When the song is opened. Later on, it's as the user left it.
  m_song_id = Progress::SongId(m_state.midi->Notes());
  const long long profile = Progress::Current().id;
  if (m_state.section.profile != profile) {
    m_state.section = SectionStore::Load(m_song_id);
    m_state.section.profile = profile;
  }

  if (m_state.section.last >= m_bars.size())
    m_state.section.active = false;

  // Damaged, so only its bars are known
  if (m_state.section.measures > 0 && m_state.section.end > barEnd(m_bars.size() - 1))
    m_state.section.measures = 0;

  StartAttempt();

  // After the attempt has counted all the notes of the song
  if (m_state.section.active)
    goToSectionStart();
}

PlayingState *PlayingState::s_active = 0;

void PlayingState::SaveActive() {
  if (s_active)
    s_active->SaveAttempt();
}

void PlayingState::StartAttempt() {
  Attempt a;
  a.song_id = Progress::SongId(m_state.midi->Notes());
  a.song_title = m_state.song_title;
  a.drill = m_state.song_drill;
  a.started_at = static_cast<long long>(time(0));

  bool left = false, right = false, unknown = false, learning = false, you_play = false;
  for (size_t i = 0; i < m_state.track_properties.size(); ++i) {
    const MidiTrack &track = m_state.midi->Tracks()[i];
    if (!isUserPlayableTrack(i) || !track.hasNotes())
      continue;

    left |= (track.Hand() == HandLeft);
    right |= (track.Hand() == HandRight);
    unknown |= (track.Hand() == HandUnknown);
    (isLearningTrack(i) ? learning : you_play) = true;
    a.tracks += (a.tracks.empty() ? "" : ",") + STRING(i);
  }

  a.hand = unknown ? "unknown" : (left && right) ? "both" : left ? "left" : "right";
  a.mode = (learning && you_play) ? "mixed" : learning ? "learning" : "you-play";

  for (TranslatedNoteSet::const_iterator i = m_notes.begin(); i != m_notes.end(); ++i)
    if (i->state == UserPlayable)
      a.notes_total++;

  m_recorder.Start(a);
  m_attempt_saved = false;
  m_discard_score = false;
  m_last_press_count = 0;
  m_idle_time = 0;
  m_furthest_position = m_state.midi->GetSongPositionInMicroseconds();
  s_active = this;
}

void PlayingState::SaveAttempt() {
  if (m_attempt_saved)
    return;

  m_attempt_saved = true;
  silenceOthers();
  if (s_active == this)
    s_active = 0;

  Attempt a = m_recorder.Get();
  a.completed = (a.notes_total > 0 && a.Played() == a.notes_total);
  // Those that played too, not who only listened. Without them it was alone.
  if (m_state.stats.together)
    for (const Ensemble::Score &score : Ensemble::Scores())
      if (score.name != "You")
        a.ensemble += (a.ensemble.empty() ? "" : ", ") + score.name;
  if (m_state.stats.together && a.ensemble.empty())
    a.ensemble = "listeners";
  m_state.stats.attempt = a;

  // Looking at a song without touching the keys isn't an attempt
  if (!m_state.midi_in || a.notes_total == 0 || m_state.stats.total_notes_user_pressed == 0)
    return;

  if (m_discard_score) {
    // Only the time spent on the song
    Attempt time_only;
    time_only.song_id = a.song_id;
    time_only.song_title = a.song_title;
    time_only.hand = a.hand;
    time_only.mode = a.mode;
    time_only.tracks = a.tracks;
    time_only.drill = a.drill;
    time_only.ensemble = a.ensemble;
    time_only.started_at = a.started_at;
    time_only.ended_at = a.ended_at;
    time_only.practice_us = a.practice_us;
    m_state.stats.attempt = a = time_only;
    if (a.practice_us == 0)
      return;
  }
  m_state.stats.saved = Progress::Save(a);
}

void PlayingState::countPractice() {
  // Someone who hasn't pressed a key for this long has left
  const static microseconds_t MaxIdle = 60000000;

  const microseconds_t delta = static_cast<microseconds_t>(GetDeltaMicroseconds());
  const int presses = m_state.stats.total_notes_user_pressed;

  if (presses != m_last_press_count) {
    m_last_press_count = presses;
    m_idle_time = 0;
  }
  else
    m_idle_time += delta;

  if (!m_paused && m_idle_time < MaxIdle)
    m_recorder.Practice(delta, static_cast<long long>(time(0)));
}

bool PlayingState::isLearningTrack(size_t track_id) const {
  const Track::Mode mode = m_state.track_properties[track_id].mode;
  return mode == Track::ModeLearning || mode == Track::ModeLearningSilently;
}

bool PlayingState::isReplaying() const {
  return m_state.midi->GetSongPositionInMicroseconds() < m_furthest_position;
}

void PlayingState::recordHit(const TranslatedNote &note) {

  // How far from the exact time, as felt by the user: the song
  // doesn't advance while it waits, and may not run at full speed
  const microseconds_t cur_time = m_state.midi->GetSongPositionInMicroseconds();
  const long long offset = static_cast<long long>(cur_time - note.start) * 100 /
                           max(1, m_state.song_speed) + m_wait_time;

  if (!m_recorder.Hit(note, isLearningTrack(note.track_id), offset, m_state.song_speed))
    return;

  m_state.stats.notes_user_could_have_played++;
  m_state.stats.notes_user_actually_played++;
  m_state.stats.speed_integral += m_state.song_speed;

  const static double NoteValue = 100.0;
  const double points = NoteValue * CalculateScoreMultiplier() * (m_state.song_speed / 100.0);
  m_state.stats.score += points;

  const TrackHand hand = m_state.midi->Tracks()[note.track_id].Hand();
  if (hand == HandLeft) m_state.stats.left_score += points;
  if (hand == HandRight) m_state.stats.right_score += points;
}

// The multiplier has its own count (the combo), which is stricter: any
// wait ends it, and Learning waits for the slightest delay.
void PlayingState::countStreak(microseconds_t note_start) {
  const static microseconds_t PraiseTime = 1500000;

  const int level = m_streak.Hit(note_start);
  m_state.stats.best_streak = max(m_state.stats.best_streak, m_streak.Best());
  m_state.stats.longest_streak = max(m_state.stats.longest_streak, m_streak.Longest());
  if (m_streak.JustSaved()) {
    m_fireworks.Launch(max(1, level), true, GetStateWidth(), CalcKeyboardHeight());
    m_praise = STRING(m_streak.Count() << " in a row! Earned a save");
    m_praise_left = PraiseTime;
    return;
  }
  if (level == 0)
    return;

  // Only a clean run gets the most
  if (m_streak.IsRecord()) {
    m_fireworks.Launch(level, true, GetStateWidth(), CalcKeyboardHeight());
    m_praise = Streak::Praise(level);
  }
  else if (m_streak.IsSavedRecord()) {
    m_fireworks.Launch(min(3, level), true, GetStateWidth(), CalcKeyboardHeight());
    m_praise = Streak::SavedPraise(level);
  }
  else {
    m_fireworks.Launch(level, false, GetStateWidth(), CalcKeyboardHeight());
    m_praise = "Back on track!";
  }
  m_praise_left = PraiseTime;
}

// A mistake, which a banked save may forgive
void PlayingState::slip() {
  const int saves = m_streak.Saves();
  m_streak.Break();
  if (m_streak.Saves() < saves) {
    m_praise = m_streak.Saves() ? STRING("Slip saved, " << m_streak.Saves() << " left") : "Slip saved";
    m_praise_left = 1500000;
  }
}

void PlayingState::recordWrong() {

  // The notes that should have been pressed instead:
  // the first Learning ones that can be played now
  const microseconds_t cur_time = m_state.midi->GetSongPositionInMicroseconds();
  const microseconds_t half_window = KeyboardDisplay::NoteWindowLength / 2;

  vector<TranslatedNote> expected;
  for (TranslatedNoteSet::const_iterator i = m_notes.begin(); i != m_notes.end(); ++i) {
    if (i->start - half_window > cur_time || (!expected.empty() && i->start != expected[0].start))
      break;

    if (i->state == UserPlayable && i->start + half_window > cur_time && isLearningTrack(i->track_id))
      expected.push_back(*i);
  }

  m_recorder.Wrong(expected, isReplaying());
}

PlayingState::PlayingState(const SharedState &state) :
  m_paused(false),
  m_keyboard(0),
  m_any_you_play_tracks(false),
  m_any_learning_track(false),
  m_first_update(true),
  m_state(state),
  m_should_retry(false),
  m_should_wait_after_retry(false),
  m_retry_start(0) {
}

// This many microseconds of the song are shown on the screen at once, at first
const static microseconds_t DefaultShowDurationMicroseconds = 3250000;
const static microseconds_t NoPianoTime = 6000000;

// On the bar below the keyboard: held this long, a press selects its bar, and so do two clicks this close
const static microseconds_t LongPress = 600000;
const static microseconds_t DoubleClick = 400000;

bool PlayingState::canPlay() const { return TrackStore::HasPiano(m_state.midi_in); }

void PlayingState::restartWithoutScore() {
  m_discard_score = true;
  SaveAttempt();

  // A section goes on with the same attempt otherwise
  if (m_state.section.active)
    StartAttempt();
  restart();
}

void PlayingState::restart() {
  m_paused = false;
  m_resume_left = 0;
  m_section_done = false;
  m_section_dragging = false;

  // What was played of the whole song is an attempt of its own
  if (m_state.section.active)
    goToSectionStart();
  else {
    SaveAttempt();
    m_required_notes.clear();
    m_chord_notes.clear();
    m_backing_notes.clear();
    m_active_notes.clear();
    m_note_owner.clear();
    m_wait_time = 0;
    m_keyboard->ResetActiveKeys();
    const int octave = m_note_offset;
    ResetSong();
    m_note_offset = octave;
    followOctave();

    // The time until now isn't part of it
    m_first_update = true;
  }
  m_state.dpms_thread->pauseScreensaver(!m_any_learning_track);
}

// Elsewhere in the song, with its notes from there on
void PlayingState::seekTo(microseconds_t new_time) {
  m_state.midi->GoTo(new_time);
  m_required_notes.clear();
  m_wait_time = 0;
  if (m_state.midi_out)
    m_state.midi_out->Reset();
  m_keyboard->ResetActiveKeys();
  m_notes = m_state.midi->Notes();
  m_notes_history.clear();
  filterNotesBySection();
  SetupNoteState();
  m_should_retry = false;
  m_should_wait_after_retry = false;
  m_retry_start = new_time;

  // It would be the same notes again
  m_streak.Reset();
  m_streak.NewPass();
}

// Less than this it catches up, or waits; more, it jumps
const static microseconds_t TogetherJump = 500000;
// The others hear of a jump or the end of a pause before it goes on
const static microseconds_t TogetherDelay = 300000;
const static microseconds_t TogetherMessageTime = 5000000;

// The host started this song: from its beginning, or where it is by now
void PlayingState::joinTogether() {
  m_together = Guest;
  m_together_run = Ensemble::Run();
  m_together_paused = m_paused = Ensemble::IsPaused();
  m_together_message_left = TogetherMessageTime;
}

// Host: tells the others what was done here. Guest: does what the host did.
// True when it left the song.
bool PlayingState::updateTogether() {
  if (m_together == Solo) {
    if (!Ensemble::TakeStart(m_state.song_path))
      return false;
    restart();
    joinTogether();
  }

  // Nobody waits. Sections are the host's.
  if (m_together == Guest && m_state.section.active)
    clearSection();
  m_required_notes.clear();

  if (m_together == Host) {
    if (!Ensemble::Hosting()) {
      m_together = Solo;
      return false;
    }
    // Somebody else's pause, or their going on. Not under the list of keys,
    // which pauses it too.
    bool pause = false;
    string by;
    if (Ensemble::TakePause(pause, by) && !m_bindings_shown && pause != m_paused) {
      m_paused = pause;
      m_section_done = false;
      if (m_paused)
        silenceBackingNotes();
      m_state.dpms_thread->pauseScreensaver(!m_any_learning_track && !m_paused);
    }

    // Its section is played by all
    microseconds_t from = 0, to = 0;
    if (m_state.section.active) {
      from = sectionStart();
      to = sectionEnd();
    }
    Ensemble::SetSection(from, to);

    const microseconds_t position = m_state.midi->GetSongPositionInMicroseconds();
    const bool moved = position != m_together_position;
    if (m_count_section && !m_paused) {
      countSection();
      m_together_paused = false;
      m_together_position = position;
      return false;
    }
    if (m_paused) {
      if (!m_together_paused)
        Ensemble::Pause(position, by);
      else if (moved)
        Ensemble::MovePaused(position);
    }
    else if (m_together_paused)
      goOnTogether(position);
    else if (moved)
      Ensemble::Go(position, m_state.song_speed, TogetherDelay);
    else if (m_state.song_speed != Ensemble::Speed())
      Ensemble::ChangeSpeed(position, m_state.song_speed);
    m_together_paused = m_paused;
    m_together_position = position;
    return false;
  }

  if (!Ensemble::Following()) {
    m_together = Solo;
    return false;
  }

  // The host left the song, or opened another. If it's only over there, it
  // is here too in a moment.
  if (!Ensemble::IsPlaying(m_state.song_path)) {
    if (Ensemble::IsOver() && Ensemble::IsShared(m_state.song_path))
      return false;
    SaveAttempt();
    if (m_state.midi_out)
      m_state.midi_out->Reset();
    if (m_state.midi_in)
      m_state.midi_in->Reset();
    leaveToTracks();
    return true;
  }

  if (Ensemble::TakeStart(m_state.song_path) && Ensemble::Run() != m_together_run) {
    restart();
    joinTogether();
  }
  if (Ensemble::IsPaused() != m_together_paused) {
    m_together_paused = m_paused = Ensemble::IsPaused();
    if (m_paused)
      silenceBackingNotes();
  }
  m_state.song_speed = Ensemble::Speed();
  return false;
}

// Host: the section from its start, a bar counted first, for all
void PlayingState::countSection() {
  m_count_section = false;
  const microseconds_t position = m_state.midi->GetSongPositionInMicroseconds();
  const static microseconds_t Longest = 4000000;
  const Midi &midi = *m_state.midi;
  double beat = 0;
  while (beat < 100000 && midi.TimeOfBeat(beat + 1) <= position)
    ++beat;
  const microseconds_t length = max<microseconds_t>(150000, (midi.TimeOfBeat(beat + 1) - midi.TimeOfBeat(beat)) *
                                                            100 / max(1, m_state.song_speed));
  const int beats = max(2, min(max(2, m_count_beats), static_cast<int>(Longest / length)));
  // At the start of the song, when the others are still opening it
  Ensemble::GoCounted(position, m_state.song_speed, beats, min(length, Longest / 2),
                      m_first_update ? 2000000 : 0);
}

// Host: after a pause, a bar is counted, for all to come in together.
// Before the first note, that's counted anyway.
void PlayingState::goOnTogether(microseconds_t position) {
  const static microseconds_t Longest = 4000000;
  const Midi &midi = *m_state.midi;
  if (position < midi.GetDeadAirStartOffsetMicroseconds() || m_state.song_speed <= 0) {
    Ensemble::Go(position, m_state.song_speed, TogetherDelay);
    return;
  }

  // As fast as it is there, and played
  double beat = 0;
  while (beat < 100000 && midi.TimeOfBeat(beat + 1) <= position)
    ++beat;
  const microseconds_t length = max<microseconds_t>(150000, (midi.TimeOfBeat(beat + 1) - midi.TimeOfBeat(beat)) *
                                                            100 / m_state.song_speed);
  const int beats = max(2, min(max(2, m_count_beats), static_cast<int>(Longest / length)));
  Ensemble::GoCounted(position, m_state.song_speed, beats, min(length, Longest / 2));
}

// How far to go in this update, to be where the clock is
microseconds_t PlayingState::togetherDelta() {
  if (m_paused)
    return 0;
  const microseconds_t target = Ensemble::Position();
  const microseconds_t ahead = target - m_state.midi->GetSongPositionInMicroseconds();
  if (ahead > TogetherJump || ahead < -TogetherJump) {
    seekTo(target);
    return 0;
  }
  return max<microseconds_t>(0, ahead);
}

// The host leaves these to this device
void PlayingState::tellPart() {
  set<size_t> tracks;
  for (size_t i = 0; i < m_state.track_properties.size(); ++i)
    if (isUserPlayableTrack(i) && m_state.midi->Tracks()[i].hasNotes())
      tracks.insert(i);
  Ensemble::SetPart(tracks, m_state.track_properties.size(), Ensemble::PartName(*m_state.midi, tracks), true);
}

// The beat before the first note, from 1, or 0 before and after them
// Or that before it goes on after a pause.
int PlayingState::countInBeat() const {
  if (m_together != Solo)
    if (const int beat = Ensemble::CountedBeat())
      return beat;
  if (m_together == Solo && m_resume_left > 0 && m_resume_beat > 0)
    return m_resume_beats - static_cast<int>((m_resume_left - 1) / m_resume_beat);
  const microseconds_t left = m_state.midi->GetDeadAirStartOffsetMicroseconds() -
                              m_state.midi->GetSongPositionInMicroseconds();
  if (left <= 0 || left > m_count_beats * m_count_length)
    return 0;
  return m_count_beats - static_cast<int>((left - 1) / m_count_length);
}

// Alone, as the host does for all: a bar of the beat where it goes on, as
// fast as it's played. Not before the first note, which is counted anyway.
void PlayingState::countResume() {
  const static microseconds_t Longest = 4000000;
  m_resume_left = 0;
  const Midi &midi = *m_state.midi;
  const microseconds_t position = midi.GetSongPositionInMicroseconds();
  if (position < midi.GetDeadAirStartOffsetMicroseconds() || m_state.song_speed <= 0)
    return;
  double beat = 0;
  while (beat < 100000 && midi.TimeOfBeat(beat + 1) <= position)
    ++beat;
  const microseconds_t length = max<microseconds_t>(150000, (midi.TimeOfBeat(beat + 1) - midi.TimeOfBeat(beat)) *
                                                            100 / m_state.song_speed);
  m_resume_beat = min(length, Longest / 2);
  m_resume_beats = max(2, min(max(2, m_count_beats), static_cast<int>(Longest / m_resume_beat)));
  m_resume_left = m_resume_beats * m_resume_beat;
}

// Clicks, as of the metronome in Free Play, on every device
void PlayingState::countIn() {
  const int beat = countInBeat();
  if (beat == m_counted)
    return;
  m_counted = beat;
  if (!beat || m_paused || !m_state.midi_out)
    return;
  const int note = beat == 1 ? 76 : 77;
  m_state.midi_out->Write(MidiEvent::Build(MidiEventSimple(0x99, note, scaledVelocity(100))));
  m_state.midi_out->Write(MidiEvent::Build(MidiEventSimple(0x89, note, 0)));
}

// What the others play: heard here, or lit above the keys, as it's chosen
void PlayingState::updateOthers(microseconds_t frame_time) {
  const static microseconds_t Shown = 200000;
  // Behind them: what comes later than this over the network is heard later
  const static microseconds_t Behind = PlayingState::HearBehind;
  const bool sees = Ensemble::Sees(), hears = Ensemble::Hears(), wrong_too = Ensemble::HearsWrong();
  const microseconds_t now = m_state.midi->GetSongPositionInMicroseconds();
  Ensemble::Press press;
  while (Ensemble::TakePress(press)) {
    // Those played in Free Play aren't the song's
    if (m_together == Solo || m_paused || press.program >= 0)
      continue;
    const auto key = make_pair(press.player, press.note);

    // A wrong key only if it's wanted. Without the time, at once.
    if (hears && (press.hit || press.velocity == 0 || wrong_too)) {
      OtherSound sound;
      sound.player = press.player;
      sound.note = press.note;
      sound.velocity = press.velocity;
      sound.channel = press.channel;
      sound.due = press.position ? press.position + Behind * max(1, m_state.song_speed) / 100 : now;
      // In the order they're due
      auto at = m_other_due.end();
      while (at != m_other_due.begin() && prev(at)->due > sound.due)
        --at;
      m_other_due.insert(at, sound);
    }

    const auto known = m_other_keys.find(key);
    if (press.velocity == 0) {
      if (known != m_other_keys.end()) {
        known->second.held = false;
        known->second.left = Shown;
      }
      continue;
    }
    OtherKey other;
    other.color = press.color;
    other.channel = press.channel;
    other.hit = press.hit;
    m_other_keys[key] = other;
  }
  soundOthers();

  // Who left doesn't release them any more
  const vector<Ensemble::Player> players = Ensemble::Others();
  const auto there = [&](const string &who) {
    return any_of(players.begin(), players.end(), [&](const Ensemble::Player &p) { return p.id == who && !p.away; });
  };
  for (auto i = m_other_sounding.begin(); i != m_other_sounding.end();) {
    if (there(i->first.first)) {
      ++i;
      continue;
    }
    if (m_state.midi_out)
      m_state.midi_out->Write(MidiEvent::Build(MidiEventSimple(0x80 | i->second, i->first.second, 0)));
    i = m_other_sounding.erase(i);
  }
  for (auto i = m_other_keys.begin(); i != m_other_keys.end();) {
    OtherKey &other = i->second;
    if (other.held && !there(i->first.first))
      other.held = false;
    if (!other.held)
      other.left -= frame_time;
    i = (!other.held && other.left <= 0) || !sees ? m_other_keys.erase(i) : next(i);
  }
}

// Of the tracks played here, the first: a wrong key sounds as they do
int PlayingState::partChannel() const {
  for (size_t i = 0; i < m_state.track_properties.size(); ++i)
    if (TrackStore::IsPlayedByUser(m_state.track_properties[i].mode))
      for (const TranslatedNote &n : m_state.midi->Notes())
        if (n.track_id == i)
          return n.channel;
  return 0;
}

// Those that are due by now. Long overdue, after a jump, they're left out.
void PlayingState::soundOthers() {
  const static microseconds_t TooLate = 300000;
  const microseconds_t now = m_state.midi->GetSongPositionInMicroseconds();
  size_t done = 0;
  for (; done < m_other_due.size() && m_other_due[done].due <= now; ++done) {
    const OtherSound &s = m_other_due[done];
    const auto key = make_pair(s.player, s.note);
    const auto sounding = m_other_sounding.find(key);
    if (sounding != m_other_sounding.end()) {
      if (m_state.midi_out)
        m_state.midi_out->Write(MidiEvent::Build(MidiEventSimple(0x80 | sounding->second, s.note, 0)));
      m_other_sounding.erase(sounding);
    }
    if (s.velocity == 0 || now - s.due > TooLate)
      continue;
    if (m_state.midi_out)
      m_state.midi_out->Write(MidiEvent::Build(MidiEventSimple(0x90 | s.channel, s.note, scaledVelocity(s.velocity))));
    m_other_sounding[key] = s.channel;
  }
  m_other_due.erase(m_other_due.begin(), m_other_due.begin() + done);
}

void PlayingState::silenceOthers() {
  for (const auto &sounding : m_other_sounding)
    if (m_state.midi_out)
      m_state.midi_out->Write(MidiEvent::Build(MidiEventSimple(0x80 | sounding.second, sounding.first.second, 0)));
  m_other_sounding.clear();
  m_other_due.clear();
  m_other_keys.clear();
}

void PlayingState::drawOthers(Renderer &renderer) const {
  if (m_together == Solo || !Ensemble::Sees() || (m_sheet.IsShown() && m_sheet.IsOnly()))
    return;
  const int height = 12, x = Layout::ScreenMarginX;
  const int bottom = m_keyboard->KeysTop(m_notes_top) - 8;
  map<int, int> stacked;   // Several on the same key, one above the other
  for (const auto &other : m_other_keys) {
    const int note = other.first.second;
    const int left = m_keyboard->KeyLeft(x, note), right = m_keyboard->KeyLeft(x, note + 1);
    // Beyond a smaller keyboard
    if (right - left < 3)
      continue;
    const int y = bottom - height - stacked[note]++ * (height + 3);
    const int w = max(9, right - left - 1), from = (left + right - w) / 2;
    renderer.ForceTexture(0);
    // Red around it if it was wrong
    renderer.SetColor(other.second.hit ? Renderer::ToColor(0x18, 0x18, 0x18) : Renderer::ToColor(0xFF, 0x30, 0x30));
    renderer.DrawQuad(from - 2, y - 2, w + 4, height + 4);
    renderer.SetColor(Layout::PlayerColor(other.second.color));
    if (other.second.hit)
      renderer.DrawQuad(from, y, w, height);
    else
      renderer.DrawQuad(from + 1, y + height / 2, w - 2, height / 2 - 1);
  }
  renderer.SetColor(White);
}

// How it goes here, for all to see
void PlayingState::tellScore(bool over) {
  const Attempt &a = m_recorder.Get();
  Ensemble::Score score;
  set<size_t> tracks;
  for (size_t i = 0; i < m_state.track_properties.size(); ++i)
    if (isUserPlayableTrack(i) && m_state.midi->Tracks()[i].hasNotes())
      tracks.insert(i);
  if (tracks.empty())
    return;
  score.part = Ensemble::PartName(*m_state.midi, tracks);
  score.hits = a.notes_correct;
  score.played = a.Played();
  score.total = a.notes_total;
  score.wrong = a.wrong_presses;
  score.streak = m_state.stats.best_streak;
  score.points = m_state.stats.Points();
  score.over = over;
  Ensemble::SetScore(score);
}

// The color of each track's notes, and who plays them
void PlayingState::drawPlayers(Renderer &renderer) const {
  if (m_together == Solo || isSheetFull())
    return;
  const size_t count = m_state.track_properties.size();
  // Below Home and Back, while they're shown there, and the role tag above
  int y = notesTop() + (m_cursor_visible ? 48 : 12) + 24, rows = 0;
  for (size_t i = 0; i < count && rows < 6; ++i) {
    const vector<Ensemble::Player> players = Ensemble::PlayersOf(i, count);
    if (players.empty())
      continue;
    renderer.ForceTexture(0);
    renderer.SetColor(Renderer::ToColor(0x18, 0x18, 0x18));
    renderer.DrawQuad(43, y - 1, 20, 20);
    renderer.SetColor(Track::ColorNoteWhite[m_state.track_properties[i].color]);
    renderer.DrawQuad(44, y, 18, 18);
    renderer.SetColor(White);
    int x = 66;
    const vector<Ensemble::Score> scores = Ensemble::Sees() ? Ensemble::Scores() : vector<Ensemble::Score>();
    for (const Ensemble::Player &player : players) {
      string text = player.name;
      // How many of theirs were good so far
      for (const Ensemble::Score &score : scores)
        if (score.id == player.id && score.played > 0)
          text += STRING("  " << score.hits << "/" << score.played);
      x += Layout::DrawTag(renderer, x, y, text, Layout::PlayerColor(player.color), 200) + 4;
    }
    y += 24;
    ++rows;
  }
}

// Who leads the together session, from this device's view: it hosts or follows
// another, and whether the host lets anyone pause and start for all
void PlayingState::drawTogetherRole(Renderer &renderer) const {
  if (m_together == Solo || (m_sheet.IsShown() && m_sheet.IsOnly()))
    return;
  renderer.ForceTexture(0);
  string text = m_together == Host ? "Hosting"
              : "Following " + (Ensemble::HostName().empty() ? "the host" : Ensemble::HostName());
  // The host can grant that anyone start, pause and resume for all
  if (Ensemble::AnyoneStarts())
    text += m_together == Host ? "  · anyone can pause" : "  · you can pause";
  const int y = notesTop() + (m_cursor_visible ? 48 : 12);
  Layout::DrawTag(renderer, Layout::ScreenMarginX, y, text, Layout::PlayerColor(Ensemble::OwnColor()), 340);
}

void PlayingState::drawCountIn(Renderer &renderer) const {
  const int beat = countInBeat();
  if (!beat || m_paused)
    return;
  const int size = 72, x = GetStateWidth() / 2, y = notesTop() + 72;
  renderer.ForceTexture(0);
  renderer.SetColor(Renderer::ToColor(0, 0, 0, 0xB0));
  renderer.DrawQuad(x - 60, y - 6, 120, 108);
  renderer.SetColor(White);
  TextWriter number(x, y, renderer, true, size);
  // White on its dark box, in either look
  number.keep_colors() << STRING(beat);
}

void PlayingState::leaveToTracks() {
  if (!m_chosen_tracks.empty())
    m_state.track_properties = m_chosen_tracks;
  ChangeState(new TrackSelectionState(m_state));
}

void PlayingState::Init() {

  if (!m_state.midi)
    throw GameStateError("PlayingState: Init was passed a null MIDI!");

  m_piano_commands = TrackStore::PianoCommands(*m_state.midi);

  if (!canPlay()) {
    const vector<Track::Properties> chosen = m_state.track_properties;
    if (TrackStore::MakeAutomatic(m_state.track_properties)) {
      m_chosen_tracks = chosen;
      m_no_piano_left = NoPianoTime;
    }
  }
  countTracks();

  string min_key = UserSetting::Get(MIN_KEY_KEY, "");
  if (strtol(min_key.c_str(), NULL, 10) > 0) {
    MinPlayableNote = strtol(min_key.c_str(), NULL, 10);
    printf("Set minimal key to %d\n", MinPlayableNote);
  }
  string max_key = UserSetting::Get(MAX_KEY_KEY, "");
  if (strtol(max_key.c_str(), NULL, 10) > 0) {
    MaxPlayableNote = strtol(max_key.c_str(), NULL, 10);
    printf("Set maximal key to %d\n", MaxPlayableNote);
  }

  m_show_duration = DefaultShowDurationMicroseconds;

  m_sheet.Load(*m_state.midi);
  m_song_key = SongKey(*m_state.midi);
  m_sheet_bundled = SheetView::IsThere(*m_state.midi, m_state.track_properties);
  loadCollapsed();
  Resize();

  // Hide the mouse cursor while we're playing
  Compatible::HideMouseCursor();

  ResetSong();

  if (Ensemble::Hosting()) {
    Ensemble::Share(m_state.song_path);
    m_together = Host;
    m_together_message_left = TogetherMessageTime;
    // A section is counted in, as each time it's played again
    if (m_state.section.active)
      goToSectionStart();
    m_together_position = m_state.midi->GetSongPositionInMicroseconds();
    Ensemble::Begin(m_together_position, m_state.song_speed);
    if (m_count_section)
      countSection();
  }
  else if (Ensemble::IsPlaying(m_state.song_path)) {
    Ensemble::TakeStart(m_state.song_path);
    joinTogether();
  }

  m_state.dpms_thread->pauseScreensaver(true && !m_any_learning_track);
}

// What some of the tracks' modes come to
void PlayingState::countTracks() {
  m_look_ahead_you_play_note_count = 0;
  m_any_you_play_tracks = m_any_learning_track = false;
  for (size_t i = 0; i < m_state.track_properties.size(); ++i) {
    if (isUserPlayableTrack(i)) {
      m_look_ahead_you_play_note_count += m_state.midi->Tracks()[i].Notes().size();
      m_any_you_play_tracks = true;
    }
    m_any_learning_track = m_any_learning_track || isLearningTrack(i);
  }
}

// Whether there are both, to choose from
bool PlayingState::hasHands() const {
  bool left = false, right = false;
  for (const MidiTrack &t : m_state.midi->Tracks())
    if (t.hasNotes() && !t.IsPercussion()) {
      left = left || t.Hand() == HandLeft;
      right = right || t.Hand() == HandRight;
    }
  return left && right;
}

// Those that can be the user's: the hands or, without both, what
// they play or last played, or else the only piano
vector<size_t> PlayingState::ownTracks() const {
  const bool hands = hasHands();
  vector<size_t> own, pianos;
  for (size_t i = 0; i < m_state.track_properties.size(); ++i) {
    const MidiTrack &t = m_state.midi->Tracks()[i];
    if (!t.hasNotes() || t.IsPercussion())
      continue;
    if (hands ? t.Hand() != HandUnknown : TrackStore::IsPlayedByUser(m_state.track_properties[i].mode))
      own.push_back(i);
    if (t.IsPiano())
      pianos.push_back(i);
  }
  if (own.empty())
    own = m_last_tracks;
  return own.empty() && pianos.size() == 1 ? pianos : own;
}

PlayingState::How PlayingState::how() const {
  How how = HowAuto;
  for (size_t i : ownTracks()) {
    const Track::Mode mode = m_state.track_properties[i].mode;
    if (TrackStore::IsLearning(mode))
      return HowLearn;
    if (TrackStore::IsPlayedByUser(mode))
      how = HowPlay;
  }
  return how;
}

PlayingState::Who PlayingState::who() const {
  bool left = false, right = false;
  for (size_t i : ownTracks())
    if (TrackStore::IsPlayedByUser(m_state.track_properties[i].mode))
      (m_state.midi->Tracks()[i].Hand() == HandLeft ? left : right) = true;
  return left && right ? WhoBoth : left ? WhoLeft : right ? WhoRight : m_last_who;
}

void PlayingState::setPlayed(How how, Who who) {
  // Nothing waits in an ensemble
  if (m_together != Solo && how == HowLearn)
    how = HowPlay;
  const vector<size_t> own = ownTracks();
  if (own.empty() || (how != HowAuto && !canPlay()))
    return;

  const bool hands = hasHands();
  vector<Track::Properties> tracks = m_state.track_properties;

  // They may also have chosen not to hear what they play
  bool silent = false;
  for (size_t i : own)
    silent = silent || tracks[i].mode == Track::ModeYouPlaySilently || tracks[i].mode == Track::ModeLearningSilently;

  for (size_t i : own) {
    const TrackHand hand = m_state.midi->Tracks()[i].Hand();
    const bool plays = how != HowAuto && (!hands || who == WhoBoth || (who == WhoLeft) == (hand == HandLeft));
    tracks[i].mode = !plays ? Track::ModePlayedAutomatically :
      how == HowLearn ? (silent ? Track::ModeLearningSilently : Track::ModeLearning)
                      : (silent ? Track::ModeYouPlaySilently : Track::ModeYouPlay);
  }

  m_last_who = who;
  m_last_tracks = own;
  for (size_t i = 0; i < tracks.size(); ++i)
    if (tracks[i].mode != m_state.track_properties[i].mode) {
      applyTracks(tracks);
      return;
    }
}

// The song goes on from where it is. What was played until now is an attempt
// of its own, as the next one can't be compared with it.
void PlayingState::applyTracks(const vector<Track::Properties> &tracks) {
  KeepRoles(*m_state.midi, tracks);
  const microseconds_t position = m_state.midi->GetSongPositionInMicroseconds();
  SaveAttempt();

  silenceBackingNotes();
  m_keyboard->ResetActiveKeys();
  m_state.track_properties = tracks;
  countTracks();
  sendProgramsUntil(position);

  m_state.stats = SongStatistics();
  m_state.stats.total_note_count = static_cast<int>(m_state.midi->Notes().size());
  m_current_combo = 0;
  m_streak = Streak();
  m_praise_left = 0;

  m_required_notes.clear();
  m_chord_notes.clear();
  m_note_owner.clear();
  m_wait_time = 0;
  m_should_retry = false;
  m_should_wait_after_retry = false;
  m_retry_start = position;

  m_notes = m_state.midi->Notes();
  m_notes_history.clear();
  SetupNoteState();
  StartAttempt();
  filterNotesBySection();
  eraseUntilTime(position);

  m_state.dpms_thread->pauseScreensaver(!m_any_learning_track && !m_paused);

  // Only listening isn't a choice for the next time
  if (m_any_you_play_tracks)
    TrackStore::Save(*m_state.midi, tracks);
}

// Less or More, the last of the bottom line or of the controls
const static int CollapseWidth = 46;

// In the bottom line, at the right
void PlayingState::updatePlayed() {
  const static int HowWidths[] = { 50, 64, 46 }, WhoWidths[] = { 40, 46, 40 };
  const int y = GetStateHeight() - 20, height = 18;
  // Left of Less
  int x = GetStateWidth() - Layout::ScreenMarginX - CollapseWidth - 10;
  for (int i = WhoCount - 1; i >= 0; --i) {
    x -= WhoWidths[i];
    m_who_buttons[i] = ButtonState(x, y, WhoWidths[i], height);
  }
  x -= 10;
  for (int i = HowCount - 1; i >= 0; --i) {
    x -= HowWidths[i];
    m_how_buttons[i] = ButtonState(x, y, HowWidths[i], height);
  }
  // Hidden with the bottom line, though their keys still work
  if (m_collapsed) {
    for (ButtonState &b : m_who_buttons) b = ButtonState();
    for (ButtonState &b : m_how_buttons) b = ButtonState();
  }

  const vector<size_t> own = ownTracks();
  if (own.empty())
    return;

  // Told again, rather than nothing happening
  if (!canPlay())
    for (GameKey k : { KeyLearn, KeyYouPlay, KeyMode, KeyHands, KeyHandLeft, KeyHandBoth, KeyHandRight })
      if (IsKeyPressed(k))
        m_no_piano_left = NoPianoTime;

  const How now = how();
  const Who hands = who();
  if (m_cursor_visible) {
    for (int i = 0; i < HowCount; ++i) {
      m_how_buttons[i].Update(Mouse());
      if (m_how_buttons[i].hit && !m_section_dragging && !m_volume.Dragging()) {
        setPlayed(static_cast<How>(i), hands);
        return;
      }
    }
    // Choosing a hand while only listening means to play it
    for (int i = 0; i < WhoCount; ++i) {
      m_who_buttons[i].Update(Mouse());
      if (m_who_buttons[i].hit && hasHands() && !m_section_dragging && !m_volume.Dragging()) {
        setPlayed(now != HowAuto ? now : HowLearn, static_cast<Who>(i));
        return;
      }
    }
  }

  // Directly
  const pair<GameKey, How> how_keys[] = { { KeyLearn, HowLearn }, { KeyYouPlay, HowPlay }, { KeyAuto, HowAuto } };
  for (const auto &k : how_keys)
    if (IsKeyPressed(k.first)) {
      setPlayed(k.second, hands);
      return;
    }
  const pair<GameKey, Who> who_keys[] = { { KeyHandLeft, WhoLeft }, { KeyHandBoth, WhoBoth }, { KeyHandRight, WhoRight } };
  for (const auto &k : who_keys)
    if (IsKeyPressed(k.first) && hasHands()) {
      setPlayed(now != HowAuto ? now : HowLearn, k.second);
      return;
    }

  // Or the next one
  if (IsKeyPressed(KeyMode)) {
    const How next = static_cast<How>((now + 1) % HowCount);
    setPlayed(next, hands);
  }
  else if (IsKeyPressed(KeyHands) && hasHands())
    setPlayed(now != HowAuto ? now : HowLearn, static_cast<Who>((hands + 1) % WhoCount));
}

// In an ensemble, some are only the host's, and some nobody's
enum BindingFor { Anybody, ByHost, Alone };

struct Binding {
  Binding(const char *key, const char *text, bool paused, BindingFor whose = Anybody) :
    key(key), text(text), paused(paused), whose(whose) { }
  const char *key, *text;
  // Also on the paused screen, which has room for a few
  bool paused;
  BindingFor whose;
};

static const vector<Binding> &Bindings() {
  static const vector<Binding> bindings = {
    { "Space", "Pause, or go on", true },
    { "Shift+Space", "Start the section or song again", true, ByHost },
    { "Left, Right", "Slower, faster", true, ByHost },
    { "Page Up, Down", "Back or forward 5 seconds", true, ByHost },
    { "Up, Down", "Zoom in, out (paused, scroll the sheet)", true },
    { ", and .", "Your notes an octave down, up", true },
    { "- and +", "Quieter, louder (Ctrl, if they're notes)", true },
    { "", "", false },
    { "L", "Learn: the song waits for you", false, Alone },
    { "K", "You Play: it doesn't wait", false },
    { "A", "Auto: only listen", false },
    { "F8", "The next of these", false },
    { "", "", false },
    { "Z", "Left hand is yours", true },
    { "X", "Both hands are yours", true },
    { "C", "Right hand is yours", true },
    { "F9", "The next of these", false },
    { "F2, F3", "Start or end a section here", false, ByHost },
    { "F4", "Repeat the section, or once", false, ByHost },
    { "F5", "The whole song again", false, ByHost },
    { "R", "Repeat the whole song, as a section", false, Alone },
    { "Enter", "To the start of the section", false, ByHost },
    { "M", "Remember the section", false, ByHost },
    { "", "", false },
    { "F7", "Sheet music: above, full, alone, off", true },
    { "", "", false },
    { "Esc", "Back", true },
    { "Home", "Song library", false },
    { "F11", "Full screen", false },
    { "F6", "Frames per second", false },
    { "F10", "Fewer controls below the keys, or all", true },
    { "? or F1", "All the keys", true },
    { "Lowest key +", "White key 1, 2, 3: pause, again, back", false }
  };
  return bindings;
}

const static microseconds_t HandDoubleClick = 400000, HandMessageTime = 4000000;

bool PlayingState::updateHands() {
  const microseconds_t frame = static_cast<microseconds_t>(GetDeltaMicroseconds());
  m_since_hand_click = min(m_since_hand_click + frame, HandDoubleClick);
  m_hand_message_left = max<microseconds_t>(0, m_hand_message_left - frame);
  // Not hovered when they're not there
  m_hands_button.hovering = m_hands_undo.hovering = false;
  if (!m_paused || isSheetFull()) {
    m_hand_editing = false;
    return false;
  }

  // Asked once, as it reads the file
  if (m_hands_editable < 0)
    m_hands_editable = HandEdit::Why(*m_state.midi, m_state.song_path).empty() ? 1 : 0;
  if (m_hands_editable != 1)
    return false;

  // Beside Sheet, while paused. The buttons of a section move over.
  m_hands_button = ButtonState(handsLeft(), 8, 70, 34);
  if (m_cursor_visible)
    m_hands_button.Update(Mouse());
  if (m_hands_button.hit) {
    m_hand_editing = !m_hand_editing;
    m_hand_message_left = 0;
    return true;
  }
  if (!m_hand_editing)
    return false;

  // All of it back as it was before the first change
  m_hands_undo = ButtonState(m_hands_button.x + m_hands_button.w + 6, 8, 80, 34);
  if (HandEdit::HasBackup(m_state.song_path)) {
    m_hands_undo.Update(Mouse());
    if (m_hands_undo.hit) {
      m_hand_message = HandEdit::Restore(m_state.song_path);
      if (m_hand_message.empty()) {
        m_hand_message = "The hands are as they were before they were changed.";
        readSongAgain();
      }
      m_hand_message_left = HandMessageTime;
      return true;
    }
  }

  const MouseInfo &mouse = Mouse();
  if (!mouse.newPress.left && !mouse.newPress.right)
    return false;
  if (mouse.y <= m_notes_top || mouse.y >= m_keyboard->KeysTop(m_notes_top))
    return false;
  const TranslatedNote *note = m_keyboard->FallingNoteAt(Layout::ScreenMarginX, m_notes_top, m_notes, m_show_duration,
                                                         m_state.midi->GetSongPositionInMicroseconds(), mouse.x, mouse.y);
  if (!note)
    return false;

  // A double click is two on the same note
  const bool twice = mouse.newPress.left && m_since_hand_click < HandDoubleClick && m_hand_clicked.start == note->start &&
                     m_hand_clicked.note_id == note->note_id && m_hand_clicked.track_id == note->track_id;
  if (mouse.newPress.left && !twice) {
    m_hand_clicked = *note;
    m_since_hand_click = 0;
    return false;
  }
  m_since_hand_click = HandDoubleClick;

  m_hand_message_left = HandMessageTime;
  string why = HandEdit::Why(*m_state.midi, m_state.song_path);
  const int to = why.empty() ? HandEdit::OtherHand(*m_state.midi, note->track_id) : -1;
  if (why.empty() && to < 0)
    why = "That note's track isn't one of the hands.";
  if (why.empty())
    why = HandEdit::Move(m_state.song_path, *m_state.midi, *note, static_cast<size_t>(to));
  if (!why.empty()) {
    m_hand_message = why;
    return false;
  }

  const bool to_left = m_state.midi->Tracks()[to].Hand() == HandLeft;
  m_hand_message = MidiEvent::NoteName(note->note_id) + " is the " + (to_left ? "left" : "right") +
                   " hand's now. Right click it again to move it back.";
  readSongAgain();
  return true;
}

// Of its file, which changed. It goes on from where it was, as it was chosen to be played.
void PlayingState::readSongAgain() {
  Midi *again = 0;
  try {
    again = new Midi(Midi::ReadFromFile(m_state.song_path));
  }
  catch (...) {
    m_hand_message = "The song couldn't be read again.";
    return;
  }
  if (again->Tracks().size() != m_state.midi->Tracks().size()) {
    delete again;
    m_hand_message = "The song changed too much to go on with it.";
    return;
  }

  const microseconds_t position = m_state.midi->GetSongPositionInMicroseconds();
  const static microseconds_t LeadIn = 5500000, LeadOut = 1000000;
  again->Reset(LeadIn, LeadOut);
  again->GoTo(position);

  m_sheet.Forget();
  delete m_state.midi;
  m_state.midi = again;
  applyTracks(m_state.track_properties);
}

// Whether it's shown, and everything else has to wait
bool PlayingState::updateBindings() {
  m_bindings_button = m_collapsed ? ButtonState() : ButtonState(Layout::ScreenMarginX, GetStateHeight() - 20, 56, 18);
  if (m_cursor_visible)
    m_bindings_button.Update(Mouse());

  if (!m_bindings_shown) {
    if (!IsKeyPressed(KeyBindings) && !(m_bindings_button.hit && !m_section_dragging && !m_volume.Dragging()))
      return false;

    m_bindings_shown = true;
    m_paused_before = m_paused;
    m_paused = true;
    silenceBackingNotes();
    return true;
  }

  // Nothing played meanwhile counts
  Listen();
  if (IsKeyPressed(KeyBindings) || IsKeyPressed(KeyEscape) || IsKeyPressed(KeySpace) || IsKeyPressed(KeyEnter) ||
      Mouse().released.left) {
    m_bindings_shown = false;
    m_paused = m_paused_before;
  }
  return true;
}

// Paused as with the space bar, and left so: back, it waits to be resumed
void PlayingState::Interrupt() {
  // Also once the key list is closed
  m_paused_before = true;
  if (m_paused)
    return;
  m_paused = true;
  m_section_done = false;
  // Now: there may be no update until it's back
  if (m_together == Host)
    updateTogether();
  silenceBackingNotes();
  m_state.dpms_thread->pauseScreensaver(false);
}

// Whether a key does something here now
bool PlayingState::isUsable(const Binding &b) const {
  return m_together == Solo || b.whose == Anybody || (b.whose == ByHost && m_together == Host);
}

// What it does here now
string PlayingState::bindingText(const Binding &b) const {
  const string key = b.key;
  if (m_together == Solo)
    return b.text;
  if (key == "Space")
    return m_together == Host || Ensemble::AnyoneStarts() ? "Pause for all, or go on" : "Pause here only: the others go on";
  if (key == "Shift+Space")
    return "Start the song again, for all";
  if (key == "Left, Right" && m_together == Host)
    return "Slower, faster, for all";
  if (key == "Page Up, Down" && m_together == Host)
    return "Back or forward 5 seconds, for all";
  if (key == "Lowest key +" && m_together == Guest)
    return "White key 1, 3: pause, back";
  return b.text;
}

void PlayingState::drawBindings(Renderer &renderer) const {
  renderer.ForceTexture(0);
  renderer.SetColor(Appearance::Map(Renderer::ToColor(0x40, 0x40, 0x40)));
  renderer.DrawQuad(0, 0, GetStateWidth(), GetStateHeight());
  renderer.SetColor(White);

  const vector<Binding> &bindings = Bindings();
  const int half = static_cast<int>(bindings.size() + 1) / 2 + 1;
  const int top = 78, width = GetStateWidth() / 2 - Layout::ScreenMarginX - 12;
  const int line = min(32, (GetStateHeight() - top - 50) / half);

  TextWriter title(GetStateWidth() / 2, 24, renderer, true, Layout::TitleFontSize);
  title << "Keys while playing";
  for (size_t i = 0; i < bindings.size(); ++i) {
    const bool right = static_cast<int>(i) >= half;
    const int x = Layout::ScreenMarginX + 8 + (right ? width + 20 : 0);
    const int y = top + static_cast<int>(right ? i - half : i) * line;
    if (!*bindings[i].key)
      continue;

    int size = min(15, line * 2 / 3);
    const ButtonState cap(x, y, 108, line - 6);
    const bool usable = isUsable(bindings[i]);
    Layout::DrawButtonBox(renderer, cap, false, usable);
    if (usable)
      Layout::DrawFitted(renderer, bindings[i].key, cap.x + 4, cap.x + cap.w - 4, cap.y + cap.h / 2, size);
    const string words = usable ? bindingText(bindings[i]) :
      STRING(bindings[i].key << (bindings[i].whose == ByHost ? ": only for the host" : ": not in an ensemble"));
    const string text = Layout::Fit(words, width - cap.w - 22, size, 9);
    TextWriter what(x + cap.w + 12, cap.y + cap.h / 2 - size * 2 / 3, renderer, false, size);
    if (usable)
      what << text;
    else
      what << Text(text, Renderer::ToColor(0x88, 0x88, 0x88));
  }

  TextWriter close(GetStateWidth() / 2, GetStateHeight() - 34, renderer, true, 14);
  close << Text("? or Esc, or a click, goes back to the song", Gray);
}

// Over the falling notes, which are darkened then, so in the same colors in
// either look. Drawn, so that it's sharp at any size. ? shows all of them.
void PlayingState::drawKeyLegend(Renderer &renderer, int center_x, int center_y, int width, int height,
                                 double alpha) const {
  // Those of Keys (? or F1) that are marked for it, in its words, down
  // each column in turn
  vector<const Binding *> shown;
  for (const Binding &b : Bindings())
    if (b.paused && isUsable(b))
      shown.push_back(&b);
  const int Columns = 3, Rows = (static_cast<int>(shown.size()) + Columns - 1) / Columns;
  const int TextGap = 12, ColumnGap = 40;

  const int line = min(40, height / Rows);
  if (line < 14)
    return;
  int size = max(9, min(18, line / 2));
  const int cap_h = line - 8;

  // As wide as the widest key and words, in each column
  int keys_w[Columns], text_w[Columns], total = 0;
  for (; size >= 9; --size) {
    total = (Columns - 1) * ColumnGap;
    for (int c = 0; c < Columns; ++c) {
      keys_w[c] = text_w[c] = 0;
      for (int r = 0; r < Rows && c * Rows + r < static_cast<int>(shown.size()); ++r) {
        const Binding &b = *shown[c * Rows + r];
        keys_w[c] = max(keys_w[c], max(cap_h, TextWriter::Width(b.key, size) + 16));
        text_w[c] = max(text_w[c], TextWriter::Width(bindingText(b), size));
      }
      total += keys_w[c] + TextGap + text_w[c];
    }
    if (total <= width)
      break;
  }

  const int a = static_cast<int>(alpha * 0xFF);
  const SDL_Color text_color = Renderer::ToColor(0xFF, 0xFF, 0xFF, a);
  int x = center_x - total / 2;
  for (int c = 0; c < Columns; ++c) {
    for (int r = 0; r < Rows && c * Rows + r < static_cast<int>(shown.size()); ++r) {
      const Binding &b = *shown[c * Rows + r];
      const int y = center_y - Rows * line / 2 + r * line + (line - cap_h) / 2;
      renderer.ForceTexture(0);
      renderer.SetColor(0xB0, 0xB0, 0xB0, a);
      renderer.DrawQuad(x, y, keys_w[c], cap_h);
      renderer.SetColor(0x50, 0x50, 0x50, a);
      renderer.DrawQuad(x + 1, y + 1, keys_w[c] - 2, cap_h - 2);
      // Text is tinted by the color set
      renderer.SetColor(White);
      TextWriter key(x + keys_w[c] / 2, y + cap_h / 2 - size * 2 / 3, renderer, true, size);
      key.keep_colors() << Text(b.key, text_color);
      TextWriter what(x + keys_w[c] + TextGap, y + cap_h / 2 - size * 2 / 3, renderer, false, size);
      what.keep_colors() << Text(bindingText(b), text_color);
    }
    x += keys_w[c] + TextGap + text_w[c] + ColumnGap;
  }
  renderer.SetColor(White);
}

void PlayingState::Finish() 
{
  m_state.dpms_thread->pauseScreensaver(false);
}

PlayingState::~PlayingState() {
  // Its notes would go on, if it was left in the middle
  silenceOthers();
  if (m_together == Host)
    Ensemble::End(m_song_over);
  else if (m_together == Guest && !m_song_over)
    Ensemble::Left(false);
  Ensemble::ClearPart();

  if (s_active == this)
    s_active = 0;

  Compatible::ShowMouseCursor();
}

// Below the keys, when there are fewer controls: the bars and one row
const static int CollapsedHeight = 78;

int PlayingState::CalcKeyboardHeight() const {
  // Start with the size of the screen
  int height = GetStateHeight();

  // Allow a couple lines of text below the keys
  height -= m_collapsed ? CollapsedHeight : Layout::ButtonFontSize * 8;

  return height;
}

const static char *ControlsFile = "controls.ini", *ControlsGroup = "controls";

void PlayingState::loadCollapsed() {
  GKeyFile *file = g_key_file_new();
  // A phone's screen is small: there it starts with fewer
#ifdef __ANDROID__
  m_collapsed = true;
#else
  m_collapsed = false;
#endif
  if (ProfileSettings::ReadOwn(file, ControlsFile) && g_key_file_has_key(file, ControlsGroup, "collapsed", nullptr))
    m_collapsed = g_key_file_get_boolean(file, ControlsGroup, "collapsed", nullptr);
  g_key_file_free(file);
}

void PlayingState::saveCollapsed() const {
  GKeyFile *file = g_key_file_new();
  if (ProfileSettings::ReadOwn(file, ControlsFile)) {
    g_key_file_set_boolean(file, ControlsGroup, "collapsed", m_collapsed);
    ProfileSettings::WriteOwn(file, ControlsFile);
  }
  g_key_file_free(file);
}

// The keys and the falling notes take the space, or give it back
void PlayingState::toggleCollapsed() {
  m_collapsed = !m_collapsed;
  saveCollapsed();
  placeSheet();
  m_keyboard->SetHeight(CalcKeyboardHeight() - m_notes_top);
}

void PlayingState::Play(microseconds_t delta_microseconds) {

  // Move notes, time tracking, everything
  // delta_microseconds = 0 means, that we are on pause
  m_previous_song_position = m_state.midi->GetSongPositionInMicroseconds();
  m_chord_notes.clear();

  // See advance: an update is never both in and out of the section
  const bool muted = m_state.section.active &&
    (m_previous_song_position < sectionStart() - 1 ||
     m_previous_song_position >= sectionEnd() - 1);

  MidiEventListWithTrackId evs = m_state.midi->Update(delta_microseconds);

  // These cycle is for keyboard updates (not falling keys)
  const size_t length = evs.size();
  for(size_t i = 0; i < length; ++i) {

    const size_t &track_id = evs[i].first;
    const MidiEvent &ev = evs[i].second;

    // Draw refers to the keys lighting up (automatically) -- not necessarily
    // the falling notes.  The KeyboardDisplay object contains its own logic
    // to decide how to draw the falling notes
    bool draw = false;
    bool play = false;
    switch (m_state.track_properties[track_id].mode) {
    case Track::ModeNotPlayed:           draw = false;  play = false;  break;
    case Track::ModePlayedButHidden:     draw = false;  play = true;   break;
    case Track::ModeYouPlay:             draw = false;  play = false;  break;
    case Track::ModeYouPlaySilently:     draw = false;  play = false;  break;
    case Track::ModeLearning:            draw = false;  play = false;   break;
    case Track::ModeLearningSilently:    draw = false;  play = false;  break;
    case Track::ModePlayedAutomatically: draw = true;   play = true;   break;
    case Track::ModeCount: break;
    }

    // Even in "You Play" tracks, we have to play the non-note
    // events as per usual.
    if (m_state.track_properties[track_id].mode
        && ev.Type() != MidiEventType_NoteOn
        && ev.Type() != MidiEventType_NoteOff)
      play = true;

    // Notes beyond a smaller keyboard can't be played, so they aren't asked
    // for. Where the track is heard, the computer plays them, so the music
    // is whole. Silently, they're left out, as the track's notes are.
    const Track::Mode mode = m_state.track_properties[track_id].mode;
    if ((mode == Track::ModeYouPlay || mode == Track::ModeLearning) &&
        (ev.Type() == MidiEventType_NoteOn || ev.Type() == MidiEventType_NoteOff) &&
        !isNoteInPlayableRange(ev.NoteNumber()))
      play = true;

    // Playing together, another device plays it, or somebody there does
    if (m_together != Solo && ev.Type() == MidiEventType_NoteOn && ev.NoteVelocity() > 0 &&
        (mode == Track::ModePlayedAutomatically || mode == Track::ModePlayedButHidden) &&
        !Ensemble::IsHeardHere(track_id, m_state.track_properties.size()))
      play = false;

    // Only the section is heard, not what leads to it or follows it
    if (muted && ev.Type() == MidiEventType_NoteOn && ev.NoteVelocity() > 0)
      continue;

    if (ev.Type() == MidiEventType_NoteOn || ev.Type() == MidiEventType_NoteOff) {
      int vel = ev.NoteVelocity();
      const string name = MidiEvent::NoteName(ev.NoteNumber());

      bool active = (vel > 0);
      // Display pressed or released a key based on information from a MIDI-file.
      // If this line is deleted, than no notes will be pressed automatically.
      // It is not related to falling notes.
      if (draw)
        m_keyboard->SetKeyActive(name, active, m_state.track_properties[track_id].color);
      filePressedKey(ev.NoteNumber(), active, track_id);
    }

    if (play && m_state.midi_out)
    {
      // Clone event
      MidiEvent ev_out = ev;
      int vel = ev.NoteVelocity();
      // Scale note's volume before playing
      ev_out.SetVelocity(scaledVelocity(vel));
      m_state.midi_out->Write(ev_out);

      if (ev.Type() == MidiEventType_NoteOn && vel > 0)
        m_backing_notes.insert(make_pair(int(ev.Channel()), int(ev.NoteNumber())));
      else if (ev.Type() == MidiEventType_NoteOn || ev.Type() == MidiEventType_NoteOff)
        m_backing_notes.erase(make_pair(int(ev.Channel()), int(ev.NoteNumber())));
    }
  }
}

double PlayingState::CalculateScoreMultiplier() const {
  const static double MaxMultiplier = 5.0;
  double multiplier = 1.0;

  const double combo_addition = m_current_combo / 10.0;
  multiplier += combo_addition;

  return min(MaxMultiplier, multiplier);
}

void PlayingState::Listen() {
  if (!m_state.midi_in)
    return;

  while (m_state.midi_in->KeepReading()) {

    MidiEvent ev = m_state.midi_in->Read();
    if (m_state.midi_in->ShouldReconnect())
    {
        m_state.midi_in->Reconnect();
        if (m_state.midi_out)
          m_state.midi_out->Reconnect();
        continue;
    }


    // Another voice chosen on the piano, and its bank
    if (ev.Type() == MidiEventType_ProgramChange || ev.Type() == MidiEventType_Controller) {
      if (Synths::Heard(m_state.midi_in->GetDeviceDescription().name, ev))
        pianoVoice(ev.ProgramNumber());
      continue;
    }

    const bool is_note = ev.Type() == MidiEventType_NoteOn || ev.Type() == MidiEventType_NoteOff;
    FILE *log = is_note ? inputLog() : nullptr;

    // Also while paused, to go on
    if (canPlay() && pianoCommand(ev)) {
      if (log)
        fprintf(log, "%10.1f  key     %-9s  used for a piano command, not played\n",
                m_state.midi->GetSongPositionInMicroseconds() / 1000.0, noteLabel(ev.NoteNumber()).c_str());
      continue;
    }

    // Just eat input if we're paused, or if it isn't a piano
    if (m_paused || !canPlay()) {
      if (log)
        fprintf(log, "%10.1f  key     %-9s  ignored: %s\n",
                m_state.midi->GetSongPositionInMicroseconds() / 1000.0, noteLabel(ev.NoteNumber()).c_str(),
                m_paused ? "paused" : "not playing");
      continue;
    }

    // We're only interested in NoteOn and NoteOff
    if (ev.Type() != MidiEventType_NoteOn && ev.Type() != MidiEventType_NoteOff)
      continue;

    // Octave Sliding
    ev.ShiftNote(m_note_offset);

    HandleNote(ev);
  }
}

int PlayingState::LowestKey(const SharedState &state) {
  const char note = state.keyboard.GetStartingNote();
  const int semitone = (note == 'C') ? 0 : (note == 'D') ? 2 : (note == 'E') ? 4 : (note == 'F') ? 5 :
                       (note == 'G') ? 7 : (note == 'A') ? 9 : 11;
  return (state.keyboard.GetStartingOctave() + 1) * 12 + semitone;
}

int PlayingState::lowestKey() const {
  return LowestKey(m_state);
}

int PlayingState::WhiteAbove(int lowest, int note, int most) {
  const static bool White[12] = { true, false, true, false, true, true, false, true, false, true, false, true };
  if (note <= lowest || !White[note % 12])
    return 0;
  int white = 0;
  for (int n = lowest + 1; n <= note; ++n)
    white += White[n % 12];
  return white <= most ? white : 0;
}

bool PlayingState::pianoCommand(const MidiEvent &ev) {
  if (!m_piano_commands)
    return false;
  if (ev.Type() != MidiEventType_NoteOn && ev.Type() != MidiEventType_NoteOff)
    return false;

  const int note = ev.NoteNumber();
  const bool down = (ev.Type() == MidiEventType_NoteOn && ev.NoteVelocity() > 0);
  const int lowest = lowestKey();

  if (note == lowest) {
    m_lowest_held = down;

    // It's only played if the song has it
    const TranslatedNoteSet &notes = m_state.midi->Notes();
    for (TranslatedNoteSet::const_iterator i = notes.begin(); i != notes.end(); ++i)
      if (static_cast<int>(i->note_id) == note + m_note_offset)
        return false;
    return true;
  }

  if (!down)
    return m_command_keys.erase(note) > 0;

  if (!m_lowest_held || note <= lowest)
    return false;

  // Which white key it is, counted from the lowest one
  const int white = WhiteAbove(lowest, note);
  static const PianoCommand Commands[] = { PianoNone, PianoPause, PianoRestart, PianoClose };
  if (white == 0)
    return false;

  m_piano_command = Commands[white];
  m_command_keys.insert(note);
  return true;
}

// A note the user pressed or released
void PlayingState::HandleNote(MidiEvent ev) {
  const microseconds_t cur_time = m_state.midi->GetSongPositionInMicroseconds();
  int note_number = ev.NoteNumber();
  string note_name = MidiEvent::NoteName(note_number);

  // On key release we have to look for existing "active" notes and turn them off.
  if (ev.Type() == MidiEventType_NoteOff || ev.NoteVelocity() == 0) {

    // NOTE: This assumes mono-channel input.  If they're piping an entire MIDI file
    //       (or even the *same* MIDI file) through another source, we could get the
    //       same NoteId on different channels -- and this code would start behaving
    //       incorrectly.
    for (ActiveNoteSet::iterator i = m_active_notes.begin(); i != m_active_notes.end(); ++i) {
      if (ev.NoteNumber() != i->note_id)
        continue;

      // Play it on the correct channel to turn the note we started
      // previously, off.
      ev.SetChannel(i->channel);
      if (m_state.midi_out)
        m_state.midi_out->Write(ev);

      m_active_notes.erase(i);
      break;
    }

    // User releases the key
    // If we delete this line, than all pressed keys will be gray until
    // it is unpressed automatically
    m_keyboard->SetKeyActive(note_name, false, Track::FlatGray);
    userPressedKey(note_number, false);
    if (m_together != Solo)
      Ensemble::Played(note_number, 0, 0, false, cur_time);
    if (FILE *log = inputLog())
      fprintf(log, "%10.1f  release %-9s%s\n", cur_time / 1000.0, noteLabel(note_number).c_str(),
              m_required_notes.count(note_number) ? "  waited for again: its chord isn't complete" : "");
    return;
  }

  TranslatedNoteSet::iterator closest_match = m_notes.end();
  for (TranslatedNoteSet::iterator i = m_notes.begin(); i != m_notes.end(); ++i) {

    const microseconds_t window_start = i->start - (KeyboardDisplay::NoteWindowLength / 2);
    const microseconds_t window_end = i->start + (KeyboardDisplay::NoteWindowLength / 2);

    // As soon as we start processing notes that couldn't possibly
    // have been played yet, we're done.
    if (window_start > cur_time)
      break;

    if (i->state != UserPlayable)
      continue;

    if (window_end > cur_time && i->note_id == ev.NoteNumber()) {

      if (closest_match == m_notes.end()) {
        closest_match = i;
        continue;
      }

      microseconds_t this_distance = cur_time - i->start;
      if (i->start > cur_time)
        this_distance = i->start - cur_time;

      microseconds_t known_best = cur_time - closest_match->start;
      if (closest_match->start > cur_time)
        known_best = closest_match->start - cur_time;

      if (this_distance < known_best)
        closest_match = i;
    }
  }

  if (closest_match == m_notes.end())
    closest_match = findLearnAhead(note_number);

  Track::TrackColor note_color = Track::FlatGray;

  if (closest_match != m_notes.end()) {
    note_color = m_state.track_properties[closest_match->track_id].color;

    // "Open" this note so we can catch the close later and turn off
    // the note.
    ActiveNote n;
    n.channel = closest_match->channel;
    n.note_id = closest_match->note_id;
    n.velocity = closest_match->velocity;
    m_active_notes.insert(n);

    // Play it
    ev.SetChannel(n.channel);
    ev.SetVelocity(scaledVelocity(n.velocity));
    if (m_together != Solo)
      Ensemble::Played(note_number, max(1, n.velocity), n.channel, true, cur_time);

    bool silently =
        m_state.track_properties[closest_match->track_id].mode == Track::ModeYouPlaySilently ||
        m_state.track_properties[closest_match->track_id].mode == Track::ModeLearningSilently;
    if (m_state.midi_out && !silently)
      m_state.midi_out->Write(ev);

    logPress(note_number, &*closest_match, false);

    // Right on time, as the statistics count it
    const long long off = static_cast<long long>(cur_time - closest_match->start) * 100 /
                          max(1, m_state.song_speed) + m_wait_time;
    int middle = 0, width = 0;
    if (llabs(off) <= AttemptRecorder::OnTimeWindow && !isSheetFull() &&
        m_keyboard->NoteColumn(Layout::ScreenMarginX, closest_match->note_id, middle, width))
      m_hit_effects.Launch(Appearance::GetHitEffect(), middle, m_keyboard->KeysTop(m_notes_top), width,
                           Track::ColorNoteWhite[note_color]);

    // Adjust our statistics
    recordHit(*closest_match);
    countStreak(closest_match->start);
    m_current_combo++;
    m_state.stats.longest_combo = max(m_current_combo, m_state.stats.longest_combo);

    TranslatedNote replacement = *closest_match;
    replacement.state = UserHit;

    m_notes.erase(closest_match);
    m_notes.insert(replacement);

    // When both hands have the same note at the same time, one press
    // plays both. Otherwise the other one could only be missed.
    vector<TranslatedNote> twins;
    for (TranslatedNoteSet::iterator i = m_notes.begin(); i != m_notes.end() && i->start <= replacement.start; ++i) {
      if (i->start == replacement.start && i->note_id == replacement.note_id && i->state == UserPlayable)
        twins.push_back(*i);
    }

    for (size_t i = 0; i < twins.size(); ++i) {
      recordHit(twins[i]);
      m_notes.erase(twins[i]);
      twins[i].state = UserHit;
      m_notes.insert(twins[i]);
    }
  }

  else {
    // Pressing a released chord note again isn't a mistake: it was already
    // scored, so just sound it and let the chord be completed.
    TranslatedNoteSet::const_iterator again = m_notes.end();
    if (m_required_notes.count(note_number))
      again = findHitNoteDueNow(note_number);

    if (again != m_notes.end()) {
      note_color = m_state.track_properties[again->track_id].color;

      ActiveNote n;
      n.channel = again->channel;
      n.note_id = again->note_id;
      n.velocity = again->velocity;
      m_active_notes.insert(n);

      ev.SetChannel(n.channel);
      ev.SetVelocity(scaledVelocity(n.velocity));

      const Track::Mode mode = m_state.track_properties[again->track_id].mode;
      if (m_state.midi_out && mode != Track::ModeYouPlaySilently && mode != Track::ModeLearningSilently)
        m_state.midi_out->Write(ev);
      logPress(note_number, nullptr, true);
    }
    else {
      logPress(note_number, nullptr, false);
      if (m_together != Solo)
        Ensemble::Played(note_number, 64, partChannel(), false, cur_time);

      // As a piano would sound it, with the instrument of your part
      if (soundsWrongKeys()) {
        ActiveNote n;
        n.channel = partChannel();
        n.note_id = note_number;
        n.velocity = ev.NoteVelocity();
        m_active_notes.insert(n);
        ev.SetChannel(n.channel);
        ev.SetVelocity(scaledVelocity(n.velocity));
        m_state.midi_out->Write(ev);
      }
      m_state.stats.stray_notes++;
      slip();
      recordWrong();
    }
  }

  m_state.stats.total_notes_user_pressed++;
  // Display a pressed key by an user
  // Display a colored key, if it is pressed correctly
  // Otherwise display a grey key
  // 
  // If we comment this code, than a missed user pressed key will not shown.
  // But correct presed key will be shown as usual.
  m_keyboard->SetKeyActive(note_name, true, note_color);
  userPressedKey(note_number, true);
}

void PlayingState::Resize() {
    placeSheet();
    m_notes_top = notesTop();
    rebuildKeyboard();
}

// Below the buttons, which would cover it
const static int SheetTop = 50;

// For what is said below it, if it's full
const static int MessageHeight = 30;

// Where the sheet music ends, if it takes all there is
int PlayingState::sheetBottom() const {
  // Alone, it also takes the place of the keys
  if (m_sheet.IsShown() && m_sheet.IsOnly())
    return CalcKeyboardHeight() - 4;
  return m_keyboard->KeysTop(m_notes_top) - 4;
}

bool PlayingState::isSheetFull() const {
  return m_sheet.IsShown() && m_sheet.IsFull();
}

int PlayingState::notesTop() const {
  return m_sheet.IsShown() && !m_sheet.IsFull() ? SheetTop + m_sheet.Height() : 0;
}

// The keys are where they are without it, if it's full
void PlayingState::placeSheet() {
  const int width = GetStateWidth() - Layout::ScreenMarginX*2;
  if (isSheetFull()) {
    const KeyboardDisplay whole(m_state.keyboard, width, CalcKeyboardHeight());
    const int bottom = m_sheet.IsOnly() ? CalcKeyboardHeight() - 4 : whole.KeysTop(0) - 4;
    m_sheet.SetSpace(width, max(60, bottom - SheetTop - MessageHeight));
  }
  else
    m_sheet.SetSpace(width, CalcKeyboardHeight() - SheetTop);
}

bool PlayingState::hasSheets() const {
  return m_sheet_bundled || SheetMusic::Available();
}

void PlayingState::updateSheet() {
  const static microseconds_t MessageTime = 6000000;

  if (!hasSheets()) {
    // It's only said to who asks for it
    if (IsKeyPressed(KeySheet)) {
      SheetMusic::SearchAgain();
      m_sheet_wanted = true;
      m_sheet_message = MessageTime;
    }
    if (!SheetMusic::IsSearching())
      m_sheet_message = max<microseconds_t>(0, m_sheet_message - static_cast<microseconds_t>(GetDeltaMicroseconds()));
    m_sheet_wanted = m_sheet_wanted && m_sheet_message > 0;
    return;
  }

  // Found after it was asked for
  m_sheet_message = 0;
  const bool wanted = m_sheet_wanted && !m_sheet.IsOn();
  m_sheet_wanted = false;

  m_sheet_button = ButtonState(Layout::ScreenMarginX + 176, 8, 70, 34);
  if (m_cursor_visible)
    m_sheet_button.Update(Mouse());

  m_sheet.Open(*m_state.midi, m_state.track_properties);
  if (wanted || IsKeyPressed(KeySheet) || m_sheet_button.hit)
    m_sheet.Toggle(*m_state.midi, m_state.track_properties);

  m_sheet.Update(m_state.midi->GetSongPositionInMicroseconds(), static_cast<microseconds_t>(GetDeltaMicroseconds()));
  m_sheet_notice = max<microseconds_t>(0, m_sheet_notice - static_cast<microseconds_t>(GetDeltaMicroseconds()));
  placeSheet();
  if (notesTop() != m_notes_top) {
    m_notes_top = notesTop();
    m_keyboard->SetHeight(CalcKeyboardHeight() - m_notes_top);
  }
  scrollSheet();

  microseconds_t from, to;
  const bool selected = shownSection(from, to);
  m_sheet.SetSelection(selected ? from : 0, selected ? to : 0);
}

// While paused, by the wheel, by dragging it or with the keys
void PlayingState::scrollSheet() {
  if (!m_paused || !m_sheet.IsShown()) {
    m_sheet_dragging = m_sheet_selecting = false;
    m_sheet.StopScrolling();
    m_sheet.SetHover(-1);
    if (!m_paused && m_sheet_lit) {
      m_sheet_lit = false;
      m_keyboard->ResetActiveKeys();
    }
    return;
  }

  const MouseInfo &mouse = Mouse();
  if (mouse.wheel != 0)
    m_sheet.Scroll(-mouse.wheel);
  if (IsKeyPressed(KeyUp))
    m_sheet.Scroll(-1);
  if (IsKeyPressed(KeyDown))
    m_sheet.Scroll(1);

  // A click is never completely still
  const static int ClickDistance = 4;
  const int measure = m_sheet.MeasureFrom(mouse.x - Layout::ScreenMarginX, mouse.y - SheetTop);
  const ButtonState area(Layout::ScreenMarginX, SheetTop, GetStateWidth() - Layout::ScreenMarginX*2, m_sheet.Height());
  if (mouse.newPress.left && mouse.x >= area.x && mouse.x < area.x + area.w && mouse.y >= area.y && mouse.y < area.y + area.h) {
    m_sheet_dragging = true;
    m_sheet_drag_moved = false;
    m_sheet_drag_x = mouse.x;
    m_sheet_drag_y = mouse.y;
    m_sheet_clicked = measure;
  }

  if (m_sheet_dragging) {
    const int dx = abs(mouse.x - m_sheet_drag_x), dy = abs(mouse.y - m_sheet_drag_y);
    if (!m_sheet_drag_moved && max(dx, dy) > ClickDistance) {
      m_sheet_drag_moved = true;

      // Along the line it selects, across them it scrolls
      m_sheet_selecting = (dx >= dy && m_sheet_clicked >= 0);
      m_sheet_selected = m_sheet_clicked;
    }

    if (m_sheet_selecting) {
      if (measure >= 0)
        m_sheet_selected = measure;
    }
    else if (m_sheet_drag_moved && mouse.y != m_sheet_drag_y) {
      m_sheet.Scroll(m_sheet.LinesIn(m_sheet_drag_y - mouse.y));
      m_sheet_drag_y = mouse.y;
    }

    if (!mouse.held.left) {
      const bool selecting = m_sheet_selecting;
      m_sheet_dragging = m_sheet_selecting = false;
      if (selecting)
        selectMeasures(m_sheet_clicked, m_sheet_selected);
      else if (!m_sheet_drag_moved && m_sheet_clicked >= 0)
        goToMeasure(m_sheet_clicked);
    }
  }
  m_sheet.SetHover(m_cursor_visible && !m_sheet_drag_moved ? measure : -1);
  if (!m_sheet_dragging)
    m_sheet_drag_moved = false;

  // Like on the progress bar
  if (!m_sheet_dragging && mouse.newPress.right && m_sheet.Contains(mouse.x - area.x, mouse.y - area.y))
    clearSection();
}

// To its first notes, which are yet to be played
void PlayingState::goToMeasure(size_t measure) {
  const static microseconds_t Together = 60000, NoticeTime = 3000000;

  const microseconds_t start = m_sheet.Start(measure);
  const microseconds_t end = measureEnd(measure);
  microseconds_t position = start - 1;
  if (m_state.section.active) {
    const microseconds_t first = sectionStart();
    if (end <= first || start >= sectionEnd()) {
      m_sheet_notice = NoticeTime;
      return;
    }
    position = max(position, first - 1);
  }
  m_sheet_notice = 0;

  m_state.midi->GoTo(position);
  if (m_state.midi_out)
    m_state.midi_out->Reset();
  sendProgramsUntil(position);

  m_required_notes.clear();
  m_chord_notes.clear();
  m_backing_notes.clear();
  m_wait_time = 0;
  m_keyboard->ResetActiveKeys();
  m_streak.Reset();
  m_streak.NewPass();

  // What is skipped wasn't missed
  m_notes = m_state.midi->Notes();
  m_notes_history.clear();
  filterNotesBySection();
  SetupNoteState();
  eraseUntilTime(position);

  m_should_retry = false;
  m_should_wait_after_retry = false;
  m_retry_start = position;
  m_section_done = false;
  m_sheet.Stay(m_state.midi->GetSongPositionInMicroseconds());

  // The keys it begins with, until the song goes on
  microseconds_t chord = -1;
  for (const TranslatedNote &n : m_state.midi->Notes()) {
    const Track::Properties &track = m_state.track_properties[n.track_id];
    if (n.start <= position || n.start >= end || track.mode == Track::ModeNotPlayed || track.mode == Track::ModePlayedButHidden)
      continue;
    if (chord < 0)
      chord = n.start;
    if (n.start > chord + Together)
      break;
    m_keyboard->SetKeyActive(MidiEvent::NoteName(n.note_id), true, track.color);
    m_sheet_lit = true;
  }
}

void PlayingState::drawSheet(Renderer &renderer) const {
  if (isSheetFull()) {
    renderer.ForceTexture(0);
    renderer.SetColor(SheetView::PaperColor());
    renderer.DrawQuad(0, 0, GetStateWidth(), sheetBottom());
  }
  if (m_sheet.IsShown())
    m_sheet.Draw(renderer, Layout::ScreenMarginX, SheetTop);

  string message = hasSheets() ? m_sheet.Message() : "";
  if (!hasSheets() && m_sheet_message > 0)
    message = SheetMusic::Status() + (SheetMusic::IsSearching() ? "" : " See Sheet in Help.");
  if (m_sheet_notice > 0)
    message = "That measure isn't in the section being practiced";
  if (!message.empty())
    drawMessage(renderer, message, SheetTop);
}

int PlayingState::handsLeft() const {
  return Layout::ScreenMarginX + (hasSheets() ? 252 : 176);
}

bool PlayingState::handsShown() const {
  return m_paused && m_hands_editable == 1 && !isSheetFull();
}

// Over the pause, which hides what's under it
void PlayingState::drawHands(Renderer &renderer) const {
  if (m_cursor_visible && hasSheets())
    Layout::DrawTextButton(renderer, m_sheet_button, m_sheet.ModeName(), m_sheet.IsOn());
  if (!handsShown() || (!m_cursor_visible && !m_hand_editing))
    return;
  Layout::DrawTextButton(renderer, m_hands_button, "Hands", m_hand_editing);
  if (m_hand_editing && HandEdit::HasBackup(m_state.song_path))
    Layout::DrawTextButton(renderer, m_hands_undo, "Undo all");
}

bool PlayingState::showsHints() const {
  if (m_hand_editing || isSheetFull() || m_bindings_shown)
    return false;
  return m_paused || m_state.midi->GetSongPositionInMicroseconds() < m_first_own_note;
}

// Your next notes, a little more than the first of them: the keys they're
// on, and from where to where each hand goes
void PlayingState::updateHints() {
  const static microseconds_t Phrase = 1500000;
  m_hint_keys.clear();
  m_hint_text.clear();
  if (!showsHints())
    return;

  const microseconds_t now = m_state.midi->GetSongPositionInMicroseconds();
  microseconds_t first = -1;
  map<size_t, pair<int, int> > ranges;   // by track: lowest, highest
  for (const TranslatedNote &n : m_notes) {
    if (n.start < now || n.state != UserPlayable)
      continue;
    if (first < 0)
      first = n.start;
    if (n.start > first + Phrase)
      break;
    const int note = static_cast<int>(n.note_id);
    m_hint_keys[note] = m_state.track_properties[n.track_id].color;
    auto range = ranges.find(n.track_id);
    if (range == ranges.end())
      ranges[n.track_id] = make_pair(note, note);
    else
      range->second = make_pair(min(range->second.first, note), max(range->second.second, note));
  }

  // The left hand first, as on the keys
  vector<pair<int, string> > parts;
  for (const auto &range : ranges) {
    const MidiTrack &track = m_state.midi->Tracks()[range.first];
    const string from = MidiEvent::NoteName(range.second.first), to = MidiEvent::NoteName(range.second.second);
    const string name = track.Hand() == HandLeft ? "Left hand" : track.Hand() == HandRight ? "Right hand" :
                        STRING("Track " << range.first + 1);
    parts.push_back(make_pair(range.second.first, name + ": " + (from == to ? from : from + " to " + to)));
  }
  sort(parts.begin(), parts.end());

  string text = m_song_key.empty() ? "" : "Key of " + m_song_key;
  for (const auto &part : parts)
    text += (text.empty() ? "" : "   \u00B7   ") + part.second;
  // Where a smaller keyboard is
  if (m_state.keyboard.GetSize() != KeyboardSize::Size88)
    text += STRING("   \u00B7   Your keys: " << MidiEvent::NoteName(m_shown_keyboard.GetMinPlayableNote()) << " to "
                   << MidiEvent::NoteName(m_shown_keyboard.GetMaxPlayableNote())
                   << (m_note_offset ? STRING(" (Octave " << (m_note_offset > 0 ? "+" : "") << m_note_offset / 12 << ")") : ""));
  m_hint_text = text;
}

void PlayingState::drawHints(Renderer &renderer, int y) const {
  if (!showsHints())
    return;
  if (!(m_sheet.IsShown() && m_sheet.IsOnly()))
    m_keyboard->DrawMarks(renderer, Layout::ScreenMarginX, m_notes_top, m_hint_keys);
  if (!m_hint_text.empty())
    drawMessage(renderer, m_hint_text, y);
}

int PlayingState::drawMessage(Renderer &renderer, const string &message, int y) const {
  int size = 14;
  const string text = Layout::Fit(message, GetStateWidth() - 4*Layout::ScreenMarginX, size);
  const int width = TextWriter::Width(text, size) + 2*Layout::LabelPadding, x = GetStateWidth() / 2;
  renderer.ForceTexture(0);
  renderer.SetColor(0, 0, 0, 0xE0);
  renderer.DrawQuad(x - width / 2, y, width, 26);
  renderer.SetColor(White);
  TextWriter writer(x, y + 4, renderer, true, size);
  writer.keep_colors() << Text(text, White);
  return x - width / 2;
}

void PlayingState::updateCursor() {
  const static microseconds_t HideAfter = 2000000;
  const MouseInfo &mouse = Mouse();

  const bool moved = m_cursor_known && (mouse.x != m_cursor_x || mouse.y != m_cursor_y);
  m_cursor_known = true;
  m_cursor_x = mouse.x;
  m_cursor_y = mouse.y;

  m_cursor_idle = moved ? 0 : m_cursor_idle + static_cast<microseconds_t>(GetDeltaMicroseconds());

  // Don't take the button away from under the cursor
  const bool visible = moved || (m_cursor_visible && (m_cursor_idle < HideAfter || m_home_button.Hovering() || m_fullscreen.Hovering() || m_volume.Hovering() ||
                        m_section_dragging || m_back_button.hovering || m_section_bar.hovering || m_repeat_button.hovering || m_clear_button.hovering || m_remember_button.hovering || m_sheet_button.hovering ||
                        m_hands_button.hovering || m_hands_undo.hovering || m_trim_button.hovering || isOverControls()));
  if (visible != m_cursor_visible) {
    m_cursor_visible = visible;

    if (visible)
      Compatible::ShowMouseCursor();
    else
      Compatible::HideMouseCursor();
  }

  m_fullscreen.Place(Layout::ScreenMarginX + 46, 12);
  m_back_button = ButtonState(Layout::ScreenMarginX + 100, 8, 70, 34);
  if (m_cursor_visible) {
    m_home_button.Update(mouse);
    m_back_button.Update(mouse);
    m_fullscreen.Update(mouse);
  }
}

// Zoom and Octave themselves put it back as it was at first
vector<ButtonState *> PlayingState::controls() {
  return { &m_pause, &m_backward, &m_forward, &m_slower, &m_faster, &m_zoom_out, &m_zoom_box, &m_zoom_in,
           &m_octave_down, &m_octave_box, &m_octave_up, &m_quieter, &m_louder, &m_collapse_button };
}

bool PlayingState::isOverControls() {
  for (const ButtonState *b : controls())
    if (b->hovering)
      return true;
  if (m_bindings_button.hovering)
    return true;
  for (const ButtonState &b : m_how_buttons)
    if (b.hovering)
      return true;
  for (const ButtonState &b : m_who_buttons)
    if (b.hovering)
      return true;

  return false;
}

// Two rows below the progress bar, in the right corner, or one
void PlayingState::placeControls() {
  const static int Height = 28, Gap = 4, GroupGap = 12, Arrow = 26;

  const int right = GetStateWidth() - Layout::ScreenMarginX;
  int x = right, y = CalcKeyboardHeight() + 46;
  const auto place = [&](ButtonState &b, int width, int gap) {
    x -= width;
    b = ButtonState(x, y, width, Height);
    x -= gap;
  };

  // Less or More: at the end of the bottom line, or of the only row
  if (m_collapsed)
    place(m_collapse_button, CollapseWidth, GroupGap);
  else
    m_collapse_button = ButtonState(right - CollapseWidth, GetStateHeight() - 20, CollapseWidth, 18);

  place(m_faster, Arrow, 0);
  place(m_speed_box, 94, 0);
  place(m_slower, Arrow, GroupGap);
  place(m_forward, 50, Gap);
  place(m_backward, 50, Gap);
  place(m_pause, 80, Gap);

  if (m_collapsed) {
    for (ButtonState *b : { &m_louder, &m_quieter, &m_volume_box, &m_octave_up, &m_octave_box, &m_octave_down,
                            &m_zoom_in, &m_zoom_box, &m_zoom_out })
      *b = ButtonState();
  }
  else {
    x = right;
    y += Height + Gap;
    place(m_louder, Arrow, 8);
    x -= VolumeSlider::Width;
    m_volume.Place(x, y + Height / 2 - 10);
    x -= 8;
    place(m_quieter, Arrow, 0);
    place(m_volume_box, 48, 6);
    place(m_octave_up, Arrow, 0);
    place(m_octave_box, 80, 0);
    place(m_octave_down, Arrow, GroupGap);
    place(m_zoom_in, Arrow, 0);
    place(m_zoom_box, 50, 0);
    place(m_zoom_out, Arrow, GroupGap);
  }
}

void PlayingState::updateControls() {
  if (IsKeyPressed(KeyControls))
    toggleCollapsed();
  placeControls();

  // Placing them forgot what was hit. Without a cursor, nothing can be.
  if (!m_cursor_visible)
    return;

  for (ButtonState *b : controls()) {
    b->Update(Mouse());

    // Dragging over the progress bar may end here
    b->hit = b->hit && !m_section_dragging && !m_volume.Dragging();
  }
  if (!m_collapsed)
    m_volume.Update(Mouse(), m_state.base_volume);
  // Where they go now, without what was hit
  if (m_collapse_button.hit) {
    toggleCollapsed();
    placeControls();
  }
}

// The whole score, and what each hand added to it
void PlayingState::drawScore(Renderer &renderer) const {
  struct Part { string text; SDL_Color color; int size; bool has_square; SDL_Color square; };
  vector<Part> parts;

  const SongStatistics &stats = m_state.stats;
  const int total_size = Layout::TitleFontSize + 4;
  parts.push_back({ STRING(stats.Points()), White, total_size, false, White });

  if (m_recorder.Get().hand == "both") {
    for (TrackHand hand : { HandLeft, HandRight }) {
      SDL_Color color = White;
      for (size_t i = m_state.track_properties.size(); i-- > 0;)
        if (TrackStore::IsPlayedByUser(m_state.track_properties[i].mode) && m_state.midi->Tracks()[i].Hand() == hand)
          color = Track::ColorNoteWhite[m_state.track_properties[i].color];

      parts.push_back({ hand == HandLeft ? STRING("L " << stats.LeftPoints()) : STRING("R " << stats.RightPoints()),
                        White, 14, true, color });
    }
  }

  parts.push_back({ STRING("x" << fixed << setprecision(1) << CalculateScoreMultiplier()),
                    Renderer::ToColor(138, 226, 52), Layout::ButtonFontSize, false, White });
  if (m_should_retry)
    parts.push_back({ "Retry", Renderer::ToColor(114, 159, 207), Layout::ButtonFontSize, false, White });

  const static int Gap = 12, SquareWidth = 15;
  const int left = Layout::ScreenMarginX + 50;
  const auto width = [](const Part &p) { return (p.has_square ? SquareWidth : 0) + TextWriter::Width(p.text, p.size); };

  // Until it fits before the buttons
  for (int smaller = 0; smaller < 8; ++smaller) {
    int end = left - Gap;
    for (const Part &p : parts)
      end += Gap + width(p);
    if (end <= m_pause.x - Gap)
      break;
    for (Part &p : parts)
      p.size = max(10, p.size - 1);
  }

  const int middle = m_pause.y + m_pause.h / 2;
  TextWriter label(Layout::ScreenMarginX, middle - 9, renderer, false, Layout::TimeFontSize);
  label << Text("Score", Gray);

  int x = left;
  for (const Part &p : parts) {
    if (p.has_square) {
      renderer.ForceTexture(0);
      renderer.SetColor(p.square);
      renderer.DrawQuad(x, middle - 5, 11, 11);
      renderer.SetColor(White);
    }
    TextWriter writer(x + (p.has_square ? SquareWidth : 0), middle - p.size * 2 / 3, renderer, false, p.size);
    writer << Text(p.text, p.color);
    x += width(p) + Gap;
  }
}

// A flame, the count, and a shield for each save banked to forgive a slip.
// Boxed over the sheet, like its messages.
void PlayingState::drawStreakCount(Renderer &renderer, int center_x, int y, int size, bool boxed) const {
  const string text = STRING(m_streak.Count() << " in a row");
  const int saves = m_streak.Saves();
  const int icon = size, gap = size / 3, shield = size * 4 / 5;
  const int width = icon + gap + TextWriter::Width(text, size) + (saves ? gap + saves * (shield + 3) : 0);
  int x = center_x - width / 2;

  renderer.ForceTexture(0);
  if (boxed) {
    renderer.SetColor(0, 0, 0, 0xE0);
    renderer.DrawQuad(x - Layout::LabelPadding, y - 4, width + 2 * Layout::LabelPadding, 26);
  }

  StatIcons::Draw(renderer, StatIcons::Streak, x, y + size / 10, icon);
  x += icon + gap;
  TextWriter count(x, y, renderer, false, size);
  count.keep_colors() << Text(text, White);
  x += TextWriter::Width(text, size) + gap;
  for (int i = 0; i < saves; ++i, x += shield + 3)
    StatIcons::Draw(renderer, StatIcons::Save, x, y + size / 10 + (icon - shield) / 2, shield);
}

void PlayingState::drawStreak(Renderer &renderer) const {
  const static int ShownFrom = 5;

  m_fireworks.Draw(renderer, m_keyboard->KeysTop(m_notes_top));
  if (!isSheetFull())
    m_hit_effects.Draw(renderer);

  // There's only music where they would be
  if (isSheetFull()) {
    if (m_praise_left > 0)
      drawMessage(renderer, m_praise, sheetBottom() - MessageHeight + 2);
    else if (m_streak.Count() >= ShownFrom)
      drawStreakCount(renderer, GetStateWidth() / 2, sheetBottom() - MessageHeight + 6, 14, true);
    return;
  }

  if (m_streak.Count() >= ShownFrom) {
    const int size = 18 + min(12, m_streak.Count() / 8);
    drawStreakCount(renderer, GetStateWidth() / 2, m_notes_top + (m_notes_top ? 70 : 150) - size / 2, size, false);
  }

  if (m_praise_left > 0) {
    const int alpha = static_cast<int>(min<microseconds_t>(255, m_praise_left * 255 / 500000));
    TextWriter praise(GetStateWidth() / 2, m_notes_top + (m_notes_top ? 24 : 104), renderer, true, 28);
    praise.keep_colors() << Text(m_praise, Renderer::ToColor(255, 255, 255, alpha));
  }
}

void PlayingState::drawControls(Renderer &renderer) const {
  drawScore(renderer);

  Layout::DrawTextButton(renderer, m_pause, m_paused ? "Resume" : "Pause", m_paused);
  // The host's, in an ensemble
  const bool leads = m_together != Guest;
  Layout::DrawTextButton(renderer, m_backward, "-5 s", false, leads);
  Layout::DrawTextButton(renderer, m_forward, "+5 s", false, leads);

  if (leads) {
    Layout::DrawArrowButton(renderer, m_slower, false);
    Layout::DrawArrowButton(renderer, m_faster, true);
  }
  else {
    Layout::DrawButtonBox(renderer, m_slower, false, false);
    Layout::DrawButtonBox(renderer, m_faster, false, false);
  }
  // Following, the host's tempo: held until its clock is known, not the default
  const bool tempo_known = m_together != Guest || Ensemble::ClockKnown();
  Layout::DrawTextButton(renderer, m_speed_box,
                         tempo_known ? STRING(m_state.song_speed << "% Speed") : "--% Speed", false, leads);
  Layout::DrawTextButton(renderer, m_collapse_button, m_collapsed ? "More" : "Less");
  if (m_collapsed)
    return;

  Layout::DrawArrowButton(renderer, m_zoom_out, false);
  Layout::DrawTextButton(renderer, m_zoom_box, "Zoom");
  Layout::DrawArrowButton(renderer, m_zoom_in, true);

  const int octave = m_note_offset / 12;
  Layout::DrawArrowButton(renderer, m_octave_down, false);
  Layout::DrawTextButton(renderer, m_octave_box, STRING("Octave " << (octave > 0 ? "+" : "") << octave), octave != 0);
  Layout::DrawArrowButton(renderer, m_octave_up, true);

  const ButtonState &v = m_volume_box;
  Layout::DrawFitted(renderer, STRING(lround(m_state.base_volume * 100) << "%"), v.x, v.x + v.w, v.y + v.h / 2, 14);
  Layout::DrawTextButton(renderer, m_quieter, "-");
  Layout::DrawTextButton(renderer, m_louder, "+");
  m_volume.Draw(renderer, m_state.base_volume);
}

void PlayingState::Update() {
  if (updateTogether())
    return;
  if (m_together != Solo) {
    tellPart();
    tellScore(false);
    m_state.stats.together = m_state.stats.together || m_together == Guest || !Ensemble::Others().empty();
  }
  if (m_paused || m_together == Solo)
    silenceOthers();
  updateOthers(static_cast<microseconds_t>(GetDeltaMicroseconds()));

  updateCursor();

  updateControls();

  if (updateBindings())
    return;

  if (updateHands())
    return;

  const microseconds_t frame_time = static_cast<microseconds_t>(GetDeltaMicroseconds());
  m_fireworks.Advance(frame_time);
  m_hit_effects.Advance(frame_time);
  m_praise_left = max<microseconds_t>(0, m_praise_left - frame_time);
  m_no_piano_left = max<microseconds_t>(0, m_no_piano_left - frame_time);
  m_together_message_left = max<microseconds_t>(0, m_together_message_left - frame_time);

  // Calculate how visible the title bar should be
  const static double fade_in_ms = 350.0;
  const static double stay_ms = 2500.0;
  const static double fade_ms = 500.0;

  m_title_alpha = 0.0;
  unsigned long ms = GetStateMicroseconds() * max(m_state.song_speed, 50) / 100000;

  if (double(ms) <= stay_ms)
    m_title_alpha = min(1.0, ms / fade_in_ms);

  if (double(ms) >= stay_ms)
    m_title_alpha = min(max((fade_ms - (ms - stay_ms)) / fade_ms, 0.0), 1.0);

  // Lock down the alpha so that if you are slowing the song down as it
  // fades out, it doesn't cut back into a much higher alpha value
  m_title_alpha = min(m_title_alpha, m_max_allowed_title_alpha);

  if (double(ms) > stay_ms)
    m_max_allowed_title_alpha = m_title_alpha;

  microseconds_t delta_microseconds = static_cast<microseconds_t>(GetDeltaMicroseconds());

  // The 100 term is really paired with the playback speed, but this
  // formation is less likely to produce overflow errors.
  delta_microseconds = (delta_microseconds / 100) * m_state.song_speed;

  if (m_paused)
    delta_microseconds = 0;

  // Counted in after a pause: the song waits
  if (m_resume_left > 0) {
    m_resume_left = m_paused ? 0 : max<microseconds_t>(0, m_resume_left - static_cast<microseconds_t>(GetDeltaMicroseconds()));
    delta_microseconds = 0;
  }

  // By the clock instead, whatever the frames here take
  if (m_together != Solo && !m_first_update) {
    delta_microseconds = togetherDelta();
    m_required_notes.clear();
  }

  // Our delta milliseconds on the first frame after state start is extra
  // long because we just reset the MIDI.  By skipping the "Play" that
  // update, we don't have an artificially fast-forwarded start.
  if (!m_first_update) {
    if (areAllRequiredKeysPressed() == m_log_waiting) {
      m_log_waiting = !m_log_waiting;
      logRequired(m_log_waiting ? "WAIT   " : "go on  ");
    }

    if (areAllRequiredKeysPressed())
    {
      m_wait_time = 0;
      advance(delta_microseconds);
//    m_should_wait_after_retry = false; // always reset onces pressed
    }
    else {
      m_current_combo = 0;

      // Let backing notes ring through a short hesitation, but
      // don't leave them hanging during a long wait.
      const static microseconds_t MaxBackingRing = 1000000;
      if (!m_paused) {
        const microseconds_t waited = static_cast<microseconds_t>(GetDeltaMicroseconds());
        m_wait_time += waited;
        m_recorder.Wait(waited, isReplaying());
      }
      // Looking for the right keys is fine, but not for this long
      const static microseconds_t MaxStreakWait = 3000000;
      if (m_wait_time >= MaxStreakWait)
        slip();

      if (m_wait_time >= MaxBackingRing)
        silenceBackingNotes();
    }

    Listen();
    countPractice();
  }

  m_first_update = false;
  m_together_position = m_state.midi->GetSongPositionInMicroseconds();
  countIn();

  microseconds_t cur_time = m_state.midi->GetSongPositionInMicroseconds();

  m_furthest_position = max(m_furthest_position, cur_time);

  // Delete notes that are finished playing (and are no longer available to hit)
  TranslatedNoteSet::iterator i = m_notes.begin();
  while (i != m_notes.end()) {
    TranslatedNoteSet::iterator note = i++;

    const microseconds_t window_end = note->start + (KeyboardDisplay::NoteWindowLength / 2);

    if (m_state.midi_in && note->state == UserPlayable && window_end <= cur_time){
      TranslatedNote note_copy = *note;
      note_copy.state = UserMissed;
      slip();

      // Counted right away, since a retry may come before the note ends
      if (m_recorder.Miss(note_copy, m_state.song_speed)) {
        m_state.stats.notes_user_could_have_played++;
        m_state.stats.speed_integral += m_state.song_speed;
      }

      m_notes.erase(note);
      m_notes.insert(note_copy);

      // Re-connect the (now-invalid) iterator to the replacement
      note = m_notes.find(note_copy);

      if (m_state.track_properties[note->track_id].is_retry_on
          && !m_should_wait_after_retry)
        // They missed a note and should retry
        // We don't count misses while waiting after retry
        m_should_retry = true;
    }

    if (note->start > cur_time)
      break;

    if (note->end < cur_time && window_end < cur_time) {

      if (note->state == UserMissed) {
        // They missed a note, reset the combo counter
        m_current_combo = 0;
      }

      TranslatedNote history_note = *note;
      m_notes_history.insert(history_note);
      m_notes.erase(note);
    }
  }

  if (m_together != Guest)
    updateSection();
  // Read again, trimmed, by another
  if (m_trim_reloaded)
    return;
  updateSheet();
  updatePlayed();

  const static int MaxOffset = 48;
  if (IsKeyPressed(KeyGreater) || m_octave_up.hit)
    m_note_offset = min(+MaxOffset, m_note_offset + 12);

  if (IsKeyPressed(KeyLess) || m_octave_down.hit)
    m_note_offset = max(-MaxOffset, m_note_offset - 12);

  if (m_octave_box.hit)
    m_note_offset = 0;
  followOctave();
  updateHints();

  const microseconds_t MinShowDuration = 250000, MaxShowDuration = 10000000;
  // These scroll the sheet music while it can be read
  const bool zoom_keys = !(m_paused && m_sheet.IsShown());
  if ((zoom_keys && IsKeyPressed(KeyUp)) || m_zoom_in.hit)
    m_show_duration = max(MinShowDuration, m_show_duration - 250000);

  if ((zoom_keys && IsKeyPressed(KeyDown)) || m_zoom_out.hit)
    m_show_duration = min(MaxShowDuration, m_show_duration + 250000);

  if (m_zoom_box.hit)
    m_show_duration = DefaultShowDurationMicroseconds;

  const bool leads = m_together != Guest;
  if (leads && (IsKeyPressed(KeyLeft) || m_slower.hit))
    m_state.song_speed = max(0, m_state.song_speed - 10);

  if (leads && (IsKeyPressed(KeyRight) || m_faster.hit))
    m_state.song_speed = min(400, m_state.song_speed + 10);

  if (IsKeyPressed(KeyVolumeDown) || m_quieter.hit)
    VolumeSlider::Change(m_state.base_volume, -1);

  if (IsKeyPressed(KeyVolumeUp) || m_louder.hit)
    VolumeSlider::Change(m_state.base_volume, 1);

  if (leads && (IsKeyPressed(KeyForward) || m_forward.hit)) {
    // Go 5 seconds forward
    microseconds_t cur_time = m_state.midi->GetSongPositionInMicroseconds();
    microseconds_t new_time = cur_time + 5000000;
    if (m_state.section.active)
      new_time = max(sectionStart() - sectionLeadIn(),
                     min(sectionEnd() - 1, new_time));
    seekTo(new_time);
  }
  else
  if (leads && (IsKeyPressed(KeyBackward) || m_backward.hit)) {
    // Go 5 seconds back
    microseconds_t cur_time = m_state.midi->GetSongPositionInMicroseconds();
    microseconds_t new_time = cur_time - 5000000;
    if (m_state.section.active)
      new_time = max(sectionStart() - sectionLeadIn(),
                     min(sectionEnd() - 1, new_time));
    seekTo(new_time);
  }
  else
  {
    // Check retry conditions
    // track_properties
    microseconds_t next_bar_time =
        m_state.midi->GetNextBarInMicroseconds(m_retry_start);
    microseconds_t cur_time = m_state.midi->GetSongPositionInMicroseconds();
    // Check point in future
    microseconds_t checkpoint_time = cur_time + delta_microseconds + 1;
//  microseconds_t checkpoint_time = cur_time;
    bool next_bar_exists = next_bar_time != 0;
    bool next_bar_reached = checkpoint_time > next_bar_time;
    if (next_bar_exists && next_bar_reached)
    {
      if (m_should_retry && m_together == Solo)
      {
        TranslatedNoteSet old = m_notes;
        old.insert(m_notes_history.begin(), m_notes_history.end());

        // Forget failed notes
        m_should_retry = false;
        // Should wait after retry for initial keys to be pressed
        m_should_wait_after_retry = true;
        m_streak.NewPass();

        microseconds_t delta_microseconds = static_cast<microseconds_t>(GetDeltaMicroseconds());
        microseconds_t new_time= m_retry_start-delta_microseconds;
        // Retry
        m_state.midi->GoTo(new_time);
        m_required_notes.clear();
    m_wait_time = 0;
        m_pressed_notes.clear();
        if (m_state.midi_out)
          m_state.midi_out->Reset();
        m_keyboard->ResetActiveKeys();
        TranslatedNoteSet def = m_state.midi->Notes();

        // Set retry_state
        // For each current node
        // from SetupNoteState
        m_notes.clear();
        m_notes_history.clear();
        for (TranslatedNoteSet::iterator i = def.begin(); i != def.end(); i++) {
          TranslatedNote n = *i;

          n.state = AutoPlayed;
          n.retry_state = AutoPlayed;
          if (isUserPlayableTrack(n.track_id) && isNoteInPlayableRange(n.note_id))
          {
            n.state = UserPlayable;
            n.retry_state = findNodeState(n, old, UserPlayable);
          }

          m_notes.insert(n);
        }

        filterNotesBySection();

        // To avoid checks for keys that start before and stop after new_time 
        eraseUntilTime(new_time);
      }
      else
      {
        // Handle new retry block
        m_retry_start = cur_time;
      }
    }
  }

  const PianoCommand piano = m_piano_command;
  m_piano_command = PianoNone;

  if (IsKeyPressed(KeyRestart) && m_together != Guest)
    restart();

  if (piano == PianoRestart && m_together != Guest)
    restartWithoutScore();

  const bool pause = IsKeyPressed(KeySpace) || m_pause.hit || piano == PianoPause;
  // For all, by the host. Only paused here (the app was left), it's for this one.
  if (pause && m_together == Guest && m_paused == Ensemble::IsPaused() && Ensemble::CanPause(m_state.song_path))
    Ensemble::AskPause(!m_paused);
  else if (pause)
  {
    m_paused = !m_paused;
    m_resume_left = 0;
    if (!m_paused && m_together == Solo)
      countResume();
    m_section_done = false;
    m_state.dpms_thread->pauseScreensaver(!m_any_learning_track && !m_paused);
  }

  if (IsKeyPressed(KeyHome) || (m_cursor_visible && m_home_button.Hit())) {
    SaveAttempt();

    if (m_state.midi_out)
      m_state.midi_out->Reset();

    if (m_state.midi_in)
      m_state.midi_in->Reset();

    ChangeState(new SongLibState(m_state, true));
    return;
  }

  // The first Escape only leaves the section, unless it's remembered. The button
  // leaves the song, and the section is still there when coming back.
  const bool back = (m_cursor_visible && m_back_button.hit) || piano == PianoClose;
  m_discard_score = m_discard_score || piano == PianoClose;
  if (!back && IsKeyPressed(KeyEscape) && (m_section_dragging || m_sheet_selecting || (m_state.section.active && !m_state.section.remember))) {
    if (m_section_dragging || m_sheet_selecting)
      m_section_dragging = m_sheet_selecting = m_sheet_dragging = false;
    else
      clearSection();
  }
  else if (back || IsKeyPressed(KeyEscape)) {
    SaveAttempt();

    if (m_state.midi_out)
      m_state.midi_out->Reset();

    if (m_state.midi_in)
      m_state.midi_in->Reset();

    if (m_state.from_learn)
      ChangeState(new LearnState(m_state));
    else if (m_state.from_library)
      ChangeState(new SongLibState(m_state));
    else
      leaveToTracks();
    return;
  }

  if (m_state.midi->IsSongOver()) {
    m_song_over = true;
    silenceOthers();
    if (m_together != Solo)
      tellScore(true);
    SaveAttempt();

    if (m_state.midi_out)
      m_state.midi_out->Reset();

    if (m_state.midi_in)
      m_state.midi_in->Reset();

    // The others don't follow a playlist
    if (m_together != Solo)
      m_state.queue.clear();

    // Also those that only listened see how it went
    if ((m_state.midi_in && m_any_you_play_tracks) || (m_state.stats.together && !Ensemble::Scores().empty()))
      ChangeState(new StatsState(m_state));

    else if (!m_state.queue.empty() && SongLibState::PlayNext(m_state))
      ChangeState(new PlayingState(m_state));

    else if (m_state.from_library)
      ChangeState(new SongLibState(m_state));

    else
      leaveToTracks();

    return;
  }
}

void PlayingState::Draw(Renderer &renderer) const {
  if (m_bindings_shown) {
    drawBindings(renderer);
    return;
  }

  const Tga *key_tex[2] = { GetTexture(PlayKeyRail),
                            GetTexture(PlayKeyShadow) };

  renderer.ForceTexture(0);

  // Draw a keyboard, fallen keys and background for them. Not under the
  // sheet music alone.
  const static TranslatedNoteSet NoNotes;
  if (!(m_sheet.IsShown() && m_sheet.IsOnly()))
    m_keyboard->Draw(renderer, key_tex, Layout::ScreenMarginX, m_notes_top, isSheetFull() ? NoNotes : m_notes, m_show_duration,
                     m_state.midi->GetSongPositionInMicroseconds(), m_state.track_properties,
                     m_state.midi->GetBarLines());

  drawSheet(renderer);

  string title_text = m_state.song_title;

  double alpha = m_title_alpha;
  if (m_paused) {
    alpha = 1.0;
    title_text = m_section_done ? "Section finished: Space plays it again" : "Game Paused";
  }

  // Over the falling notes, but never over the sheet music
  const int top = m_notes_top, bottom = m_keyboard->KeysTop(m_notes_top);
  if (isSheetFull()) {
    if (m_paused)
      drawMessage(renderer, title_text + ". Scroll to read, click or drag over measures, Space plays.", sheetBottom() - MessageHeight + 2);
  }
  else {
    // The notes are to be seen while their hands are changed
    if (m_hand_editing)
      alpha = 0;
    else if (m_paused) {
      // Dimmed, so the notes can still be seen under what's said
      renderer.ForceTexture(0);
      renderer.SetColor(0, 0, 0, 0xB0);
      renderer.DrawQuad(0, top, GetStateWidth(), bottom - top);
      if (m_sheet.IsShown() && !m_section_done)
        title_text += ": scroll, click or drag over the sheet music";
    }

    if (alpha > 0.001) {
      const int middle = top > 0 ? top + 26 : GetStateHeight() / 3;
      const int band = top > 0 ? 20 : 40;
      renderer.ForceTexture(0);
      renderer.SetColor(0, 0, 0, int(alpha * 160));
      renderer.DrawQuad(0, middle - band, GetStateWidth(), band * 2);
      const SDL_Color c = Renderer::ToColor(255, 255, 255, int(alpha * 0xFF));
      renderer.SetColor(White);
      int size = Layout::TitleFontSize;
      const string text = Layout::Fit(title_text, GetStateWidth() - 2*Layout::ScreenMarginX, size);
      TextWriter title(GetStateWidth()/2, middle - 15, renderer, true, size);
      title.keep_colors() << Text(text, c);

      // While we're at it, show the key legend
      // Below where your hands go, between them and the keys
      const bool hints = showsHints();
      const int keys_top = middle + band + 4 + (hints ? 32 : 0), legend_width = GetStateWidth() - 2 * Layout::ScreenMarginX;
      if (top == 0 && !hints)
        drawKeyLegend(renderer, GetStateWidth() / 2, GetStateHeight() / 2, legend_width, GetStateHeight() / 3, alpha);
      else if (bottom - keys_top > 40)
        drawKeyLegend(renderer, GetStateWidth() / 2, (keys_top + bottom) / 2, legend_width, bottom - keys_top - 8, alpha);
    }
  }

  drawControls(renderer);

  double non_zero_playback_speed = ( (m_state.song_speed == 0) ? 0.1 : (m_state.song_speed/100.0) );
  microseconds_t tot_seconds = static_cast<microseconds_t>((m_state.midi->GetSongLengthInMicroseconds() /
                                                            100000.0) / non_zero_playback_speed);
  microseconds_t cur_seconds = static_cast<microseconds_t>((m_state.midi->GetSongPositionInMicroseconds() /
                                                            100000.0) / non_zero_playback_speed);

  if (cur_seconds < 0)
    cur_seconds = 0;

  if (cur_seconds > tot_seconds)
    cur_seconds = tot_seconds;

  int completion = static_cast<int>(m_state.midi->GetSongPercentageComplete() * 100.0);

  unsigned int tot_min = static_cast<unsigned int>((tot_seconds/10) / 60);
  unsigned int tot_sec = static_cast<unsigned int>((tot_seconds/10) % 60);
  unsigned int tot_ten = static_cast<unsigned int>( tot_seconds%10);
  const string total_time = STRING(tot_min << ":" << setfill('0') << setw(2) << tot_sec << "." << tot_ten);

  unsigned int cur_min = static_cast<unsigned int>((cur_seconds/10) / 60);
  unsigned int cur_sec = static_cast<unsigned int>((cur_seconds/10) % 60);
  unsigned int cur_ten = static_cast<unsigned int>( cur_seconds%10      );
  const string current_time = STRING(cur_min << ":" << setfill('0') << setw(2) << cur_sec << "." << cur_ten);
  const string percent_complete = STRING(" (" << completion << "%)");

  // Words of the song follow the time, as far as there's room
  string time_line = STRING(current_time << " / " << total_time << percent_complete);
  const int time_x = Layout::ScreenMarginX + 50;
  for (size_t i = 0; i < m_state.midi->Tracks().size(); i++)
    time_line += " " + m_state.midi->Tracks()[i].LastText();

  const int time_space = m_zoom_out.x - 12 - time_x;
  while (time_line.size() > 1 && TextWriter::Width(time_line, Layout::TimeFontSize) > time_space)
    time_line.erase(time_line.size() - 1);

  // With the second row and the bottom line, only if they're shown
  if (!m_collapsed) {
    const int time_y = m_zoom_out.y + m_zoom_out.h / 2 - 9;
    TextWriter time_label(Layout::ScreenMarginX, time_y, renderer, false, Layout::TimeFontSize);
    time_label << Text("Time", Gray);
    TextWriter time_text(time_x, time_y, renderer, false, Layout::TimeFontSize);
    time_text << time_line;

    drawModes(renderer);
  }

  drawTogetherRole(renderer);
  drawOthers(renderer);
  drawCountIn(renderer);
  drawPlayers(renderer);

  // Above the title and the keys listed while paused
  if (m_together != Solo && m_paused && Ensemble::IsPaused() && !m_hand_editing && !isSheetFull()) {
    const int left = drawMessage(renderer, "Paused by " + Ensemble::PausedBy(), notesTop() + 40);
    // The network's button isn't on this screen: beside the words, flashing
    const ButtonState icon(left - 32, notesTop() + 40, 26, 26);
    if (SDL_GetTicks() / 600 % 2)
      Layout::DrawIconButton(renderer, icon, Layout::IconNetwork, "");
    else
      Layout::DrawLitButton(renderer, icon, Layout::IconNetwork);
  }
  else if (m_together != Solo && m_together_message_left > 0 && !isSheetFull())
    drawMessage(renderer, m_together == Host ? "Playing together: the others follow this device" :
                          "Playing together with " + Ensemble::HostName(), notesTop() + 40);

  // Below the title
  drawHints(renderer, top > 0 ? top + 50 : GetStateHeight() / 3 + 44);

  if (m_no_piano_left > 0 && !isSheetFull())
    drawMessage(renderer, "No piano connected: playing automatically", bottom - 34);

  if (m_trim_message_left > 0 && !m_hand_editing && !isSheetFull())
    drawMessage(renderer, m_trim_message, bottom - 30);

  if (m_hand_editing && !isSheetFull())
    drawMessage(renderer, m_hand_message_left > 0 ? m_hand_message
                          : "Right click or double click a note to give it to the other hand. Hands or Space ends it.",
                bottom - 30);

  // Draw a song progress bar along the top of the screen
  const int time_pb_width = static_cast<int>(m_state.midi->GetSongPercentageComplete() * (GetStateWidth() -
                                                                                          Layout::ScreenMarginX*2));
  const int pb_x = Layout::ScreenMarginX;
  const int pb_y = CalcKeyboardHeight() + 25;

  renderer.SetColor(Appearance::Map(Renderer::ToColor(0x70, 0x70, 0x70)));
  renderer.DrawQuad(pb_x, pb_y, time_pb_width, 16);

  if (m_look_ahead_you_play_note_count > 0) {

    const double note_count = 1.0 * m_look_ahead_you_play_note_count;

    const int note_miss_pb_width = static_cast<int>(m_state.stats.notes_user_could_have_played /
                                                    note_count * (GetStateWidth() - Layout::ScreenMarginX*2));

    const int note_hit_pb_width = static_cast<int>(m_state.stats.notes_user_actually_played /
                                                   note_count * (GetStateWidth() - Layout::ScreenMarginX*2));

    renderer.SetColor(0xCE,0x5C,0x00);
    renderer.DrawQuad(pb_x, pb_y - 20, note_miss_pb_width, 16);

    renderer.SetColor(0xFC,0xAF,0x3E);
    renderer.DrawQuad(pb_x, pb_y - 20, note_hit_pb_width, 16);
  }

  drawSection(renderer);

  // Clear of the buttons, whether they're shown or not
  int name_size = Layout::ButtonFontSize;
  const int name_right = GetStateWidth() - Layout::ScreenMarginX;
  const ButtonState &last_button = m_trim_button.w > 0 && m_trim_button.x > m_remember_button.x ? m_trim_button : m_remember_button;
  const int name_space = name_right - (last_button.x + last_button.w + 12) - 2*Layout::LabelPadding;
  const string name = Layout::Fit(m_state.song_title, name_space, name_size);
  const int name_x = name_right - TextWriter::Width(name, name_size) - 2*Layout::LabelPadding;
  Layout::DrawLabel(renderer, name, name_x, 16 + (Layout::ButtonFontSize - name_size) / 2, name_size);
  // An ensemble plays it, as Progress shows it
  if (m_together != Solo) {
    renderer.ForceTexture(0);
    renderer.SetColor(Renderer::ToColor(0x18, 0x18, 0x18));
    renderer.DrawQuad(name_x - 32, 16, 28, Layout::ButtonFontSize + 2*Layout::LabelPadding - 2);
    Layout::DrawSmallIcon(renderer, Layout::IconTogether, name_x - 18, 16 + (Layout::ButtonFontSize + 2*Layout::LabelPadding - 2) / 2);
  }

  // It would be over the keys that are shown
  if (!m_paused)
    drawStreak(renderer);

  if (m_cursor_visible) {
    m_home_button.Draw(renderer);
    Layout::DrawIconButton(renderer, m_back_button, Layout::IconBack, "Back");
    m_fullscreen.Draw(renderer);
  }
  drawHands(renderer);
}


void PlayingState::userPressedKey(int note_number, bool active)
{
    if (active)
    {
        if (m_should_wait_after_retry)
        {
            m_should_retry = false; // to ensure
            m_should_wait_after_retry = false;
        }
        m_pressed_notes.insert(note_number);
        m_required_notes.erase(note_number);
        m_state.dpms_thread->handleKeyPress();
    }
    else
    {
        m_pressed_notes.erase(note_number);

        // Still waiting for the rest of the chord: this note has to be held too
        if (!areAllRequiredKeysPressed() && m_chord_notes.count(note_number))
            m_required_notes.insert(note_number);
    }
}

void PlayingState::filePressedKey(int note_number, bool active, size_t track_id)
{
    if (m_state.track_properties[track_id].mode == Track::ModeLearning ||
        m_state.track_properties[track_id].mode == Track::ModeLearningSilently ||
        (m_should_wait_after_retry && isUserPlayableTrack(track_id)))
    {
        if (active && isNoteInPlayableRange(note_number))
        {
            // Don't wait for a note the user already played slightly early
            m_note_owner[note_number] = track_id;
            const bool hit_early = wasNoteHitEarly(note_number);
            if (!hit_early)
                m_required_notes.insert(note_number);

            // If it was played early and already released, let it go
            if (!hit_early || isKeyPressed(note_number))
                m_chord_notes.insert(note_number);
        }
        else if (!active && m_note_owner[note_number] == track_id)
        {
            m_required_notes.erase(note_number);
            m_chord_notes.erase(note_number);
        }
    }
}

bool PlayingState::isKeyPressed(int note_number)
{
    return (m_pressed_notes.find(note_number) != m_pressed_notes.end());
}

bool PlayingState::areAllRequiredKeysPressed()
{
    if (m_together != Solo)
      return true;
    return m_required_notes.empty();
}

// Was the note that is coming due in this update already hit by the user?
// Only looks at notes starting in this update, so that holding a key (or having
// hit an earlier note) doesn't count for a later repeat of the same pitch.
// In Learn, the song waits for each note, so it isn't about timing: a press
// that is too early for the note window still counts when it's for the very
// next note to learn. Otherwise the song would stop for that note, even with
// its key held down. Playing ahead while the song waits for another note, or
// skipping a note, is still a wrong note.
TranslatedNoteSet::iterator PlayingState::findLearnAhead(int note_number)
{
  const microseconds_t cur_time = m_state.midi->GetSongPositionInMicroseconds();
  const microseconds_t window_start = cur_time - KeyboardDisplay::NoteWindowLength / 2;

  // The next note of this pitch to learn
  TranslatedNoteSet::iterator next = m_notes.begin();
  for (; next != m_notes.end(); ++next)
    if (next->state == UserPlayable && isLearningTrack(next->track_id) &&
        next->note_id == static_cast<NoteId>(note_number) && next->start >= window_start)
      break;
  if (next == m_notes.end())
    return next;

  // No other note to learn may come before it, unhit. Those of its chord may.
  for (TranslatedNoteSet::iterator i = m_notes.begin(); i != m_notes.end() && i->start < next->start; ++i)
    if (i->state == UserPlayable && isLearningTrack(i->track_id))
      return m_notes.end();

  return next;
}

bool PlayingState::wasNoteHitEarly(int note_number) const
{
  return findHitNoteDueNow(note_number) != m_notes.end();
}

TranslatedNoteSet::const_iterator PlayingState::findHitNoteDueNow(int note_number) const
{
  const microseconds_t cur_time = m_state.midi->GetSongPositionInMicroseconds();

  for (TranslatedNoteSet::const_iterator i = m_notes.begin(); i != m_notes.end(); ++i) {
    if (i->start > cur_time)
      break;

    if (i->start > m_previous_song_position &&
        i->note_id == static_cast<NoteId>(note_number) &&
        i->state == UserHit)
      return i;
  }

  return m_notes.end();
}

int PlayingState::scaledVelocity(int velocity) const
{
  return VolumeSlider::Velocity(velocity, m_state.base_volume);
}

// Turns off automatically played notes, except those the user is holding
void PlayingState::silenceBackingNotes()
{
  for (set<pair<int, int> >::const_iterator i = m_backing_notes.begin(); i != m_backing_notes.end(); ++i) {
    ActiveNote held;
    held.channel = static_cast<unsigned char>(i->first);
    held.note_id = static_cast<NoteId>(i->second);
    held.velocity = 0;

    if (m_state.midi_out && m_active_notes.find(held) == m_active_notes.end())
      m_state.midi_out->Write(MidiEvent::Build(MidiEventSimple(0x80 | i->first, i->second, 0)));
  }

  m_backing_notes.clear();
}

bool PlayingState::isUserPlayableTrack(size_t track_id)
{
  return (m_state.track_properties[track_id].mode == Track::ModeYouPlay ||
          m_state.track_properties[track_id].mode == Track::ModeYouPlaySilently ||
          m_state.track_properties[track_id].mode == Track::ModeLearning ||
          m_state.track_properties[track_id].mode == Track::ModeLearningSilently);
}

void PlayingState::eraseUntilTime(microseconds_t time)
{
  for (TranslatedNoteSet::const_iterator i = m_notes.begin(); i != m_notes.end();) {
    TranslatedNoteSet::const_iterator j = i;
    TranslatedNote n = *i;
    i++;

    // Erase very old notes
    if (n.end < time)
      m_notes.erase(j);
    else
    // Hit still visible once
    if (n.start <= time)
    {
      n.state = UserHit;
      m_notes.erase(j);
      m_notes.insert(n);
    }
  }
}

NoteState PlayingState::findNodeState(const TranslatedNote& note, TranslatedNoteSet& notes, NoteState default_note_state)
{
  // Search by comparing start, end, note_id and track_id
  TranslatedNoteSet::iterator n = notes.find(note);
  if (n == notes.end())
      return default_note_state;

  return n->state;
}

size_t PlayingState::barAt(microseconds_t time) const
{
  size_t bar = 0;
  while (bar + 1 < m_bars.size() && m_bars[bar + 1] <= time)
    ++bar;

  return bar;
}

microseconds_t PlayingState::barStart(size_t bar) const
{
  return m_bars[bar];
}

microseconds_t PlayingState::barEnd(size_t bar) const
{
  if (bar + 1 < m_bars.size())
    return m_bars[bar + 1];

  // The position is compared with one less than this
  return m_state.midi->GetDeadAirStartOffsetMicroseconds() + m_state.midi->GetSongLengthInMicroseconds() + 1;
}

// Time to get ready before the section starts, at any speed
microseconds_t PlayingState::sectionLeadIn() const
{
  return max(500000, 20000 * m_state.song_speed);
}

// The progress bar starts with the first note
int PlayingState::timeToX(microseconds_t time) const
{
  const double length = max(1.0, static_cast<double>(m_state.midi->GetSongLengthInMicroseconds()));
  const double position = (time - m_state.midi->GetDeadAirStartOffsetMicroseconds()) / length;
  const int width = GetStateWidth() - Layout::ScreenMarginX*2;
  return Layout::ScreenMarginX + static_cast<int>(max(0.0, min(1.0, position)) * width);
}

size_t PlayingState::barAtX(int x) const
{
  const int width = max(1, GetStateWidth() - Layout::ScreenMarginX*2);
  const double position = max(0.0, min(1.0, (x - Layout::ScreenMarginX) / static_cast<double>(width)));
  return barAt(m_state.midi->GetDeadAirStartOffsetMicroseconds() +
               static_cast<microseconds_t>(position * m_state.midi->GetSongLengthInMicroseconds()));
}

bool PlayingState::isWholeSong() const {
  return m_state.section.active && m_state.section.measures == 0 && m_state.section.first == 0 &&
         !m_bars.empty() && m_state.section.last == m_bars.size() - 1;
}

string PlayingState::sectionText(size_t first, size_t last) const
{
  if (first == 0 && !m_bars.empty() && last == m_bars.size() - 1)
    return "Whole song";
  // Numbered like the lines between the falling notes
  if (first == last)
    return STRING("Bar " << first + 1);

  return STRING("Bars " << first + 1 << " to " << last + 1);
}

void PlayingState::filterNotesBySection()
{
  if (!m_state.section.active)
    return;

  const microseconds_t start = sectionStart();
  const microseconds_t end = sectionEnd();
  for (TranslatedNoteSet::iterator i = m_notes.begin(); i != m_notes.end();) {
    if (i->start < start || i->start >= end)
      i = m_notes.erase(i);
    else
      ++i;
  }
}

// Instruments may be chosen in a part of the song that is skipped, and
// another song may have left others: each channel has its own again
void PlayingState::sendProgramsUntil(microseconds_t time)
{
  if (!m_state.midi_out)
    return;

  Synths::SendPrograms(*m_state.midi_out, *m_state.midi, time, [this](size_t t) {
    return t < m_state.track_properties.size() && m_state.track_properties[t].mode != Track::ModeNotPlayed;
  });
  sendPianoVoice();
}

void PlayingState::pianoVoice(int program) {
  if (program < 0 || program > 127)
    return;
  m_piano_program = program;
  sendPianoVoice();
  if (m_state.midi_out) {
    m_trim_message = "Your notes: " + InstrumentNames[program] + ", as the piano chose";
    m_trim_message_left = 3000000;
  }
}

void PlayingState::sendPianoVoice() {
  if (!m_state.midi_out || m_piano_program < 0)
    return;
  for (int c : TrackStore::PianoChannels(*m_state.midi, m_state.track_properties))
    m_state.midi_out->Write(MidiEvent::Build(MidiEventSimple(static_cast<unsigned char>(0xC0 | c),
                                                             static_cast<unsigned char>(m_piano_program), 0)));
}

bool PlayingState::soundsWrongKeys() const {
  if (!m_state.midi_out || !m_state.midi_in || Synths::MakesSound(m_state.midi_in->GetDeviceDescription().name))
    return false;
  for (const Track::Properties &t : m_state.track_properties)
    if (t.mode == Track::ModeYouPlay || t.mode == Track::ModeLearning)
      return true;
  return false;
}

void PlayingState::goToSectionStart()
{
  const microseconds_t start = sectionStart();

  // In an ensemble a bar is counted instead, for all to come in together
  m_count_section = m_together == Host;
  m_state.midi->GoTo(m_count_section ? start : start - sectionLeadIn());
  if (m_state.midi_out)
    m_state.midi_out->Reset();
  sendProgramsUntil(m_state.midi->GetSongPositionInMicroseconds());

  m_required_notes.clear();
  m_chord_notes.clear();
  m_backing_notes.clear();
  m_wait_time = 0;
  m_keyboard->ResetActiveKeys();
  m_streak.NewPass();

  m_notes = m_state.midi->Notes();
  m_notes_history.clear();
  filterNotesBySection();
  SetupNoteState();

  m_should_retry = false;
  m_should_wait_after_retry = false;
  m_retry_start = start;
}

void PlayingState::playFromBar(size_t bar)
{
  if (m_state.section.active && (bar < m_state.section.first || bar > m_state.section.last))
    clearSection();

  const microseconds_t time = barStart(bar) - sectionLeadIn();
  m_state.midi->GoTo(time);
  if (m_state.midi_out)
    m_state.midi_out->Reset();
  sendProgramsUntil(m_state.midi->GetSongPositionInMicroseconds());

  m_required_notes.clear();
  m_chord_notes.clear();
  m_backing_notes.clear();
  m_wait_time = 0;
  m_keyboard->ResetActiveKeys();

  // What was skipped isn't missed
  m_notes = m_state.midi->Notes();
  m_notes_history.clear();
  filterNotesBySection();
  SetupNoteState();
  eraseUntilTime(time);

  m_should_retry = false;
  m_should_wait_after_retry = false;
  m_retry_start = time;
  m_streak.Reset();
  m_streak.NewPass();

  m_paused = false;
  m_resume_left = 0;
  m_section_done = false;
  m_state.dpms_thread->pauseScreensaver(!m_any_learning_track);
}

// Not for a click, until it's held for a while or moved
bool PlayingState::dragShown() const
{
  return m_section_dragging && (m_drag_moved || m_press_time >= LongPress / 3);
}

void PlayingState::selectSection(size_t first, size_t last)
{
  m_state.section.active = true;
  m_state.section.measures = 0;
  m_state.section.first = min(first, last);
  m_state.section.last = max(first, last);
  m_section_done = false;
  saveSection();
  goToSectionStart();
}

// The song goes on from where it is
// Exactly these measures, wherever the bars are
void PlayingState::selectMeasures(size_t first, size_t last)
{
  if (first > last)
    swap(first, last);

  const microseconds_t start = max<microseconds_t>(0, m_sheet.Start(first)), end = measureEnd(last);
  if (end <= start)
    return;

  selectSection(barAt(start), barAt(end - 1));
  m_state.section.measures = static_cast<int>(last - first) + 1;
  m_state.section.start = start;
  m_state.section.end = end;
  saveSection();
  goToSectionStart();
  m_sheet.Stay(m_state.midi->GetSongPositionInMicroseconds());
}

microseconds_t PlayingState::measureEnd(size_t measure) const
{
  return measure + 1 < m_sheet.Measures() ? m_sheet.Start(measure + 1) : barEnd(m_bars.size() - 1);
}

microseconds_t PlayingState::sectionStart() const
{
  return m_state.section.measures > 0 ? m_state.section.start : barStart(m_state.section.first);
}

microseconds_t PlayingState::sectionEnd() const
{
  return m_state.section.measures > 0 ? m_state.section.end : barEnd(m_state.section.last);
}

void PlayingState::clearSection()
{
  if (!m_state.section.active)
    return;

  m_state.section.active = false;
  m_section_done = false;

  const microseconds_t position = m_state.midi->GetSongPositionInMicroseconds();
  const TranslatedNoteSet old = m_notes;
  m_notes = m_state.midi->Notes();
  m_notes_history.clear();
  SetupNoteState();
  eraseUntilTime(position);

  // Notes that can still be hit, like those the song is waiting for
  for (TranslatedNoteSet::const_iterator i = old.begin(); i != old.end(); ++i) {
    if (i->state == UserPlayable && i->start + KeyboardDisplay::NoteWindowLength / 2 > position) {
      m_notes.erase(*i);
      m_notes.insert(*i);
    }
  }

  m_should_retry = false;
  m_should_wait_after_retry = false;
  m_retry_start = position;
}

// Plays, stopping at both ends of the section on the way
void PlayingState::advance(microseconds_t delta_microseconds)
{
  if (m_state.section.active) {
    const microseconds_t edges[] = { sectionStart() - 1, sectionEnd() - 1 };

    for (microseconds_t edge : edges) {
      const microseconds_t to_edge = edge - m_state.midi->GetSongPositionInMicroseconds();
      if (to_edge <= 0 || delta_microseconds <= to_edge)
        continue;

      m_chord_notes.clear();
      Play(to_edge);
      delta_microseconds -= to_edge;

      // The last notes have to be pressed first
      if (!areAllRequiredKeysPressed())
        return;
    }
  }

  // The chord that was waited for is complete: only the notes coming due now
  // make up the next one. A key of an earlier chord, still sounding in the
  // song, can then be released without the song waiting for it again.
  m_chord_notes.clear();
  Play(delta_microseconds);
}

// Also used when the remembered section changes
void PlayingState::saveSection()
{
  if (m_state.section.active && m_state.section.remember)
    SectionStore::Save(m_song_id, m_state.section);
}

// Stays as it was if that can't be stored
void PlayingState::setRemember(bool remember)
{
  if (remember ? SectionStore::Save(m_song_id, m_state.section) : SectionStore::Forget(m_song_id))
    m_state.section.remember = remember;
}

string PlayingState::s_trim_message;
const static microseconds_t TrimMessageTime = 5000000;

void PlayingState::updateTrim()
{
  const Section &section = m_state.section;
  m_trim_button = ButtonState();
  m_trim_button.hit = false;
  m_trim_message_left = max<microseconds_t>(0, m_trim_message_left - static_cast<microseconds_t>(GetDeltaMicroseconds()));
  if (!s_trim_message.empty()) {
    m_trim_message = s_trim_message;
    m_trim_message_left = TrimMessageTime;
    s_trim_message.clear();
  }

  // Asked once, as it reads the file
  if (m_trimmable < 0)
    m_trimmable = SongTrim::Why(m_state.song_path).empty() ? 1 : 0;
  if (m_trimmable != 1)
    return;

  // A question about another section, or one that wasn't answered, is gone
  if (m_trim_sure && (!section.active || section.first != m_trim_first || section.last != m_trim_last || m_trim_message_left == 0)) {
    m_trim_sure = false;
    m_trim_message_left = 0;
  }

  // After Remember, or Undo where Repeat is, while paused
  const bool undo = !section.active && m_paused && SongTrim::HasBackup(m_state.song_path);
  if (section.active)
    m_trim_button = ButtonState(m_remember_button.x + m_remember_button.w + 6, 8, 64, 34);
  else if (undo)
    m_trim_button = ButtonState(m_repeat_button.x, 8, 100, 34);
  else
    return;
  if (!m_cursor_visible)
    return;
  m_trim_button.Update(Mouse());
  if (!m_trim_button.hit)
    return;

  if (undo) {
    const string why = SongTrim::Restore(m_state.song_path);
    if (why.empty())
      readTrimmed("The whole song is back, as it was before it was trimmed.");
    else {
      m_trim_message = why;
      m_trim_message_left = TrimMessageTime;
    }
    return;
  }

  if (!m_trim_sure) {
    m_trim_sure = true;
    m_trim_first = section.first;
    m_trim_last = section.last;
    m_trim_message = "Keep only " + (section.measures > 0 ? string("this section") : sectionText(section.first, section.last)) +
                     " of the song? Click Sure? to cut the rest. Undo trim, while paused, brings it back.";
    m_trim_message_left = TrimMessageTime;
    return;
  }

  m_trim_sure = false;
  const string why = SongTrim::Trim(m_state.song_path, *m_state.midi, sectionStart(), sectionEnd());
  if (why.empty())
    readTrimmed("Trimmed. Pause for Undo trim, to have the whole song back.");
  else {
    m_trim_message = why;
    m_trim_message_left = TrimMessageTime;
  }
}

// Its file changed, and so did its bars: it starts again from the beginning
void PlayingState::readTrimmed(const string &done)
{
  Midi *again = 0;
  try {
    again = new Midi(Midi::ReadFromFile(m_state.song_path));
  }
  catch (...) {
    m_trim_message = "The song couldn't be read again.";
    m_trim_message_left = TrimMessageTime;
    return;
  }

  // Its bars are others now
  if (m_state.section.remember)
    SectionStore::Forget(m_song_id);
  const long long profile = m_state.section.profile;
  m_state.section = Section();
  m_state.section.profile = profile;

  delete m_state.midi;
  m_state.midi = again;
  m_trim_reloaded = true;
  s_trim_message = done;
  ChangeState(new PlayingState(m_state));
}

void PlayingState::updateSection()
{
  Section &section = m_state.section;
  const MouseInfo &mouse = Mouse();

  m_section_bar = ButtonState(Layout::ScreenMarginX, CalcKeyboardHeight() + 22,
                              GetStateWidth() - Layout::ScreenMarginX*2, 22);
  // After the one of the sheet music, if there is one, and Hands while it's there
  const int left = handsLeft() + (!handsShown() ? 0 : m_hand_editing && HandEdit::HasBackup(m_state.song_path) ? 162 : 76);
  m_repeat_button = ButtonState(left, 8, 80, 34);
  m_clear_button = ButtonState(left + 86, 8, 100, 34);
  m_remember_button = ButtonState(left + 192, 8, 120, 34);

  if (m_cursor_visible) {
    m_section_bar.Update(mouse);

    if (m_section_bar.hovering && mouse.newPress.left) {
      m_section_dragging = true;
      m_drag_from = m_drag_to = barAtX(mouse.x);
      m_drag_moved = false;
      m_press_time = 0;
    }

    if (m_section_bar.hovering && mouse.newPress.right) {
      m_section_dragging = false;
      clearSection();
    }

    if (section.active) {
      m_repeat_button.Update(mouse);
      m_clear_button.Update(mouse);
    }

    // Can be unchecked even if the whole song is being played
    if (section.active || section.remember) {
      m_remember_button.Update(mouse);
      if (m_remember_button.hit)
        setRemember(!section.remember);
    }
  }

  if ((section.active || section.remember) && IsKeyPressed(KeyRemember))
    setRemember(!section.remember);

  updateTrim();
  if (m_trim_button.hit)
    return;

  const microseconds_t delta = static_cast<microseconds_t>(GetDeltaMicroseconds());
  if (m_since_click >= 0)
    m_since_click += delta;

  // A drag may wander off the bar
  if (m_section_dragging) {
    m_drag_to = barAtX(mouse.x);
    m_drag_moved = m_drag_moved || m_drag_to != m_drag_from;
    m_press_time += delta;

    if (!m_drag_moved && m_press_time >= LongPress) {
      // Held on one bar
      m_section_dragging = false;
      m_since_click = -1;
      selectSection(m_drag_from, m_drag_from);
    }
    else if (!mouse.held.left) {
      m_section_dragging = false;
      if (m_drag_moved)
        selectSection(m_drag_from, m_drag_to);
      else if (m_since_click >= 0 && m_since_click < DoubleClick && m_clicked_bar == m_drag_from) {
        m_since_click = -1;
        selectSection(m_drag_from, m_drag_from);
      }
      else {
        m_clicked_bar = m_drag_from;
        m_since_click = 0;
        playFromBar(m_drag_from);
      }
    }
  }

  // What leads to the section, or follows it, counts as its first or last bar
  size_t bar = barAt(m_state.midi->GetSongPositionInMicroseconds());
  if (section.active)
    bar = max(section.first, min(section.last, bar));

  if (IsKeyPressed(KeySectionStart))
    selectSection(bar, section.active ? max(bar, section.last) : m_bars.size() - 1);
  else if (IsKeyPressed(KeySectionEnd))
    selectSection(section.active ? min(bar, section.first) : 0, bar);
  else if (IsKeyPressed(KeySectionClear) || (section.active && m_clear_button.hit))
    clearSection();
  else if (section.active && IsKeyPressed(KeyEnter)) {
    m_paused = false;
    m_resume_left = 0;
    m_section_done = false;
    goToSectionStart();
  }

  // The whole song as a section, repeated, as one that's dragged over the
  // bars is. With a section, its repeat.
  if (IsKeyPressed(KeyRepeatSong) && m_together == Solo && !m_bars.empty()) {
    if (!section.active) {
      section.repeat = true;
      selectSection(0, m_bars.size() - 1);
    }
    else {
      section.repeat = !section.repeat;
      saveSection();
    }
    m_trim_message = isWholeSong() ? (section.repeat ? "The whole song is repeated" : "The whole song is played once") :
                     section.repeat ? "The section is repeated" : "The section is played once";
    m_trim_message_left = 3000000;
  }

  if (section.active && (IsKeyPressed(KeySectionRepeat) || m_repeat_button.hit)) {
    section.repeat = !section.repeat;
    saveSection();
  }

  // Wait until the last notes can't be hit any more
  if (section.active && m_state.midi->GetSongPositionInMicroseconds() >=
                        sectionEnd() + KeyboardDisplay::NoteWindowLength / 2) {
    goToSectionStart();

    if (!section.repeat) {
      m_paused = true;
      m_section_done = true;
      m_state.dpms_thread->pauseScreensaver(false);
    }
  }
}

vector<PlayingState::ModeLabel> PlayingState::modeLabels() const
{
  // Of a hand's tracks, or the others, what the user plays comes first
  const static Track::Mode Order[] = { Track::ModeLearning, Track::ModeLearningSilently, Track::ModeYouPlay,
                                       Track::ModeYouPlaySilently, Track::ModePlayedAutomatically, Track::ModePlayedButHidden };
  vector<ModeLabel> labels;

  // Shown nowhere else, so it goes where it's never cut off
  if (dragShown())
    labels.push_back({ sectionText(min(m_drag_from, m_drag_to), max(m_drag_from, m_drag_to)), false, Track::FlatGray });
  else if (m_state.section.active)
    labels.push_back({ (m_state.section.measures > 0 ? STRING(m_state.section.measures << (m_state.section.measures == 1 ? " measure" : " measures")) :
                        sectionText(m_state.section.first, m_state.section.last)) +
                       (m_state.section.repeat ? ", repeated" : ", once"), false, Track::FlatGray });

  // Together: who plays it says more than how it's set here
  set<size_t> named;
  const size_t track_count = m_state.track_properties.size();
  for (TrackHand hand : { HandLeft, HandRight, HandUnknown }) {
    for (size_t i = 0; m_together != Solo && i < track_count; ++i) {
      const MidiTrack &track = m_state.midi->Tracks()[i];
      if (!track.hasNotes() || track.Hand() != hand)
        continue;
      const vector<Ensemble::Player> players = Ensemble::PlayersOf(i, track_count);
      if (players.empty())
        continue;
      string names;
      for (size_t p = 0; p < players.size(); ++p)
        names += (p == 0 ? "" : p + 1 == players.size() ? " and " : ", ") + players[p].name;
      labels.push_back({ (hand == HandLeft ? "Left: " : hand == HandRight ? "Right: " : "Track: ") + names, true,
                         m_state.track_properties[i].color });
      named.insert(i);
    }
  }

  // Left before right, as the hands are on the keyboard, then the other tracks
  for (TrackHand hand : { HandLeft, HandRight, HandUnknown }) {
    for (Track::Mode mode : Order) {
      const bool user = TrackStore::IsPlayedByUser(mode);

      // Retry only does something for the user's tracks
      for (int retry = user ? 1 : 0; retry >= 0; --retry) {
        int count = 0;
        Track::TrackColor color = Track::FlatGray;
        for (size_t i = 0; i < m_state.track_properties.size(); ++i) {
          const Track::Properties &p = m_state.track_properties[i];
          const MidiTrack &track = m_state.midi->Tracks()[i];
          if (named.count(i) || p.mode != mode || !track.hasNotes() || track.Hand() != hand || (user && p.is_retry_on != (retry == 1)))
            continue;

          if (count++ == 0)
            color = p.color;
        }
        if (count == 0)
          continue;

        string who = (hand == HandLeft) ? "Left" : (hand == HandRight) ? "Right" : count > 1 ? "tracks" : "Track";
        if (count > 1)
          who = STRING(count << " " << who);

        // Hidden tracks have no notes to recognize by their color
        labels.push_back({ STRING(who << ": " << Track::ModeName(mode) << (retry ? " + Retry" : "")),
                           mode != Track::ModePlayedButHidden, color });
      }
    }
  }

  return labels;
}

// How the song is being played, in the bottom line
void PlayingState::drawModes(Renderer &renderer) const
{
  const static int SquareWidth = 16, Gap = 18;
  const vector<ModeLabel> labels = modeLabels();
  Layout::DrawTextButton(renderer, m_bindings_button, "? Keys");
  const int left = m_bindings_button.x + m_bindings_button.w + 12;

  const bool has_buttons = !ownTracks().empty();
  if (has_buttons) {
    const char *HowNames[] = { "Learn", "You Play", "Auto" }, *WhoNames[] = { "Left", "Right", "L+R" };
    const How now = how();
    const Who hands = who();
    for (int i = 0; i < HowCount; ++i)
      Layout::DrawTextButton(renderer, m_how_buttons[i], HowNames[i], i == now,
                             i == HowAuto || (canPlay() && !(i == HowLearn && m_together != Solo)));
    for (int i = 0; i < WhoCount; ++i)
      Layout::DrawTextButton(renderer, m_who_buttons[i], WhoNames[i], hasHands() && now != HowAuto && i == hands, hasHands() && canPlay());
  }

  const int right = has_buttons ? m_how_buttons[0].x - 12 : GetStateWidth() - Layout::ScreenMarginX;
  const auto width = [](const ModeLabel &l, int size) {
    return (l.has_color ? SquareWidth : 0) + TextWriter::Width(l.text, size);
  };

  int size = Layout::TimeFontSize;
  for (; size > 10; --size) {
    int end = left - Gap;
    for (const ModeLabel &l : labels)
      end += Gap + width(l, size);
    if (end <= right)
      break;
  }

  int x = left;
  const int y = GetStateHeight() - 21;
  for (size_t i = 0; i < labels.size(); ++i) {
    const ModeLabel &l = labels[i];
    const int w = width(l, size);

    // The last ones matter least. Leaves room to show that there are more.
    const int needed = (i + 1 < labels.size()) ? w + Gap + TextWriter::Width("...", size) : w;
    if (x + needed > right) {
      TextWriter more(x, y, renderer, false, size);
      more << "...";
      break;
    }

    int text_x = x;
    if (l.has_color) {
      renderer.ForceTexture(0);
      renderer.SetColor(Track::ColorNoteWhite[l.color]);
      renderer.DrawQuad(x, y + 3, 11, 11);
      renderer.SetColor(White);
      text_x += SquareWidth;
    }
    TextWriter writer(text_x, y, renderer, false, size);
    writer << l.text;
    x += w + Gap;
  }
  renderer.SetColor(White);
}

// Including one that's being chosen
bool PlayingState::shownSection(microseconds_t &from, microseconds_t &to) const
{
  // The host's
  if (m_together == Guest) {
    int64_t start = 0, end = 0;
    const bool shown = Ensemble::Section(start, end);
    from = start;
    to = end;
    return shown;
  }
  if (dragShown()) {
    from = barStart(min(m_drag_from, m_drag_to));
    to = barEnd(max(m_drag_from, m_drag_to));
    return true;
  }
  if (m_sheet_selecting) {
    from = m_sheet.Start(min(m_sheet_clicked, m_sheet_selected));
    to = measureEnd(max(m_sheet_clicked, m_sheet_selected));
    return true;
  }
  if (!m_state.section.active)
    return false;

  from = sectionStart();
  to = sectionEnd();
  return true;
}

void PlayingState::drawSection(Renderer &renderer) const
{
  const Section &section = m_state.section;
  const ButtonState &b = m_section_bar;
  const int y = CalcKeyboardHeight() + 25;

  renderer.ForceTexture(0);

  // The whole length, brighter when there's a cursor to drag on it
  renderer.SetColor(0x80, 0x80, 0x80, (m_cursor_visible && b.hovering) ? 0x60 : 0x30);
  renderer.DrawQuad(b.x, y, b.w, 16);

  microseconds_t from, to;
  if (shownSection(from, to)) {
    const int left = timeToX(from);
    const int width = max(3, timeToX(to) - left);

    renderer.SetColor(114, 159, 207, 0x70);
    renderer.DrawQuad(left, y, width, 16);
    renderer.SetColor(114, 159, 207);
    renderer.DrawQuad(left, y - 2, width, 2);
    renderer.DrawQuad(left, y + 16, width, 2);
  }

  drawMeasures(renderer);

  if (m_cursor_visible && section.active) {
    Layout::DrawTextButton(renderer, m_repeat_button, "Repeat", section.repeat);
    Layout::DrawTextButton(renderer, m_clear_button, "Whole song");
  }

  if (m_cursor_visible && (section.active || section.remember)) {
    const ButtonState &r = m_remember_button;
    Layout::DrawButtonBox(renderer, r);

    // Checkbox
    const SDL_Color light = Appearance::Map(Renderer::ToColor(0xD8, 0xD8, 0xD8));
    const int x = r.x + 12, box_y = r.y + r.h / 2 - 8;
    renderer.SetColor(light);
    renderer.DrawQuad(x, box_y, 16, 16);
    renderer.SetColor(Appearance::Map(Renderer::ToColor(0x38, 0x38, 0x38)));
    renderer.DrawQuad(x + 2, box_y + 2, 12, 12);
    if (section.remember) {
      renderer.SetColor(light);
      renderer.DrawQuad(x + 4, box_y + 4, 8, 8);
    }
    renderer.SetColor(White);

    TextWriter remember(x + 26, r.y + r.h / 2 - 9, renderer, false, 14);
    remember << "Remember";
  }

  if (m_cursor_visible && m_trim_button.w > 0)
    Layout::DrawTextButton(renderer, m_trim_button, !section.active ? "Undo trim" : m_trim_sure ? "Sure?" : "Trim", m_trim_sure);

  renderer.SetColor(White);
}

// Bar numbers along the progress bar, as many as there's room for
void PlayingState::drawMeasures(Renderer &renderer) const
{
  const static int LabelSize = 10;
  const static int MinLabelSpace = 44;
  const static int MinTickSpace = 6;

  const int right = Layout::ScreenMarginX + GetStateWidth() - Layout::ScreenMarginX*2;
  const int y = CalcKeyboardHeight() + 25;
  const double bar_width = (GetStateWidth() - Layout::ScreenMarginX*2) / static_cast<double>(max<size_t>(1, m_bars.size()));

  // 1, 2, 5, 10, 20, 50...
  const static int Factors[] = { 1, 2, 5 };
  const size_t limit = max<size_t>(1, m_bars.size());
  size_t step = 1;
  for (size_t i = 0, power = 1; step * bar_width < MinLabelSpace && step < limit;) {
    if (++i == 3) {
      i = 0;
      power *= 10;
    }
    step = Factors[i] * power;
  }

  const bool ticks = (bar_width >= MinTickSpace);
  int free_from = Layout::ScreenMarginX;

  for (size_t i = 0; i < m_bars.size(); ++i) {
    const size_t number = i + 1;
    const bool labeled = (i == 0 || number % step == 0);
    if (!labeled && !ticks)
      continue;

    const int x = timeToX(m_bars[i]);
    renderer.ForceTexture(0);
    renderer.SetColor(Appearance::Map(Renderer::ToColor(0xB0, 0xB0, 0xB0)));
    renderer.DrawQuad(x, labeled ? y : y + 12, 1, labeled ? 16 : 4);

    const string text = STRING(number);
    const int width = TextWriter::Width(text, LabelSize);
    if (labeled && x >= free_from && x + 3 + width <= right) {
      TextWriter label(x + 3, y + 1, renderer, false, LabelSize);
      label << text;
      free_from = x + 3 + width + 4;
    }
  }

  renderer.SetColor(White);
}
