// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "FreePlayState.h"
#include "Synths.h"
#include "Ensemble.h"
#include "PlayingState.h"
#include "Session.h"
#include "SongInstrument.h"
#include "InstrumentIcon.h"
#include "UserSettings.h"
#include "Appearance.h"
#include "MyMusic.h"
#include "ProfilePanel.h"
#include "ProfileSettings.h"
#include "Renderer.h"
#include "SheetMusic.h"
#include "SongLibState.h"
#include "StringUtil.h"
#include "Textures.h"
#include "Devices.h"
#include "TrackSelectionState.h"
#include "libmidi/MidiUtil.h"

#include <algorithm>
#include <ctime>
#include <limits>
#include <glib.h>

using namespace std;

const static int PanelHeight = 148;
const static int TapeBarHeight = 18;
const static size_t MaxUndo = 20;
const static size_t MaxNameLength = 50;

const static char *SplitFile = "freeplay.ini";
const static char *SplitGroup = "split";
const static char *SoundGroup = "sound";
const static int SplitHandleHeight = 20;

// A note played this early belongs to the start of the recording
const static microseconds_t EarlyWindow = 150000;

const static microseconds_t EndWindow = 500000;
const static microseconds_t DoubleClickTime = 400000;

Tape FreePlayState::s_tape;
vector<Tape> FreePlayState::s_undo;
bool FreePlayState::s_saved = true;
string FreePlayState::s_saved_path;

FreePlayState::~FreePlayState() {
  delete m_keyboard;
}

bool FreePlayState::HasSheet() const { return !IsRecording() && SheetMusic::Available(); }

bool FreePlayState::CanMakeSheet() const { return !s_tape.Notes().empty() && !SheetMusic::IsBusy(); }

int FreePlayState::KeyboardHeight() const {
  return GetStateHeight() - PanelHeight;
}

void FreePlayState::Init() {
  Devices::UseLastDevices(m_state);

  if (!m_state.midi_in) {
    const MidiCommDescriptionList devices = MidiCommIn::GetDeviceList();
    for (size_t i = 0; i < devices.size() && !m_state.midi_in; ++i) {
      if (devices[i].name != "Linthesia Keyboard")
        continue;

      m_state.midi_in = new MidiCommIn(devices[i].id);
      m_fallback_input = true;
    }
  }

  if (m_state.midi_out)
    m_state.midi_out->Reset();
  if (m_state.midi_in)
    m_state.midi_in->Reset();

  // Songs may have left other instruments
  LoadSplit();
  LoadSound();
  SendPrograms();

  // What the others played while this wasn't open is gone
  Ensemble::Press press;
  while (Ensemble::TakePress(press)) { }

  if (!m_state.midi_out)
    m_message = "No sound output: choose one in Sound";
  else if (Devices::IsSilent(m_state.midi_out->GetDeviceDescription().name))
    m_message = "Midi Through makes no sound: choose an output in Sound";
  else if (!m_state.midi_in)
    m_message = "Click or touch the keys to play";
  else if (m_fallback_input)
    m_message = "Playing on the computer's keyboard, or the keys below";

  m_metronome.Load();
  m_metronome.Start(m_state.midi_out);
  m_state.dpms_thread->pauseScreensaver(true);
  UpdateShownNotes();
  Resize();
}

void FreePlayState::Finish() {
  m_state.dpms_thread->pauseScreensaver(false);
}

void FreePlayState::Resize() {
  delete m_keyboard;
  m_shown_keyboard = ShownKeyboard();
  m_shown_octaves = (m_shown_keyboard.GetMinPlayableNote() - m_state.keyboard.GetMinPlayableNote()) / 12;
  m_keyboard = new KeyboardDisplay(m_shown_keyboard, GetStateWidth() - Layout::ScreenMarginX*2, KeyboardHeight());
  // Keys held stay lit
  for (const auto &held : m_held)
    m_keyboard->SetKeyActive(MidiEvent::NoteName(held.second), true, Track::TangoSkyBlue);
  PlaceControls();
}

// A smaller one than the piano's 88 keys moves with the octave it's played in
Keyboard FreePlayState::ShownKeyboard() const {
  return m_state.keyboard.Shifted(m_note_offset / 12);
}

void FreePlayState::PlaceControls() {
  const static int Gap = 6, Height = 32;

  m_fullscreen.Place(Layout::ScreenMarginX + 46, 12);
  m_back = ButtonState(Layout::ScreenMarginX + 100, 8, 70, 34);
  m_split_button = ButtonState(GetStateWidth() - Layout::ScreenMarginX - 196, 8, 90, 34);
  m_sheet = ButtonState(m_split_button.x - 112, 8, 106, 34);
  m_network.Place((HasSheet() ? m_sheet.x : m_split_button.x) - 6 - FullscreenButton::Width, 12, GetStateWidth());
  m_bar = ButtonState(Layout::ScreenMarginX, KeyboardHeight() + 28, GetStateWidth() - Layout::ScreenMarginX*2, TapeBarHeight);

  int x = Layout::ScreenMarginX, y = m_bar.y + TapeBarHeight + 8;
  const auto place = [&](ButtonState &b, int width, int gap) {
    b = ButtonState(x, y, width, Height);
    x += width + gap;
  };

  place(m_record, 90, Gap);
  place(m_play, 80, Gap);
  place(m_rewind, 90, 18);
  place(m_erase, 110, Gap);
  place(m_clear, 100, Gap);
  place(m_undo, 80, 18);
  place(m_save, 100, Gap);

  x = Layout::ScreenMarginX;
  y += Height + 10;
  place(m_click, 110, Gap);
  place(m_slower, 28, 0);
  place(m_bpm_box, 84, 0);
  place(m_faster, 28, Gap);
  place(m_beats, 72, 18);

  // In the right corner, and left of the volume what it sounds as. Narrower
  // if the beats of a bar would be under it.
  x = GetStateWidth() - Layout::ScreenMarginX - 150;
  m_volume.Place(x - 18 - VolumeSlider::Width, y + 6);
  // Where there's no room, in the header after Back
  const int sound_right = x - 18 - VolumeSlider::Width - 14;
  const int beats_right = m_beats.x + m_beats.w + 12 + 6*18 + 8;
  const int sound_width = min(200, sound_right - beats_right);
  m_sound = sound_width >= 110 ? ButtonState(sound_right - sound_width, y, sound_width, Height)
                               : ButtonState(m_back.x + m_back.w + 6, 8, 90, 34);
  place(m_speed_down, 28, 0);
  place(m_speed_box, 94, 0);
  place(m_speed_up, 28, 0);
}

void FreePlayState::LoadSplit() {
  GKeyFile *file = g_key_file_new();
  if (ProfileSettings::ReadOwn(file, SplitFile) && g_key_file_has_group(file, SplitGroup)) {
    m_split_on = g_key_file_get_boolean(file, SplitGroup, "on", nullptr);

    const int note = g_key_file_get_integer(file, SplitGroup, "note", nullptr);
    if (note > 0 && note < 128)
      m_split = m_new_split = note;
  }
  g_key_file_free(file);
}

void FreePlayState::SaveSplit() {
  GKeyFile *file = g_key_file_new();
  if (ProfileSettings::ReadOwn(file, SplitFile)) {
    g_key_file_set_boolean(file, SplitGroup, "on", m_split_on);
    g_key_file_set_integer(file, SplitGroup, "note", m_new_split);
    ProfileSettings::WriteOwn(file, SplitFile);
  }
  g_key_file_free(file);
}

void FreePlayState::LoadSound() {
  // Unless others were chosen: the voice the piano chose, or the piano
  const int panel = m_state.midi_in ? Synths::PanelVoice(m_state.midi_in->GetDeviceDescription().name) : -1;
  m_programs[0] = m_programs[1] = max(0, panel);
  m_linked = true;

  GKeyFile *file = g_key_file_new();
  if (ProfileSettings::ReadOwn(file, SplitFile) && g_key_file_has_group(file, SoundGroup)) {
    const auto program = [&](const char *key) {
      const int p = g_key_file_get_integer(file, SoundGroup, key, nullptr);
      return p >= 0 && p < 128 ? p : 0;
    };
    m_programs[0] = program("right");
    m_programs[1] = program("left");
    m_linked = g_key_file_get_boolean(file, SoundGroup, "linked", nullptr);
    if (m_linked)
      m_programs[1] = m_programs[0];
  }
  g_key_file_free(file);
}

void FreePlayState::SaveSound() {
  GKeyFile *file = g_key_file_new();
  if (ProfileSettings::ReadOwn(file, SplitFile)) {
    g_key_file_set_integer(file, SoundGroup, "right", m_programs[0]);
    g_key_file_set_integer(file, SoundGroup, "left", m_programs[1]);
    g_key_file_set_boolean(file, SoundGroup, "linked", m_linked);
    ProfileSettings::WriteOwn(file, SplitFile);
  }
  g_key_file_free(file);
}

// To the output, each hand on its channel, and to the piano's panel if it
// can show it, so that its keys sound the same
void FreePlayState::SendPrograms() {
  Write(0xC0 | Channel(false), Program(false), 0);
  Write(0xC0 | Channel(true), Program(true), 0);
  if (m_state.midi_in)
    Synths::SetPanelVoice(m_state.midi_in->GetDeviceDescription().name, Program(false));
}

