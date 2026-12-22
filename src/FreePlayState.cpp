// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "FreePlayState.h"
#include "Synths.h"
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

  if (m_state.midi_out) {
    m_state.midi_out->Reset();

    // Songs may have left another instrument: the piano, or the voice the
    // piano chose
    const int chosen = m_state.midi_in ? Synths::PanelVoice(m_state.midi_in->GetDeviceDescription().name) : -1;
    m_state.midi_out->Write(MidiEvent::Build(MidiEventSimple(0xC0, static_cast<unsigned char>(max(0, chosen)), 0)));
  }
  if (m_state.midi_in)
    m_state.midi_in->Reset();

  if (!m_state.midi_out)
    m_message = "No sound output";
  else if (!m_state.midi_in)
    m_message = "Click or touch the keys to play";
  else if (m_fallback_input)
    m_message = "Playing on the computer's keyboard, or the keys below";

  LoadSplit();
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
  m_keyboard = new KeyboardDisplay(m_state.keyboard, GetStateWidth() - Layout::ScreenMarginX*2, KeyboardHeight());
  PlaceControls();
}

void FreePlayState::PlaceControls() {
  const static int Gap = 6, Height = 32;

  m_fullscreen.Place(Layout::ScreenMarginX + 46, 12);
  m_back = ButtonState(Layout::ScreenMarginX + 100, 8, 70, 34);
  m_split_button = ButtonState(GetStateWidth() - Layout::ScreenMarginX - 196, 8, 90, 34);
  m_sheet = ButtonState(m_split_button.x - 112, 8, 106, 34);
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

  // In the right corner
  x = GetStateWidth() - Layout::ScreenMarginX - 150;
  m_volume.Place(x - 18 - VolumeSlider::Width, y + 6);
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
  if (IsRecording() || m_split_dragging || m_back.hovering || m_split_button.hovering ||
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
    bool held = false;
    for (const auto &h : m_held)
      held |= (h.second == s.first);
    if (held)
      continue;

    Write(0x80, s.first, 0);
    m_keyboard->SetKeyActive(MidiEvent::NoteName(s.first), false, Track::FlatGray);
  }
  m_sounding.clear();
}

void FreePlayState::NotePressed(int note, int velocity) {
  Write(0x90, note, VolumeSlider::Velocity(velocity, m_state.base_volume));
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

    // Another voice chosen on the piano, heard on the output too
    if (ev.Type() == MidiEventType_ProgramChange || ev.Type() == MidiEventType_Controller) {
      if (Synths::Heard(m_state.midi_in->GetDeviceDescription().name, ev))
        Write(0xC0, ev.ProgramNumber(), 0);
      continue;
    }

    if (ev.Type() != MidiEventType_NoteOn && ev.Type() != MidiEventType_NoteOff)
      continue;

    const KeyId key(Piano, ev.NoteNumber());
    if (ev.Type() == MidiEventType_NoteOn && ev.NoteVelocity() > 0)
      HoldKey(key, ev.NoteNumber() + m_note_offset, ev.NoteVelocity());
    else
      ReleaseKey(key);
  }
}

void FreePlayState::HoldKey(const KeyId &id, int note, int velocity) {
  if (note < 0 || note >= 128)
    return;

  m_held[id] = note;
  NotePressed(note, velocity);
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

  Write(0x80, note, 0);
  m_keyboard->SetKeyActive(MidiEvent::NoteName(note), false, Track::FlatGray);
  NoteReleased(note);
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
    Write(0x80, i->first, 0);
    m_keyboard->SetKeyActive(MidiEvent::NoteName(i->first), false, Track::FlatGray);
    i = m_sounding.erase(i);
  }

  for (const TapeNote &n : s_tape.Notes()) {
    if (n.start >= to)
      break;
    if (n.start < from)
      continue;

    Write(0x90, n.note, VolumeSlider::Velocity(n.velocity, m_state.base_volume));
    m_keyboard->SetKeyActive(MidiEvent::NoteName(n.note), true, HandColor(n));
    m_sounding[n.note] = n.end;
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

  if (folder.empty() || !s_tape.Save(path, m_metronome.bpm, m_metronome.beats, m_split_on)) {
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

  // The beat stays the same during a recording, which is counted by it
  if (!IsRecording()) {
    const int bpm = m_metronome.bpm, beats = m_metronome.beats;
    const bool on = m_metronome.on;

    if (m_click.hit) m_metronome.on = !on;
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
  if (!m_first_update)
    Advance(chrono::duration_cast<chrono::microseconds>(now - m_last_update).count());
  m_last_update = now;
  FollowSplit();
  Listen();
  if (!m_naming)
    UpdatePointers();
  m_first_update = false;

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

void FreePlayState::SyncMetronome() {
  // Not past the end of what it's playing
  const bool own = (m_mode == Stopped || m_mode == Armed);
  const microseconds_t end = m_mode == Paused ? m_position - 1 :
                             m_mode == Playing ? m_play_end : numeric_limits<microseconds_t>::max();
  m_metronome.Sync(own ? max<microseconds_t>(0, m_metronome_time) : m_position,
                   m_mode == Playing ? m_speed / 100.0 : 1.0, end, m_state.base_volume);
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
  return m_message;
}

void FreePlayState::Draw(Renderer &renderer) const {
  const Tga *key_tex[3] = { GetTexture(PlayKeyRail),
                            GetTexture(PlayKeyShadow),
                            GetTexture(PlayKeysBlack, true) };

  const Tga *note_tex[4] = { GetTexture(PlayNotesWhiteShadow, true),
                             GetTexture(PlayNotesBlackShadow, true),
                             GetTexture(PlayNotesWhiteColor, true),
                             GetTexture(PlayNotesBlackColor, true) };
  renderer.ForceTexture(0);

  // What is being replaced isn't shown
  vector<Track::Properties> hands(2);
  hands[0].mode = hands[1].mode = Track::ModePlayedAutomatically;
  hands[0].color = Track::TangoChameleon;
  hands[1].color = Track::TangoOrange;
  const TranslatedNoteSet none;
  m_keyboard->Draw(renderer, key_tex, note_tex, Layout::ScreenMarginX, 0, IsRecording() ? none : m_shown,
                   m_show_duration, m_position, hands, m_bar_lines);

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

  // Up to the next button, even in a wide font
  const string status = StatusText();
  const int status_x = m_back.x + m_back.w + 6;
  int status_size = Layout::ButtonFontSize;
  while (status_size > 10 && status_x + TextWriter::Width(status, status_size) + 2*Layout::LabelPadding > (HasSheet() ? m_sheet : m_split_button).x - 6)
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
  Layout::DrawTextButton(renderer, m_click, "Metronome", m_metronome.on, !IsRecording());
  Layout::DrawArrowButton(renderer, m_slower, false);
  Layout::DrawTextButton(renderer, m_bpm_box, STRING(m_metronome.bpm << " BPM"), false, !IsRecording());
  Layout::DrawArrowButton(renderer, m_faster, true);
  Layout::DrawTextButton(renderer, m_beats, STRING(m_metronome.beats << " beats"),
                         false, !IsRecording());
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

  if (m_naming)
    DrawNaming(renderer);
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