// As the keys show it: left, then right
string FreePlayState::SoundName() const {
  if (Program(true) == Program(false))
    return InstrumentNames[Program(false)];
  return InstrumentNames[Program(true)] + " / " + InstrumentNames[Program(false)];
}

void FreePlayState::UpdateSplit() {
  const int top = m_keyboard->KeysTop(0);
  const int x = m_keyboard->KeyLeft(Layout::ScreenMarginX, m_split);
  m_split_handle = ButtonState(x - 20, top - SplitHandleHeight, 40, SplitHandleHeight);
  m_split_handle.Update(Mouse());
  m_split_button.Update(Mouse());

  // Started or ended by a key, or by itself
  if (m_split_dragging && m_split_recording != IsRecording()) {
    m_split_dragging = false;
    SaveSplit();
  }

  if (m_split_button.hit && !m_split_dragging) {
    m_split_on = !m_split_on;
    SendPrograms();

    // What was saved has other hands
    s_saved = s_tape.Notes().empty();
    UpdateShownNotes();
    SaveSplit();
  }

  if (m_split_on && m_split_handle.hovering && Mouse().newPress.left) {
    m_split_dragging = true;
    m_split_moved = m_split_remembered = false;
    m_split_recording = IsRecording();
    m_split_drag_x = Mouse().x;
    m_split_from = HasSelection() ? m_selection_start : 0;
    m_split_to = HasSelection() ? m_selection_end : Tape::Forever;
  }

  if (!m_split_dragging)
    return;

  // A click changes nothing
  m_split_moved |= (abs(Mouse().x - m_split_drag_x) > 4);
  if (m_split_moved) {
    const int note = m_keyboard->NoteAt(Layout::ScreenMarginX, 0, Mouse().x, top);
    if (note > 0 && note != m_split)
      MoveSplit(note);
  }

  if (!Mouse().held.left) {
    m_split_dragging = false;
    SaveSplit();
  }
}

// To where it is on the tape. Once moved in a recording, it stays there.
void FreePlayState::FollowSplit() {
  if (m_split_dragging || (IsRecording() && !m_recorded_splits.empty()))
    return;
  m_split = s_tape.SplitAt(IsRecording() ? RecordTime() : m_position, m_new_split);
}

void FreePlayState::MoveSplit(int note) {
  m_split = note;

  // From now on
  if (IsRecording()) {
    m_recorded_splits[RecordTime()] = note;
    if (s_tape.Empty() && m_recorded.empty())
      m_new_split = note;
    return;
  }

  if (m_split_to == Tape::Forever)
    m_new_split = note;
  if (s_tape.Empty())
    return;

  // Where it can be seen
  if (m_position < m_split_from || m_position >= m_split_to)
    Seek(m_split_from);

  // All of the drag is undone at once
  if (!m_split_remembered)
    Remember();
  m_split_remembered = true;

  s_tape.SetSplit(m_split_from, m_split_to, note);
  s_saved = s_tape.Notes().empty();
  UpdateShownNotes();
}

// By a semitone, as far as the keyboard goes
void FreePlayState::NudgeSplit(int step) {
  const int x = Layout::ScreenMarginX;
  const int edge = m_keyboard->KeyLeft(x, m_split);
  const bool fits = step < 0 ? m_split > 1 && edge > m_keyboard->KeyLeft(x, 0) :
                    m_keyboard->KeyLeft(x, m_split + 1) < m_keyboard->KeyLeft(x, 128);
  if (!m_split_on || m_split_dragging || !fits)
    return;

  m_split_from = HasSelection() ? m_selection_start : 0;
  m_split_to = HasSelection() ? m_selection_end : Tape::Forever;

  // Many in a row are undone at once
  const bool same = (m_nudged && m_nudge_from == m_split_from && m_nudge_to == m_split_to);
  m_split_remembered = same;
  const bool on_tape = (!IsRecording() && !s_tape.Empty());
  MoveSplit(m_split + step);

  if (on_tape) {
    m_nudged = true;
    m_nudge_from = m_split_from;
    m_nudge_to = m_split_to;
    m_message = HasSelection() ? "Moved the split of the selected part" : "Moved the split of the whole tape";
  }
  SaveSplit();
}

// A right click on a falling note, or a double click or tap, gives it to the other hand
void FreePlayState::UpdateHands() {
  const bool left = Mouse().newPress.left, right = Mouse().newPress.right;
  if (!left && !right)
    return;

  // Only the click right before can be the first of two
  const TranslatedNote first = m_clicked;
  const bool in_time = (m_since_click < DoubleClickTime);
  m_since_click = DoubleClickTime;

  m_back.Update(Mouse());
  if (IsRecording() || m_split_dragging || m_back.hovering || m_split_button.hovering || m_sound.hovering ||
      (HasSheet() && m_sheet.hovering) ||
      m_home_button.Hovering() || m_fullscreen.Hovering())
    return;

  const TranslatedNote *note = m_keyboard->FallingNoteAt(Layout::ScreenMarginX, 0, m_shown, m_show_duration,
                                                         m_position, Mouse().x, Mouse().y);
  if (!note)
    return;

  // It may have moved meanwhile, but has to be the same
  if (!right && !(in_time && first.start == note->start && first.end == note->end && first.note_id == note->note_id)) {
    m_clicked = *note;
    m_since_click = 0;
    return;
  }

  if (!m_split_on) {
    m_message = "Turn on Split to change hands";
    return;
  }

  Remember();
  s_tape.SwapHand(note->start, note->end, note->note_id);
  m_message = "Moved " + MidiEvent::NoteName(note->note_id) + " to the " + (note->track_id == 1 ? "right hand" : "left hand");

  // Also the note itself
  UpdateShownNotes();
}

microseconds_t FreePlayState::TimeAt(int x) const {
  const double part = max(0.0, min(1.0, (x - m_bar.x) / static_cast<double>(max(1, m_bar.w))));
  return static_cast<microseconds_t>(part * s_tape.Length());
}

int FreePlayState::XAt(microseconds_t time) const {
  const double length = max<double>(1.0, s_tape.Length());
  return m_bar.x + static_cast<int>(max(0.0, min(1.0, time / length)) * m_bar.w);
}

void FreePlayState::Write(int status, int note, int velocity) {
  if (m_state.midi_out)
    m_state.midi_out->Write(MidiEvent::Build(MidiEventSimple(status, note, velocity)));
}

// What the tape plays, but not the keys being held
void FreePlayState::Silence() {
  for (const auto &s : m_sounding) {
    const int channel = m_sounding_channel.count(s.first) ? m_sounding_channel[s.first] : 0;
    const auto key = m_key_channel.find(s.first);
    if (key != m_key_channel.end() && key->second == channel)
      continue;

    Write(0x80 | channel, s.first, 0);
    if (key == m_key_channel.end())
      m_keyboard->SetKeyActive(MidiEvent::NoteName(s.first), false, Track::FlatGray);
  }
  m_sounding.clear();
  m_sounding_channel.clear();
}

void FreePlayState::NotePressed(int note, int velocity) {
  // As the hand it's in sounds, until it's released
  const bool left = IsLeftKey(note);
  const int channel = Channel(left);
  const auto before = m_key_channel.find(note);
  if (before != m_key_channel.end() && before->second != channel)
    Write(0x80 | before->second, note, 0);
  m_key_channel[note] = channel;
  Write(0x90 | channel, note, VolumeSlider::Velocity(velocity, m_state.base_volume));
  Ensemble::Played(note, velocity, channel, false, Ensemble::Now(), Program(left));
  m_keyboard->SetKeyActive(MidiEvent::NoteName(note), true, Track::TangoSkyBlue);
  m_state.dpms_thread->handleKeyPress();

  if (m_mode == Armed)
    m_mode = Recording;

  const bool early = (m_mode == CountIn && m_position >= m_count_end - EarlyWindow);
  if (m_mode != Recording && !early)
    return;

  NoteReleased(note);
  const microseconds_t start = max(m_position, m_count_end);
  m_open[note] = m_recorded.size();
  m_recorded.push_back({ start, start, note, velocity, note < m_split });
}

// Only ends the recorded note
void FreePlayState::NoteReleased(int note) {
  const auto open = m_open.find(note);
  if (open == m_open.end())
    return;

  TapeNote &n = m_recorded[open->second];
  n.end = max(m_position, n.start + 20000);
  m_open.erase(open);
}

void FreePlayState::Listen() {
  if (!m_state.midi_in)
    return;

  while (m_state.midi_in->KeepReading()) {
    MidiEvent ev = m_state.midi_in->Read();
    if (m_state.midi_in->ShouldReconnect()) {
      m_state.midi_in->Reconnect();
      if (m_state.midi_out)
        m_state.midi_out->Reconnect();
      continue;
    }

    // Another voice chosen on the piano: the right hand's, heard on the
    // output too, and the left's while they're linked
    if (ev.Type() == MidiEventType_ProgramChange || ev.Type() == MidiEventType_Controller) {
      if (Synths::Heard(m_state.midi_in->GetDeviceDescription().name, ev)) {
        m_programs[0] = ev.ProgramNumber() & 0x7F;
        if (m_linked)
          m_programs[1] = m_programs[0];
        SaveSound();
        SendPrograms();
      }
      continue;
    }

    if (ev.Type() != MidiEventType_NoteOn && ev.Type() != MidiEventType_NoteOff)
      continue;

    const bool down = ev.Type() == MidiEventType_NoteOn && ev.NoteVelocity() > 0;
    if (PianoCommand(ev.NoteNumber(), down))
      continue;

    const KeyId key(Piano, ev.NoteNumber());
    if (down)
      HoldKey(key, ev.NoteNumber() + m_note_offset, ev.NoteVelocity());
    else
      ReleaseKey(key);
  }
}

bool FreePlayState::CanSwitchClick() const {
  return !IsRecording() && !FollowsHost();
}

// The lowest key, held a moment by itself, and the 4th white key above it:
// the metronome. Struck together they're a chord, and stay one.
bool FreePlayState::PianoCommand(int note, bool down) {
  const int lowest = PlayingState::LowestKey(m_state);
  if (note == lowest) {
    m_lowest_since = down ? g_get_monotonic_time() : 0;
    return false;
  }
  if (!down)
    return m_command_keys.erase(note) > 0;
  if (!m_lowest_since || g_get_monotonic_time() - m_lowest_since < CommandHold ||
      PlayingState::WhiteAbove(lowest, note, 4) != 4 || !CanSwitchClick())
    return false;
  // With other keys held too, it's playing
  for (const auto &held : m_held)
    if (held.first.first == Piano && held.first.second != lowest)
      return false;
  m_command_keys.insert(note);
  m_piano_click = true;
  return true;
}

void FreePlayState::HoldKey(const KeyId &id, int note, int velocity) {
  if (note < 0 || note >= 128)
    return;

  m_held[id] = note;
  NotePressed(note, velocity);
  LaunchEffect(note, false);
}

void FreePlayState::LaunchEffect(int note, bool held) {
  // Not for one beyond the keys drawn
  int middle = 0, width = 0;
  if (!m_keyboard->NoteColumn(Layout::ScreenMarginX, note, middle, width))
    return;
  const Track::TrackColor color = !m_split_on ? Track::TangoSkyBlue :
                                  IsLeftKey(note) ? Track::TangoOrange : Track::TangoChameleon;
  const int top = m_keyboard->KeysTop(0);
  if (held)
    m_effects.Rise(Appearance::GetHitEffect(), middle, top, width, Track::ColorNoteWhite[color]);
  else
    m_effects.Launch(Appearance::GetHitEffect(), middle, top, width, Track::ColorNoteWhite[color]);
}

void FreePlayState::AdvanceEffects(microseconds_t delta) {
  m_effects.Advance(delta);
  m_since_mote += delta;
  if (m_since_mote < 90000)
    return;
  m_since_mote = 0;

  // One for each note held, however it's held
  set<int> notes;
  for (const auto &held : m_held)
    notes.insert(held.second);
  for (int note : notes)
    LaunchEffect(note, true);
}

void FreePlayState::ReleaseKey(const KeyId &id) {
  // The octave may have been changed since it was pressed
  const auto held = m_held.find(id);
  if (held == m_held.end())
    return;

  const int note = held->second;
  m_held.erase(held);

  // The same note can be held in two ways
  for (const auto &h : m_held)
    if (h.second == note)
      return;

  SoundOff(note);
  m_keyboard->SetKeyActive(MidiEvent::NoteName(note), false, Track::FlatGray);
  NoteReleased(note);
}

void FreePlayState::SoundOff(int note) {
  const auto key = m_key_channel.find(note);
  const int channel = key == m_key_channel.end() ? 0 : key->second;
  if (key != m_key_channel.end())
    m_key_channel.erase(key);
  Write(0x80 | channel, note, 0);
  Ensemble::Played(note, 0, channel, false, Ensemble::Now(), Program(channel == Channel(true)));
}

// Sliding over the keys plays them one by one
void FreePlayState::UpdatePointers() {
  const static int PointerVelocity = 90;

  map<KeyId, pair<int, int> > down;
  if (Mouse().held.left && !IsMouseTouch())
    down[KeyId(Pointer, 0)] = make_pair(Mouse().x, Mouse().y);
  for (const auto &t : Touches())
    down[KeyId(Finger, t.first)] = t.second;

  for (auto i = m_pointers.begin(); i != m_pointers.end();) {
    if (down.count(*i)) {
      ++i;
      continue;
    }
    ReleaseKey(*i);
    m_on_keys.erase(*i);
    i = m_pointers.erase(i);
  }

  for (const auto &d : down) {
    const int note = m_keyboard->NoteAt(Layout::ScreenMarginX, 0, d.second.first, d.second.second);

    // What was pressed before coming here doesn't count
    if (m_pointers.insert(d.first).second && note >= 0 && !m_first_update)
      m_on_keys.insert(d.first);
    if (!m_on_keys.count(d.first))
      continue;

    const auto held = m_held.find(d.first);
    if (held != m_held.end() && held->second == note)
      continue;

    ReleaseKey(d.first);
    HoldKey(d.first, note, PointerVelocity);
  }
}

void FreePlayState::PlayTape(microseconds_t from, microseconds_t to) {
  for (auto i = m_sounding.begin(); i != m_sounding.end();) {
    if (i->second > to) {
      ++i;
      continue;
    }
    Write(0x80 | m_sounding_channel[i->first], i->first, 0);
    m_sounding_channel.erase(i->first);
    m_keyboard->SetKeyActive(MidiEvent::NoteName(i->first), false, Track::FlatGray);
    i = m_sounding.erase(i);
  }

  for (const TapeNote &n : s_tape.Notes()) {
    if (n.start >= to)
      break;
    if (n.start < from)
      continue;

    const int channel = Channel(IsLeft(n));
    if (m_sounding.count(n.note) && m_sounding_channel[n.note] != channel)
      Write(0x80 | m_sounding_channel[n.note], n.note, 0);
    Write(0x90 | channel, n.note, VolumeSlider::Velocity(n.velocity, m_state.base_volume));
    m_keyboard->SetKeyActive(MidiEvent::NoteName(n.note), true, HandColor(n));
    m_sounding[n.note] = n.end;
    m_sounding_channel[n.note] = channel;
  }
}

void FreePlayState::Advance(microseconds_t delta) {
  const microseconds_t from = m_position;
  m_since_end += delta;
  m_since_click += delta;

  switch (m_mode) {
  case Stopped:
  case Armed:
    m_metronome_time += delta;
    break;

  case Paused:
    break;

  case Playing: {
    m_position = min(from + delta * m_speed / 100, m_play_end);
    PlayTape(from, m_position);
    if (m_position >= m_play_end)
      Stop();
    break;
  }

  case CountIn:
  case Recording:
    m_position += delta;

    if (m_mode == CountIn && m_position >= m_count_end)
      m_mode = Recording;
    break;
  }
}

void FreePlayState::Play() {
  Stop();
  if (s_tape.Empty())
    return;

  // Only the selected part, if there is one. It may have been erased.
  const microseconds_t end = min(m_selection_end, s_tape.Length());
  if (end > m_selection_start) {
    if (m_position < m_selection_start || m_position >= end)
      m_position = m_selection_start;
  }
  else if (m_position >= s_tape.Length())
    m_position = 0;

  UpdatePlayEnd();
  m_message = "";
  m_mode = Playing;
}

void FreePlayState::UpdatePlayEnd() {
  const microseconds_t end = min(m_selection_end, s_tape.Length());
  const bool in_part = (m_position >= m_selection_start && m_position < end);
  m_play_end = in_part ? end : s_tape.Length();
}

void FreePlayState::Record() {
  Stop();
  // Only the selected part, if there is one
  if (HasSelection())
    m_position = m_selection_start;

  m_message = "";
  m_recorded.clear();
  m_recorded_splits.clear();
  m_open.clear();
  m_record_start = m_count_end = m_position;
  m_record_end = HasSelection() ? m_selection_end : 0;

  if (m_metronome.on) {
    m_position -= m_metronome.BarLength() + 1;
    m_mode = CountIn;
  }
  else
    m_mode = Armed;
}

void FreePlayState::Stop() {
  const Mode mode = m_mode;
  const bool resuming = IsResuming();
  m_mode = Stopped;
  m_metronome_time = -1;
  Silence();

  // The paused recording is still there
  if (resuming)
    m_position = m_count_end;

  if (mode != Recording && mode != Paused && !resuming) {
    if (mode == CountIn)
      m_position = m_record_start;
    m_open.clear();
    m_recorded.clear();
    return;
  }

  const microseconds_t end = m_record_end > 0 ? min(m_position, m_record_end) : m_position;

  // Keys still held
  for (const auto &open : m_open)
    m_recorded[open.second].end = m_position;
  m_open.clear();

  // Past the selected part
  vector<TapeNote> notes;
  for (TapeNote n : m_recorded) {
    if (n.start >= end)
      continue;
    n.end = max(n.start + 1, min(n.end, end));
    notes.push_back(n);
  }
  m_recorded.clear();

  // Nothing is replaced by not playing at all
  if (notes.empty()) {
    m_position = m_record_start;
    m_message = "Nothing was played";
    return;
  }

  Remember();
  if (!s_tape.HasSplit())
    s_tape.MoveSplit(0, Tape::Forever, m_new_split);
  for (auto i = m_recorded_splits.begin(); i != m_recorded_splits.end() && i->first < end; ++i) {
    const auto next = std::next(i);
    s_tape.MoveSplit(i->first, next == m_recorded_splits.end() ? end : min(end, next->first), i->second);
  }
  s_tape.SetBpm(m_metronome.on ? m_metronome.bpm : 0);
  s_tape.Overwrite(m_record_start, end, notes);
  m_position = end;
  UpdateShownNotes();
}

// A recording pauses, and playing stops
void FreePlayState::Interrupt() {
  if (m_mode == Recording)
    PauseRecording();
  else if (m_mode != Stopped && m_mode != Paused)
    Stop();
  Silence();
}

void FreePlayState::PauseRecording() {
  // Held keys end here, or at the start if they were early
  m_position = max(m_position, m_count_end);
  while (!m_open.empty())
    NoteReleased(m_open.begin()->first);
  m_mode = Paused;
}

// At the same place. The metronome counts a bar before it.
void FreePlayState::ResumeRecording() {
  m_count_end = m_position;
  if (m_metronome.on) {
    m_position -= m_metronome.BarLength();
    m_mode = CountIn;
  }
  else
    m_mode = Recording;
}

void FreePlayState::Seek(microseconds_t position) {
  Silence();
  m_position = max<microseconds_t>(0, min(position, s_tape.Length()));
  UpdatePlayEnd();
}

void FreePlayState::Remember() {
  m_nudged = false;
  s_undo.push_back(s_tape);
  if (s_undo.size() > MaxUndo)
    s_undo.erase(s_undo.begin());
  s_saved = false;
}

void FreePlayState::Undo() {
  Stop();
  m_nudged = false;
  if (s_undo.empty())
    return;

  s_tape = s_undo.back();
  s_undo.pop_back();
  s_saved = s_tape.Notes().empty();
  m_selection_start = m_selection_end = 0;
  m_message = "Undone";
  Seek(m_position);
  UpdateShownNotes();
}

void FreePlayState::Erase() {
  Stop();

  if (HasSelection()) {
    Remember();
    s_tape.EraseBetween(m_selection_start, m_selection_end);
    m_message = "Erased the selected part";
  }
  else if (m_position < s_tape.Length()) {
    Remember();
    s_tape.EraseFrom(m_position);
    m_message = "Erased the rest";
  }

  Seek(m_position);
  UpdateShownNotes();
}

void FreePlayState::Clear() {
  Stop();
  if (!s_tape.Empty()) {
    Remember();
    s_tape = Tape();
    m_message = "Cleared";
  }

  m_selection_start = m_selection_end = 0;
  Seek(0);
  UpdateShownNotes();
}

static string RecordingsFolder() {
  const string music = MyMusic::Path();
  const string folder = music + "/Recordings";
  return (music.empty() || g_mkdir_with_parents(folder.c_str(), 0755) != 0) ? "" : folder;
}

static bool Exists(const string &path) {
  return g_file_test(path.c_str(), G_FILE_TEST_EXISTS);
}

void FreePlayState::Save() {
  Stop();
  if (s_tape.Notes().empty())
    return;

  const string folder = RecordingsFolder();
  if (folder.empty()) {
    m_message = "The music folder can't be used";
    return;
  }

  char date[32];
  const time_t now = time(0);
  strftime(date, sizeof(date), "%Y-%m-%d %H.%M.%S", localtime(&now));

  // Another one may have the same second
  string name = STRING("Recording " << date);
  for (int i = 2; i <= 9 && Exists(folder + "/" + name + ".mid"); ++i)
    name = STRING("Recording " << date << " (" << i << ")");

  // Fingers that are still on the keys
  for (const KeyId &key : m_on_keys)
    ReleaseKey(key);
  m_on_keys.clear();

  m_naming = true;
  m_name_error = "";
  TextInput::Begin(name, MaxNameLength, true);
}

void FreePlayState::CloseNaming() {
  if (m_naming)
    TextInput::End();
  m_naming = false;
}

void FreePlayState::SaveNamed() {
  string name = TextInput::Text();
  while (!name.empty() && name[name.size() - 1] == ' ')
    name.erase(name.size() - 1);
  name.erase(0, name.find_first_not_of(' '));
  if (name.size() > 4 && MyMusic::IsMidiName(name))
    name.erase(name.find_last_of('.'));

  if (name.empty()) {
    m_name_error = "It needs a name.";
    return;
  }

  // Files that begin with a dot are hidden
  if (name[0] == '.' || name.find('/') != string::npos) {
    m_name_error = "It can't begin with a dot, or have a slash in it.";
    return;
  }

  const string folder = RecordingsFolder();
  const string path = folder + "/" + name + ".mid";
  if (!folder.empty() && Exists(path)) {
    m_name_error = "There's already a recording with that name.";
    return;
  }

  if (folder.empty() || !s_tape.Save(path, m_metronome.bpm, m_metronome.beats, m_split_on, Program(false), Program(true))) {
    m_name_error = "It couldn't be saved.";
    return;
  }

  s_saved = true;
  s_saved_path = path;
  m_message = "Saved in My Music, Recordings";
  CloseNaming();
}

void FreePlayState::UpdateNaming() {
  const int x = GetStateWidth() / 2, y = GetStateHeight() / 2;
  m_name_ok = ButtonState(x - 120, y + 30, 110, 32);
  m_name_cancel = ButtonState(x + 10, y + 30, 110, 32);
  m_name_ok.Update(Mouse());
  m_name_cancel.Update(Mouse());

  if (m_name_cancel.hit || IsKeyPressed(KeyEscape))
    CloseNaming();
  else if (m_name_ok.hit || IsKeyPressed(KeyEnter))
    SaveNamed();
}

// What is on the tape, saved or not
void FreePlayState::MakeSheetMusic() {
  string title;
  if (s_saved && !s_saved_path.empty()) {
    title = s_saved_path.substr(s_saved_path.find_last_of('/') + 1);
    title.erase(title.find_last_of('.'));
  }
  else
    title = "Free Play";
  m_message = SheetMusic::Make(Notation::FromTape(s_tape, m_metronome.beats, m_split_on, title));
}

// The saved recording, like a song chosen in the library
void FreePlayState::Practice() {
  if (!Exists(s_saved_path)) {
    s_saved = false;
    m_message = "The recording isn't there any more";
    return;
  }

  Midi *midi = SongLibState::ReadSong(s_saved_path);
  if (!midi)
    return;

  CleanUp();
  m_left = true;
  SongLibState::UseSong(m_state, midi, s_saved_path);
  ChangeState(new TrackSelectionState(m_state));
}

void FreePlayState::Renamed(const string &from, const string &to) {
  if (s_saved_path == from || s_saved_path.compare(0, from.size() + 1, from + "/") == 0)
    s_saved_path = to + s_saved_path.substr(from.size());
}

void FreePlayState::UpdateShownNotes() {
  m_shown.clear();
  for (const TapeNote &n : s_tape.Notes()) {
    TranslatedNote t;
    t.start = n.start;
    t.end = n.end;
    t.note_id = n.note;
    t.track_id = IsLeft(n) ? 1 : 0;
    t.channel = 0;
    t.velocity = n.velocity;
    t.state = t.retry_state = AutoPlayed;
    m_shown.insert(t);
  }

  m_bar_lines.clear();
  for (microseconds_t t = 0; t <= s_tape.Length() && !s_tape.Empty(); t += m_metronome.BarLength())
    m_bar_lines.push_back(t);
}

void FreePlayState::Leave(bool home) {
  CleanUp();
  ChangeState(new SongLibState(m_state, home));
}

void FreePlayState::CleanUp() {
  CloseNaming();
  Stop();
  m_metronome.Stop();
  SilenceOthers();

  // The others stay where they are
  if (m_hosting)
    Ensemble::SetJam(Ensemble::Jam());
  m_hosting = false;
  if (Together()) {
    Ensemble::Left(true);
    Ensemble::ClearPart();
  }

  // Held keys too
  if (m_state.midi_out)
    m_state.midi_out->Reset();
  if (m_state.midi_in)
    m_state.midi_in->Reset();

  if (m_fallback_input) {
    delete m_state.midi_in;
    m_state.midi_in = 0;
  }
}

void FreePlayState::UpdateTapeBar() {
  const MouseInfo &mouse = Mouse();
  m_bar.Update(mouse);

  if (IsRecording() || s_tape.Empty()) {
    m_dragging = false;
    return;
  }

  if (m_bar.hovering && mouse.newPress.left) {
    m_dragging = true;
    m_drag_moved = false;
    m_drag_x = mouse.x;
  }

  if (m_bar.hovering && mouse.newPress.right) {
    m_selection_start = m_selection_end = 0;
    UpdatePlayEnd();
  }

  if (!m_dragging)
    return;

  // A click is never completely still
  m_drag_moved |= (abs(mouse.x - m_drag_x) > 4);
  if (m_drag_moved) {
    m_selection_start = TimeAt(min(mouse.x, m_drag_x));
    m_selection_end = TimeAt(max(mouse.x, m_drag_x));
  }

  if (!mouse.held.left) {
    m_dragging = false;
    Seek(m_drag_moved ? m_selection_start : TimeAt(mouse.x));
  }
}

void FreePlayState::UpdateButtons() {
  const MouseInfo &mouse = Mouse();
  ButtonState *buttons[] = { &m_back, &m_record, &m_play, &m_rewind, &m_undo, &m_erase, &m_clear, &m_save,
                             &m_click, &m_slower, &m_faster, &m_beats, &m_speed_down, &m_speed_up };
  for (ButtonState *b : buttons)
    b->Update(mouse);

  if (m_record.hit || IsKeyPressed(KeyEnter))
    IsRecording() ? Stop() : Record();

  // Space may have been meant to pause what just ended by itself
  else if (m_play.hit || (IsKeyPressed(KeySpace) && m_since_end > EndWindow)) {
    if (m_mode == Recording || IsResuming())
      PauseRecording();
    else if (m_mode == Paused)
      ResumeRecording();
    else if (m_mode == Stopped)
      Play();
    else
      Stop();
  }

  m_sheet.Update(mouse);
  if (m_sheet.hit && HasSheet() && CanMakeSheet())
    MakeSheetMusic();

  if (m_rewind.hit) {
    Stop();
    Seek(HasSelection() && m_position > m_selection_start ? m_selection_start : 0);
  }

  if (m_erase.hit) Erase();
  if (m_clear.hit) Clear();
  if (m_undo.hit) Undo();
  if (m_save.hit && CanPractice()) Practice();
  else if (m_save.hit && !s_saved) Save();

  if (!IsRecording() && (IsKeyPressed(KeyForward) || IsKeyPressed(KeyBackward)))
    Seek(m_position + (IsKeyPressed(KeyForward) ? 5000000 : -5000000));

  // The beat stays the same during a recording, which is counted by it.
  // Together, it's the host's.
  const bool by_piano = m_piano_click;
  m_piano_click = false;
  if (CanSwitchClick()) {
    const int bpm = m_metronome.bpm, beats = m_metronome.beats;
    const bool on = m_metronome.on;

    if (m_click.hit || IsKeyPressed(KeyClick) || by_piano) m_metronome.on = !on;
    if (m_slower.hit || IsKeyPressed(KeyLeft)) m_metronome.ChangeBpm(-5);
    if (m_faster.hit || IsKeyPressed(KeyRight)) m_metronome.ChangeBpm(5);
    if (m_beats.hit) m_metronome.NextBeats();

    if (bpm != m_metronome.bpm || beats != m_metronome.beats || on != m_metronome.on) {
      m_metronome_time = -1;
      m_metronome.Save();
      UpdateShownNotes();
    }
  }

  if (m_speed_down.hit) m_speed = max(10, m_speed - 10);
  if (m_speed_up.hit) m_speed = min(200, m_speed + 10);

  if (IsKeyPressed(KeyUp)) m_show_duration = max<microseconds_t>(250000, m_show_duration - 250000);
  if (IsKeyPressed(KeyDown)) m_show_duration = min<microseconds_t>(10000000, m_show_duration + 250000);
  if (IsKeyPressed(KeyGreater)) m_note_offset = min(48, m_note_offset + 12);
  if (IsKeyPressed(KeyLess)) m_note_offset = max(-48, m_note_offset - 12);

  if (IsKeyPressed(KeySectionStart)) NudgeSplit(-1);
  if (IsKeyPressed(KeySectionEnd)) NudgeSplit(1);

  if (IsKeyPressed(KeyVolumeUp)) VolumeSlider::Change(m_state.base_volume, 1);
  if (IsKeyPressed(KeyVolumeDown)) VolumeSlider::Change(m_state.base_volume, -1);
}

void FreePlayState::Update() {
  PlaceControls();

  // What was pressed before belongs to the time before
  // Its own clock, which also counts the time the window wasn't shown.
  const auto now = chrono::steady_clock::now();
  const microseconds_t delta = m_first_update ? 0 : chrono::duration_cast<chrono::microseconds>(now - m_last_update).count();
  if (!m_first_update)
    Advance(delta);
  m_last_update = now;
  FollowSplit();
  AdvanceEffects(delta);
  Listen();
  if (!m_naming && !m_sound_open && !m_network.IsOpen())
    UpdatePointers();
  m_first_update = false;

  UpdateTogether();
  if (m_left)
    return;
  TakeOthers();
  // Those that were let go fade a moment later
  for (auto i = m_other_keys.begin(); i != m_other_keys.end();) {
    if (!i->second.held)
      i->second.left -= delta;
    i = !i->second.held && i->second.left <= 0 ? m_other_keys.erase(i) : next(i);
  }

  // Played an octave higher or lower, the smaller keyboard follows
  if ((ShownKeyboard().GetMinPlayableNote() - m_state.keyboard.GetMinPlayableNote()) / 12 != m_shown_octaves)
    Resize();

  if (m_mode == Recording && m_record_end > 0 && m_position >= m_record_end) {
    Stop();
    m_since_end = 0;
  }

  SheetMusic::TakeMessage(m_message);
  m_fullscreen.Update(Mouse());
  m_home_button.Update(Mouse());
  m_volume.Update(Mouse(), m_state.base_volume);
  // The library imports what's dropped
  if (MyMusic::HasDrops()) {
    Leave(false);
    return;
  }

  // Nothing else reacts meanwhile
  if (m_naming) {
    UpdateNaming();
    SyncMetronome();
    return;
  }

  if (m_sound_open) {
    UpdateSound();
    SyncMetronome();
    return;
  }

  // Open, it takes every click: one outside closes it
  m_tooltip = "";
  const bool network_was_open = m_network.IsOpen();
  if (IsKeyPressed(KeyNetwork))
    m_network.Shortcut();
  m_network.Update(Mouse(), IsKeyPressed(KeyEnter));
  m_tooltip = m_network.Tooltip();
  if (network_was_open || m_network.IsOpen()) {
    if (IsKeyPressed(KeyEscape))
      m_network.Close();
    SyncMetronome();
    return;
  }

  m_sound.Update(Mouse());
  if (m_sound.hovering)
    m_tooltip = "The instruments of the hands, and the size of the keyboard";
  if (m_sound.hit) {
    m_sound_open = true;
    m_sound_pressed_outside = false;
    m_sound_hand = m_linked ? 0 : 1;
    MidiCommOut::UpdateDeviceList();
    m_outputs = Devices::OutputList();
    PlaceSound();
    SyncMetronome();
    return;
  }

  UpdateSplit();
  UpdateHands();
  UpdateTapeBar();
  UpdateButtons();

  // Opened another screen
  if (m_left)
    return;

  // What was opened by it can't have been meant to be closed
  if (m_naming) {
    SyncMetronome();
    return;
  }

  if (m_back.hit) {
    Leave(false);
    return;
  }

  if (IsKeyPressed(KeyHome) || m_home_button.Hit()) {
    Leave(true);
    return;
  }

  // One step at a time
  if (IsKeyPressed(KeyEscape)) {
    if (m_mode != Stopped)
      Stop();
    else if (HasSelection())
      m_selection_start = m_selection_end = 0;
    else {
      Leave(false);
      return;
    }
  }

  SyncMetronome();
}

bool FreePlayState::Together() const { return Ensemble::Hosting() || Ensemble::Following(); }

bool FreePlayState::FollowsHost() const { return Ensemble::Following() && Ensemble::HostJam().on; }

// Each update: who plays what, the host's song and metronome
void FreePlayState::UpdateTogether() {
  // Opened Free Play already
  Ensemble::TakeJam();

  // The host went on to a song: so does this one
  string shared;
  if (Ensemble::TakeSong(shared)) {
    CleanUp();
    m_left = true;
    if (SongLibState::OpenSong(m_state, shared))
      ChangeState(new TrackSelectionState(m_state));
    else
      ChangeState(new SongLibState(m_state, false));
    return;
  }

  if (Together())
    Ensemble::SetPart({}, 0, SoundName(), true, true);

  // The host tells where its bar starts, and how long it is
  if (Ensemble::Hosting()) {
    const bool own = (m_mode == Stopped || m_mode == Armed);
    if (own || m_mode == CountIn || m_mode == Recording || (m_mode == Playing && m_speed == 100))
      // Where it is by now, as it's told to the metronome
      m_jam_at = Ensemble::Now() - (own ? max<microseconds_t>(0, m_metronome_time) : m_position) - Elapsed();
    Ensemble::Jam jam;
    jam.on = true;
    jam.metronome = m_metronome.on;
    jam.bpm = m_metronome.bpm;
    jam.beats = m_metronome.beats;
    jam.at = m_jam_at;
    Ensemble::SetJam(jam);
    m_hosting = true;
  }
  else
    m_hosting = false;

  // Those that joined keep it. Their own comes back when it's over.
  const bool follows = FollowsHost();
  if (!follows) {
    if (m_followed && !IsRecording()) {
      m_metronome.on = m_own_on;
      m_metronome.bpm = m_own_bpm;
      m_metronome.beats = m_own_beats;
      m_metronome_time = -1;
      m_followed = false;
      UpdateShownNotes();
    }
    return;
  }

  const Ensemble::Jam jam = Ensemble::HostJam();
  if (!IsRecording() && (!m_followed || jam.metronome != m_metronome.on || jam.bpm != m_metronome.bpm ||
                         jam.beats != m_metronome.beats)) {
    if (!m_followed) {
      m_own_on = m_metronome.on;
      m_own_bpm = m_metronome.bpm;
      m_own_beats = m_metronome.beats;
    }
    m_metronome.on = jam.metronome;
    m_metronome.bpm = jam.bpm;
    m_metronome.beats = jam.beats;
    m_followed = true;
    UpdateShownNotes();
  }
  if (m_mode == Stopped || m_mode == Armed) {
    const microseconds_t bar = max<microseconds_t>(1, m_metronome.BarLength());
    microseconds_t time = Ensemble::Now() - jam.at;
    if (time < 0)
      time = time % bar + bar;
    m_metronome_time = time;
  }
}

// What the others play in Free Play: lit above the keys, heard from the
// output, as it's chosen (Network)
void FreePlayState::PlayOther(const Ensemble::Press &press) {
  const static microseconds_t Shown = 200000;
  const OtherId key(press.player, press.note);
  const auto sounding = m_other_sounding.find(key);
  if (sounding != m_other_sounding.end()) {
    Write(0x80 | sounding->second, press.note, 0);
    m_other_sounding.erase(sounding);
  }
  if (Ensemble::Hears() && press.velocity > 0) {
    const int channel = OtherChannel(press.player, press.program);
    Write(0x90 | channel, press.note, VolumeSlider::Velocity(press.velocity, m_state.base_volume));
    m_other_sounding[key] = channel;
  }

  const auto known = m_other_keys.find(key);
  if (press.velocity == 0) {
    if (known != m_other_keys.end()) {
      known->second.held = false;
      known->second.left = Shown;
    }
    return;
  }
  if (!Ensemble::Sees())
    return;
  OtherKey other;
  other.color = press.color;
  m_other_keys[key] = other;
}

void FreePlayState::TakeOthers() {
  const bool sees = Ensemble::Sees();
  Ensemble::Press press;
  while (Ensemble::TakePress(press)) {
    // Those of a song aren't for here
    if (press.program >= 0)
      m_late.push_back(press);
  }

  // At once, or a bar after they were played. More than two bars ahead
  // isn't a time of this session.
  const int64_t now = Ensemble::Now(), bar = m_metronome.BarLength();
  const bool late = Ensemble::BarLate();
  for (auto i = m_late.begin(); i != m_late.end();) {
    const int64_t wait = i->position > 0 ? i->position + bar - now : 0;
    if (late && wait > 0 && wait < 2*bar) {
      ++i;
      continue;
    }
    PlayOther(*i);
    i = m_late.erase(i);
  }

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
    Write(0x80 | i->second, i->first.second, 0);
    i = m_other_sounding.erase(i);
  }
  m_late.erase(remove_if(m_late.begin(), m_late.end(),
                         [&](const Ensemble::Press &p) { return !there(p.player); }), m_late.end());
  for (auto &other : m_other_keys)
    if (other.second.held && !there(other.first.first)) {
      other.second.held = false;
      other.second.left = 0;
    }
  if (!sees)
    m_other_keys.clear();
}

void FreePlayState::SilenceOthers() {
  for (const auto &sounding : m_other_sounding)
    Write(0x80 | sounding.second, sounding.first.second, 0);
  m_other_sounding.clear();
  m_other_keys.clear();
  m_other_channels.clear();
  m_late.clear();
}

// One for each player's instrument, as long as there are: then the one
// used longest ago. Not those of the hands here, nor the drums'.
int FreePlayState::OtherChannel(const string &player, int program) {
  const static int Channels[] = { 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 15 };
  const OtherId id(player, program);
  for (auto i = m_other_channels.begin(); i != m_other_channels.end(); ++i)
    if (i->first == id) {
      const int channel = i->second;
      m_other_channels.erase(i);
      m_other_channels.push_back(make_pair(id, channel));
      return channel;
    }

  int channel = -1;
  for (const int c : Channels)
    if (channel < 0 && none_of(m_other_channels.begin(), m_other_channels.end(),
                               [&](const pair<OtherId, int> &used) { return used.second == c; }))
      channel = c;
  if (channel < 0) {
    channel = m_other_channels.front().second;
    m_other_channels.erase(m_other_channels.begin());
  }
  m_other_channels.push_back(make_pair(id, channel));
  Write(0xC0 | channel, program, 0);
  return channel;
}

void FreePlayState::DrawOthers(Renderer &renderer) const {
  if (!Together() || m_other_keys.empty())
    return;
  const int height = 12, x = Layout::ScreenMarginX;
  // Above the split's handle
  const int bottom = m_keyboard->KeysTop(0) - 8 - (m_split_on ? SplitHandleHeight : 0);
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
    renderer.SetColor(Renderer::ToColor(0x18, 0x18, 0x18));
    renderer.DrawQuad(from - 2, y - 2, w + 4, height + 4);
    renderer.SetColor(Layout::PlayerColor(other.second.color));
    renderer.DrawQuad(from, y, w, height);
  }
  renderer.SetColor(White);
}

// Who plays here, and as what, below the buttons at the top
void FreePlayState::DrawPlayers(Renderer &renderer) const {
  if (!Together())
    return;
  int x = Layout::ScreenMarginX;
  const int y = 50, right = GetStateWidth() - Layout::ScreenMarginX;
  x += Layout::DrawTag(renderer, x, y, "You: " + SoundName(), Layout::PlayerColor(Ensemble::OwnColor()), 260) + 4;
  int elsewhere = 0;
  for (const Ensemble::Player &player : Ensemble::Others()) {
    if (player.away || !player.free_play) {
      elsewhere += !player.away;
      continue;
    }
    if (x + 80 > right)
      break;
    x += Layout::DrawTag(renderer, x, y, player.name + ": " + player.part, Layout::PlayerColor(player.color),
                         min(260, right - x)) + 4;
  }
  if (elsewhere && x + 80 < right) {
    TextWriter writer(x + 4, y + 1, renderer, false, 13);
    writer << Text(elsewhere == 1 ? "1 other isn't in Free Play" : STRING(elsewhere << " others aren't in Free Play"), Gray);
  }
}

microseconds_t FreePlayState::Elapsed() const {
  if (m_first_update)
    return 0;
  return chrono::duration_cast<chrono::microseconds>(chrono::steady_clock::now() - m_last_update).count();
}

void FreePlayState::SyncMetronome() {
  // Not past the end of what it's playing
  const bool own = (m_mode == Stopped || m_mode == Armed);
  const microseconds_t end = m_mode == Paused ? m_position - 1 :
                             m_mode == Playing ? m_play_end : numeric_limits<microseconds_t>::max();
  const double rate = m_mode == Playing ? m_speed / 100.0 : 1.0;

  // Where it is now, rather than when the update began: it would click
  // late by the time the update took. The host's time, if it's kept.
  microseconds_t position = own ? max<microseconds_t>(0, m_metronome_time) : m_position;
  if (own && FollowsHost()) {
    const microseconds_t bar = max<microseconds_t>(1, m_metronome.BarLength());
    position = Ensemble::Now() - Ensemble::HostJam().at;
    if (position < 0)
      position = position % bar + bar;
  }
  else if (m_mode != Paused)
    position += static_cast<microseconds_t>(Elapsed() * rate);
  m_metronome.Sync(position, rate, end, m_state.base_volume);
}

string FreePlayState::StatusText() const {
  switch (m_mode) {
  case Armed: return "Play the first note to start recording";
  case CountIn: return STRING("Recording in " << min<long long>(m_metronome.beats, (m_count_end - m_position) / m_metronome.BeatLength() + 1));
  case Recording: return "Recording";
  case Paused: return "Paused. Space goes on, Enter ends the recording.";
  case Playing: return "Playing";
  case Stopped: break;
  }
  if (m_message.empty() && FollowsHost())
    return "Together with " + Ensemble::HostName() + ", who keeps the time";
  if (m_message.empty() && Ensemble::Hosting())
    return "Together: the others keep your time";
  return m_message;
}

void FreePlayState::Draw(Renderer &renderer) const {
  const Tga *key_tex[2] = { GetTexture(PlayKeyRail),
                            GetTexture(PlayKeyShadow) };

  renderer.ForceTexture(0);

  // What is being replaced isn't shown
  vector<Track::Properties> hands(2);
  hands[0].mode = hands[1].mode = Track::ModePlayedAutomatically;
  hands[0].color = Track::TangoChameleon;
  hands[1].color = Track::TangoOrange;
  const TranslatedNoteSet none;
  m_keyboard->Draw(renderer, key_tex, Layout::ScreenMarginX, 0, IsRecording() ? none : m_shown,
                   m_show_duration, m_position, hands, m_bar_lines);
  m_effects.Draw(renderer);

  if (m_split_on) {
    const int x = m_keyboard->KeyLeft(Layout::ScreenMarginX, m_split);
    const int top = m_keyboard->KeysTop(0);
    const bool lit = (m_split_handle.hovering || m_split_dragging);

    renderer.ForceTexture(0);
    renderer.SetColor(0xFF, 0xFF, 0xFF, lit ? 0x80 : 0x30);
    renderer.DrawQuad(x - 1, 0, 2, top);

    const SDL_Color left = Track::ColorNoteWhite[Track::TangoOrange];
    const SDL_Color right = Track::ColorNoteWhite[Track::TangoChameleon];
    const unsigned char alpha = lit ? 0xFF : 0xC0;
    renderer.SetColor(left.r, left.g, left.b, alpha);
    renderer.DrawQuad(x - 20, top - SplitHandleHeight, 19, SplitHandleHeight - 4);
    renderer.SetColor(right.r, right.g, right.b, alpha);
    renderer.DrawQuad(x + 1, top - SplitHandleHeight, 19, SplitHandleHeight - 4);
    renderer.SetColor(White);
  }

  m_home_button.Draw(renderer);
  m_fullscreen.Draw(renderer);
  Layout::DrawIconButton(renderer, m_back, Layout::IconBack, "Back");

  Layout::DrawTextButton(renderer, m_split_button, m_split_on ? "Split " + MidiEvent::NoteName(m_split) : "Split", m_split_on);

  // Others need the space while recording
  if (HasSheet())
    Layout::DrawTextButton(renderer, m_sheet, "Sheet music", SheetMusic::IsBusy(), CanMakeSheet());

  m_network.Draw(renderer);
  int sound_size = 14;
  // What it is, and what it opens
  const string sound = m_sound.w < 120 ? string("Sound") : "Sound: " + SoundName();
  Layout::DrawTextButton(renderer, m_sound, Layout::Fit(sound, m_sound.w - 12, sound_size, 10), m_sound_open);

  // Up to the next button, even in a wide font
  const string status = m_tooltip.empty() ? StatusText() : m_tooltip;
  const ButtonState &before = m_sound.y == m_back.y ? m_sound : m_back;
  const int status_x = before.x + before.w + 6;
  int status_size = Layout::ButtonFontSize;
  while (status_size > 10 && status_x + TextWriter::Width(status, status_size) + 2*Layout::LabelPadding > m_network.Left() - 6)
    --status_size;
  Layout::DrawLabel(renderer, status, status_x, 16 + (Layout::ButtonFontSize - status_size) / 2, status_size);

  // Tape
  renderer.ForceTexture(0);
  renderer.SetColor(0x80, 0x80, 0x80, m_bar.hovering ? 0x60 : 0x40);
  renderer.DrawQuad(m_bar.x, m_bar.y, m_bar.w, m_bar.h);

  for (const TapeNote &n : s_tape.Notes()) {
    const int x = XAt(n.start);
    const SDL_Color c = Track::ColorNoteWhite[HandColor(n)];
    renderer.SetColor(c.r, c.g, c.b, 0xB0);
    const int y = m_bar.y + m_bar.h - 2 - (n.note * (m_bar.h - 3)) / 127;
    renderer.DrawQuad(x, y, max(1, XAt(n.end) - x), 2);
  }

  if (HasSelection()) {
    renderer.SetColor(114, 159, 207, 0x80);
    renderer.DrawQuad(XAt(m_selection_start), m_bar.y, max(2, XAt(m_selection_end) - XAt(m_selection_start)), m_bar.h);
  }

  renderer.SetColor(IsRecording() ? Renderer::ToColor(238, 94, 94) : Appearance::Map(Renderer::ToColor(0xF0, 0xF0, 0xF0)));
  renderer.DrawQuad(XAt(m_position) - 1, m_bar.y - 3, 2, m_bar.h + 6);

  // Transport
  Layout::DrawTextButton(renderer, m_record, IsRecording() ? "Stop" : HasSelection() ? "Record part" : "Record", IsRecording());
  Layout::DrawTextButton(renderer, m_play, m_mode == Paused ? "Resume" : m_mode == Playing || m_mode == Recording || IsResuming() ? "Pause" :
                         IsRecording() ? "Cancel" : "Play",
                         m_mode == Playing || m_mode == Paused, IsRecording() || !s_tape.Empty());
  Layout::DrawTextButton(renderer, m_rewind, "Rewind", false, m_position > 0 || IsRecording());
  Layout::DrawTextButton(renderer, m_erase, HasSelection() ? "Erase part" : "Erase rest", false,
                         HasSelection() || m_position < s_tape.Length());
  Layout::DrawTextButton(renderer, m_clear, "Clear tape", false, !s_tape.Empty());
  Layout::DrawTextButton(renderer, m_undo, "Undo", false, !s_undo.empty());
  Layout::DrawTextButton(renderer, m_save, CanPractice() ? "Practice" : "Save", false, CanPractice() || (!s_saved && !s_tape.Notes().empty()));

  const long long shown = max<long long>(0, m_position) / 100000;
  const long long length = (IsRecording() && m_mode != Armed ? max(m_position, s_tape.Length()) : s_tape.Length()) / 100000;
  const auto clock = [](long long tenths) {
    return STRING(tenths / 600 << ":" << setfill('0') << setw(2) << (tenths / 10) % 60 << "." << tenths % 10);
  };
  const string time = clock(shown) + " / " + clock(length);
  const int time_width = TextWriter::Width(time, Layout::TimeFontSize) + 2*Layout::LabelPadding;
  Layout::DrawLabel(renderer, time, GetStateWidth() - Layout::ScreenMarginX - time_width, 17, Layout::TimeFontSize);

  // Metronome and speed
  // Together, the host's
  const bool own_time = !IsRecording() && !FollowsHost();
  Layout::DrawTextButton(renderer, m_click, "Metronome", m_metronome.on, own_time);
  Layout::DrawArrowButton(renderer, m_slower, false);
  Layout::DrawTextButton(renderer, m_bpm_box, STRING(m_metronome.bpm << " BPM"), false, own_time);
  Layout::DrawArrowButton(renderer, m_faster, true);
  Layout::DrawTextButton(renderer, m_beats, STRING(m_metronome.beats << " beats"),
                         false, own_time);
  Layout::DrawArrowButton(renderer, m_speed_down, false);
  Layout::DrawTextButton(renderer, m_speed_box, STRING(m_speed << "% Speed"));
  Layout::DrawArrowButton(renderer, m_speed_up, true);

  if (m_metronome.on) {
    const bool own = (m_mode == Stopped || m_mode == Armed);
    const int beat = m_metronome.BeatAt(own ? m_metronome_time : m_position);
    for (int i = 0; i < m_metronome.beats; ++i) {
      renderer.ForceTexture(0);
      renderer.SetColor(i != beat ? Appearance::Map(Renderer::ToColor(0x60, 0x60, 0x60)) :
                        i == 0 ? Renderer::ToColor(252, 175, 62) : Renderer::ToColor(114, 159, 207));
      renderer.DrawQuad(m_beats.x + m_beats.w + 12 + i * 18, m_click.y + 10, 12, 12);
    }
  }

  renderer.SetColor(White);
  m_volume.Draw(renderer, m_state.base_volume);

  DrawOthers(renderer);
  DrawPlayers(renderer);

  if (m_naming)
    DrawNaming(renderer);
  if (m_sound_open)
    DrawSound(renderer);
  m_network.DrawPanel(renderer);
}

void FreePlayState::PlaceSound() {
  const int w = min(GetStateWidth() - 2*Layout::ScreenMarginX, 780);
  // The instruments are as tall as there is room for
  const int instrument_rows = static_cast<int>(SongInstrument::Choices().size() + 3) / 4;
  const int height = max(28, min(44, (GetStateHeight() - 252) / instrument_rows - 4));
  const int h = 248 + instrument_rows * (height + 4);
  const int x = (GetStateWidth() - w) / 2, y = max(2, (GetStateHeight() - h) / 2);
  m_sound_panel = ButtonState(x, y, w, h);
  const int left = x + 16, right = x + w - 16, labels = 74;

  int row = y + 46;
  m_output_choices = Layout::ChoiceRow(m_outputs.size() + 1, left + labels, right, row, 30, 230);
  row += 30 + 10;
  m_hand_choices = Layout::ChoiceRow(3, left + labels, right, row, 30, 230);
  row += 30 + 12;

  const vector<int> &choices = SongInstrument::Choices();
  const int columns = 4, rows = static_cast<int>(choices.size() + columns - 1) / columns, gap = 6;
  const int width = (right - left - (columns - 1) * gap) / columns;
  m_instrument_choices.clear();
  for (size_t i = 0; i < choices.size(); ++i)
    m_instrument_choices.push_back(ButtonState(left + static_cast<int>(i) / rows * (width + gap),
                                               row + static_cast<int>(i) % rows * (height + 4), width, height));
  row += rows * (height + 4) + 8;

  // The keys, and the octave they're played in
  m_octave_up = ButtonState(right - 28, row, 28, 32);
  m_octave_box = ButtonState(m_octave_up.x - 64, row, 64, 32);
  m_octave_down = ButtonState(m_octave_box.x - 28, row, 28, 32);
  m_size_choices = Layout::ChoiceRow(KeyboardSize().Choices().size(), left + labels, m_octave_down.x - 76, row, 32, 70);
  row += 32 + 14;
  m_sound_done = ButtonState(x + w/2 - 60, row, 120, 34);
}

// The metronome clicks on it too, and it's told the instruments
void FreePlayState::ChooseOutput(int index) {
  Silence();
  SilenceOthers();
  m_metronome.Stop();
  Devices::ChooseOutput(m_state, index);
  m_metronome.Start(m_state.midi_out);
  m_metronome_time = -1;
  SendPrograms();
  m_message = !m_state.midi_out ? "No sound output" :
              Devices::IsSilent(m_state.midi_out->GetDeviceDescription().name) ? "Midi Through makes no sound" : "";
}

void FreePlayState::ChooseSize(int index) {
  KeyboardSize size = m_state.keyboard.GetSize();
  size.Choose(index);
  if (size == m_state.keyboard.GetSize())
    return;
  // The piano's, as it's chosen with the devices
  UserSetting::Set(KEYBOARD_SIZE_KEY, size.GetValue());
  m_state.keyboard = Keyboard::GetKeyboardDefaults(size);
  Resize();
}

void FreePlayState::UpdateSound() {
  PlaceSound();
  const MouseInfo &mouse = Mouse();
  m_sound_panel.Update(mouse);
  m_sound_done.Update(mouse);

  // The whole click goes to closing it
  if (mouse.newPress.left)
    m_sound_pressed_outside = !m_sound_panel.hovering;
  if (m_sound_done.hit || IsKeyPressed(KeyEscape) || IsKeyPressed(KeyEnter) ||
      (m_sound_pressed_outside && mouse.released.left)) {
    m_sound_open = false;
    m_sound_pressed_outside = false;
    return;
  }

  bool changed = false;
  for (size_t i = 0; i < m_hand_choices.size(); ++i) {
    m_hand_choices[i].Update(mouse);
    if (!m_hand_choices[i].hit)
      continue;
    // Linked, the left hand gets the right one's
    const int hand = HandOfChoice(i);
    if (hand == 0 && !m_linked) {
      m_linked = true;
      m_programs[1] = m_programs[0];
      changed = true;
    }
    if (hand > 0 && m_linked) {
      m_linked = false;
      changed = true;
    }
    m_sound_hand = hand;
  }

  for (size_t i = 0; i < m_output_choices.size(); ++i) {
    m_output_choices[i].Update(mouse);
    if (m_output_choices[i].hit && static_cast<int>(i) != Devices::OpenOutput(m_state))
      ChooseOutput(static_cast<int>(i));
  }

  const vector<int> &choices = SongInstrument::Choices();
  for (size_t i = 0; i < m_instrument_choices.size(); ++i) {
    m_instrument_choices[i].Update(mouse);
    if (!m_instrument_choices[i].hit)
      continue;
    if (m_sound_hand != 2)
      m_programs[0] = choices[i];
    if (m_sound_hand != 1)
      m_programs[1] = choices[i];
    changed = true;
  }

  for (size_t i = 0; i < m_size_choices.size(); ++i) {
    m_size_choices[i].Update(mouse);
    if (m_size_choices[i].hit)
      ChooseSize(static_cast<int>(i));
  }

  m_octave_down.Update(mouse);
  m_octave_up.Update(mouse);
  if (m_octave_down.hit)
    m_note_offset = max(-48, m_note_offset - 12);
  if (m_octave_up.hit)
    m_note_offset = min(48, m_note_offset + 12);

  if (changed) {
    SaveSound();
    SendPrograms();
  }
}

void FreePlayState::DrawSound(Renderer &renderer) const {
  const ButtonState &panel = m_sound_panel;
  renderer.ForceTexture(0);
  renderer.SetColor(0, 0, 0, 0x80);
  renderer.DrawQuad(0, 0, GetStateWidth(), GetStateHeight());

  const auto shade = [](int v) { return Appearance::Map(Renderer::ToColor(v, v, v)); };
  renderer.SetColor(shade(0xA0));
  renderer.DrawQuad(panel.x, panel.y, panel.w, panel.h);
  renderer.SetColor(shade(0x40));
  renderer.DrawQuad(panel.x + 2, panel.y + 2, panel.w - 4, panel.h - 4);
  renderer.SetColor(White);

  Layout::DrawFitted(renderer, "Sound and keys", panel.x, panel.x + panel.w, panel.y + 22, Layout::TitleFontSize);
  const auto label = [&](const string &text, int x, const ButtonState &row) {
    TextWriter writer(x, row.y + row.h/2 - 9, renderer, false, 14);
    writer << Text(text, Gray);
  };

  if (!m_output_choices.empty()) {
    label("Output", panel.x + 16, m_output_choices[0]);
    const int open = Devices::OpenOutput(m_state);
    for (size_t i = 0; i < m_output_choices.size(); ++i)
      Layout::DrawChoice(renderer, m_output_choices[i], i < m_outputs.size() ? m_outputs[i].name : "Off",
                         static_cast<int>(i) == open || (i == m_outputs.size() && !m_state.midi_out));
  }

  // As on the keys: the left hand at the left
  if (!m_hand_choices.empty()) {
    label("Hands", panel.x + 16, m_hand_choices[0]);
    const string hands[3] = { "Both hands", "Left: " + InstrumentNames[m_programs[1]], "Right: " + InstrumentNames[m_programs[0]] };
    for (size_t i = 0; i < m_hand_choices.size(); ++i)
      Layout::DrawChoice(renderer, m_hand_choices[i], hands[i], HandOfChoice(i) == m_sound_hand);
  }

  const vector<int> &choices = SongInstrument::Choices();
  const int now = m_programs[m_sound_hand == 2 ? 1 : 0];
  for (size_t i = 0; i < m_instrument_choices.size() && i < choices.size(); ++i)
    InstrumentIcon::DrawButton(renderer, GetTexture(InstrumentIcons, true), m_instrument_choices[i], choices[i],
                               InstrumentNames[choices[i]], choices[i] == now);

  if (!m_size_choices.empty()) {
    label("Keys", panel.x + 16, m_size_choices[0]);
    const KeyboardSize size = m_state.keyboard.GetSize();
    const vector<string> sizes = size.Choices();
    for (size_t i = 0; i < m_size_choices.size() && i < sizes.size(); ++i)
      Layout::DrawChoice(renderer, m_size_choices[i], sizes[i], static_cast<int>(i) == size.Index());
  }
  label("Octave", m_octave_down.x - 68, m_octave_box);
  Layout::DrawArrowButton(renderer, m_octave_down, false);
  Layout::DrawTextButton(renderer, m_octave_box, m_note_offset > 0 ? STRING("+" << m_note_offset / 12) : STRING(m_note_offset / 12));
  Layout::DrawArrowButton(renderer, m_octave_up, true);
  Layout::DrawTextButton(renderer, m_sound_done, "Done");

  // What it doesn't do yet
  const bool silent = !m_state.midi_out || Devices::IsSilent(m_state.midi_out->GetDeviceDescription().name);
  const string hint = silent ? "Nothing is heard: choose an output that makes sound, such as FluidSynth or the built-in synth." :
                      !m_split_on && !m_linked ? "Split is off: all keys sound as the right hand." :
                      Together() ? "The others hear it as it sounds here, if they chose to hear you." : "";
  int size = 13;
  TextWriter writer(panel.x + panel.w/2, m_sound_done.y + m_sound_done.h + 8, renderer, true, size);
  writer << Text(Layout::Fit(hint, panel.w - 32, size, 10), Gray);
}

void FreePlayState::DrawNaming(Renderer &renderer) const {
  const int x = GetStateWidth() / 2, y = GetStateHeight() / 2;
  const ButtonState panel(x - 250, y - 110, 500, 210);
  const ButtonState box(x - 220, y - 36, 440, 40);

  renderer.ForceTexture(0);
  renderer.SetColor(0, 0, 0, 0x80);
  renderer.DrawQuad(0, 0, GetStateWidth(), GetStateHeight());

  const auto shade = [](int v) { return Appearance::Map(Renderer::ToColor(v, v, v)); };
  renderer.SetColor(shade(0xA0));
  renderer.DrawQuad(panel.x, panel.y, panel.w, panel.h);
  renderer.SetColor(shade(0x40));
  renderer.DrawQuad(panel.x + 2, panel.y + 2, panel.w - 4, panel.h - 4);
  renderer.SetColor(White);

  Layout::DrawFitted(renderer, "Name of the recording", panel.x, panel.x + panel.w, panel.y + 24, Layout::TitleFontSize);
  Layout::DrawButtonBox(renderer, box, true);

  const string text = TextInput::Text();
  int size = 16;
  while (size > 9 && TextWriter::Width(text + "_", size) > box.w - 24)
    --size;

  // Like selected text elsewhere, it goes away when typing
  if (TextInput::IsSelected()) {
    const int width = TextWriter::Width(text, size);
    renderer.SetColor(114, 159, 207, 0x80);
    renderer.DrawQuad(x - width/2 - 3, box.y + 8, width + 6, box.h - 16);
    renderer.SetColor(White);
  }
  TextWriter writer(x, box.y + box.h/2 - size * 2 / 3, renderer, true, size);
  writer << (TextInput::IsSelected() ? text : text + "_");

  Layout::DrawTextButton(renderer, m_name_ok, "Save");
  Layout::DrawTextButton(renderer, m_name_cancel, "Cancel");
  Layout::DrawFitted(renderer, m_name_error, panel.x + 10, panel.x + panel.w - 10, panel.y + panel.h - 18, 14);
}
