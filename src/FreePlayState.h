// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __FREE_PLAY_STATE_H
#define __FREE_PLAY_STATE_H

#include <algorithm>
#include <chrono>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "SharedState.h"
#include "GameState.h"
#include "HomeButton.h"
#include "FullscreenButton.h"
#include "VolumeSlider.h"
#include "KeyboardDisplay.h"
#include "Metronome.h"
#include "Ensemble.h"
#include "NetworkPanel.h"
#include "Tape.h"
#include "Devices.h"
#include "HitEffects.h"

// Play without a song, and record it. Each hand may sound as another
// instrument. In a session of the network (Ensemble), what the others play
// in Free Play is seen and heard here, as it's chosen, and the host leads:
// those that joined go to Free Play with it, and keep its metronome's time.
class FreePlayState : public GameState {
public:
  // The recording that Practice opens may get another name
  static void Renamed(const std::string &from, const std::string &to);

  FreePlayState(const SharedState &state) : m_state(state) { }
  ~FreePlayState();

protected:
  void Init() override;
  void Update() override;
  void Resize() override;
  void Draw(Renderer &renderer) const override;
  void Finish() override;
  void Interrupt() override;
  bool RunsHidden() const override { return true; }
  bool TypesNotes() const override { return m_state.midi_in && m_state.midi_in->IsComputerKeyboard(); }

private:
  // Armed waits for the first note, and CountIn for a bar of the metronome.
  // Paused is in the middle of a recording.
  enum Mode { Stopped, Playing, Armed, CountIn, Recording, Paused };

  int KeyboardHeight() const;
  void PlaceControls();
  void UpdateButtons();
  void UpdateTapeBar();
  void CleanUp();
  void Leave(bool home);

  // Keys of the piano, and those clicked or touched on the screen
  enum Source { Piano, Pointer, Finger };
  typedef std::pair<Source, long long> KeyId;

  void Listen();
  // Keys of the piano that switch the metronome. True if the note is one of
  // them, and then not played.
  bool PianoCommand(int note, bool down);
  bool CanSwitchClick() const;
  const static int64_t CommandHold = 300000;
  int64_t m_lowest_since = 0;    // held since, 0 while it isn't
  std::set<int> m_command_keys;  // until they're released
  bool m_piano_click = false;
  void UpdatePointers();
  void HoldKey(const KeyId &id, int note, int velocity);
  void ReleaseKey(const KeyId &id);
  void NotePressed(int note, int velocity);
  void NoteReleased(int note);
  void SoundOff(int note);
  void Write(int status, int note, int velocity);
  void Silence();

  void Advance(microseconds_t delta);
  void PlayTape(microseconds_t from, microseconds_t to);
  void Play();
  void Record();
  void Stop();
  void PauseRecording();
  void ResumeRecording();
  void Seek(microseconds_t position);
  void UpdatePlayEnd();
  void SyncMetronome();

  // Changes to the tape can be undone
  void Remember();
  void Undo();
  void Erase();
  void Clear();

  // Asks for a name, which the recording is then saved with
  void Save();
  void UpdateNaming();
  void SaveNamed();
  void CloseNaming();
  void DrawNaming(Renderer &renderer) const;
  void Practice();
  void MakeSheetMusic();
  bool HasSheet() const;
  bool CanMakeSheet() const;
  bool CanPractice() const { return s_saved && !s_saved_path.empty() && !s_tape.Notes().empty(); }

  void UpdateShownNotes();

  // Where the hands are split, when showing and saving
  void LoadSplit();
  void SaveSplit();
  void UpdateSplit();
  void FollowSplit();
  void MoveSplit(int note);
  void NudgeSplit(int step);
  void UpdateHands();
  // Since this update began, by the clock
  microseconds_t Elapsed() const;
  microseconds_t RecordTime() const { return std::max(m_position, m_count_end); }
  bool IsLeft(const TapeNote &n) const { return m_split_on && n.left; }

  // The instruments (General MIDI's programs), of the right hand and of the
  // left. Linked, the left one is the right's. Kept for the profile.
  void LoadSound();
  void SaveSound();
  void SendPrograms();
  int Program(bool left) const { return left && m_split_on && !m_linked ? m_programs[1] : m_programs[0]; }
  // The left hand sounds on a channel of its own
  static int Channel(bool left) { return left ? 1 : 0; }
  bool IsLeftKey(int note) const { return m_split_on && note < m_split; }
  std::string SoundName() const;
  int m_programs[2] = { 0, 0 };
  bool m_linked = true;
  std::map<int, int> m_key_channel;       // held note -> channel it sounds on
  std::map<int, int> m_sounding_channel;  // the same, from the tape

  // Over the rest: the instruments, which hand they're for, and the size
  // of the keyboard, which is the piano's (Devices), shown an octave
  // higher or lower as it's played there
  void PlaceSound();
  void UpdateSound();
  void DrawSound(Renderer &renderer) const;
  void ChooseSize(int index);
  Keyboard ShownKeyboard() const;
  bool m_sound_open = false;
  int m_sound_hand = 0;     // what the choices change: 0 both, 1 right, 2 left
  int m_shown_octaves = 0;  // of the keyboard drawn
  Keyboard m_shown_keyboard;  // which m_keyboard draws
  ButtonState m_sound, m_sound_panel, m_sound_done, m_octave_down, m_octave_box, m_octave_up;
  std::vector<ButtonState> m_hand_choices, m_instrument_choices, m_size_choices, m_output_choices;
  // What it's heard on, as the panel opened: Off after them
  MidiCommDescriptionList m_outputs;
  void ChooseOutput(int index);
  // The hand each of the choices is, from the left: both, left, right
  static int HandOfChoice(size_t i) { return i == 1 ? 2 : i == 2 ? 1 : 0; }
  bool m_sound_pressed_outside = false;

  // Together with others on the network
  bool Together() const;
  // Its metronome is the host's
  bool FollowsHost() const;
  void UpdateTogether();
  void TakeOthers();
  void PlayOther(const Ensemble::Press &press);
  // Waiting for their bar to go by (Ensemble::BarLate)
  std::deque<Ensemble::Press> m_late;
  void SilenceOthers();
  int OtherChannel(const std::string &player, int program);
  void DrawOthers(Renderer &renderer) const;
  void DrawPlayers(Renderer &renderer) const;
  NetworkPanel m_network;
  struct OtherKey {
    int color = 0;
    bool held = true;
    microseconds_t left = 0;  // shown a moment after it's released
  };
  typedef std::pair<std::string, int> OtherId;   // player, note
  std::map<OtherId, OtherKey> m_other_keys;
  std::map<OtherId, int> m_other_sounding;       // -> channel
  // The channels the others sound on, by player and program, the
  // last one used last
  std::vector<std::pair<OtherId, int> > m_other_channels;
  std::string m_tooltip;
  Track::TrackColor HandColor(const TapeNote &n) const { return IsLeft(n) ? Track::TangoOrange : Track::TangoChameleon; }

  bool IsRecording() const { return m_mode == Armed || m_mode == CountIn || m_mode == Recording || m_mode == Paused; }
  bool IsResuming() const { return m_mode == CountIn && m_count_end > m_record_start; }
  bool HasSelection() const { return m_selection_end > m_selection_start; }
  microseconds_t TimeAt(int x) const;
  int XAt(microseconds_t time) const;
  std::string StatusText() const;

  SharedState m_state;
  KeyboardDisplay *m_keyboard = 0;
  FullscreenButton m_fullscreen;
  HomeButton m_home_button = HomeButton(Layout::ScreenMarginX, 8, 40, 34);
  VolumeSlider m_volume;
  Metronome m_metronome;

  // The computer's keyboard, if there's nothing else to play on.
  // Not kept for the songs, where it wasn't chosen.
  bool m_fallback_input = false;

  Mode m_mode = Stopped;
  bool m_first_update = true;
  std::chrono::steady_clock::time_point m_last_update;
  microseconds_t m_position = 0;
  microseconds_t m_metronome_time = -1;  // while nothing else is moving
  int m_speed = 100;
  int m_note_offset = 0;
  microseconds_t m_show_duration = 3250000;
  std::string m_message;

  // Where playing stops: after the selected part, if it's in it
  microseconds_t m_play_end = 0;

  bool m_naming = false;
  bool m_left = false;
  std::string m_name_error;
  ButtonState m_name_ok, m_name_cancel;

  // Being recorded
  microseconds_t m_record_start = 0, m_record_end = 0;  // the end is 0 if it's open
  microseconds_t m_count_end = 0;
  microseconds_t m_since_end = 1000000;  // since the selected part ended the recording
  std::vector<TapeNote> m_recorded;
  std::map<int, size_t> m_open;    // note -> index of the recorded one

  std::map<KeyId, int> m_held;     // key -> note it plays
  std::set<KeyId> m_pointers;      // all that are down
  std::set<KeyId> m_on_keys;       // those that went down on the keys
  std::map<int, microseconds_t> m_sounding;  // from the tape, until when

  TranslatedNoteSet m_shown;

  // Keys pressed here burst as notes hit on time do in play, and send motes
  // up while held
  void LaunchEffect(int note, bool held);
  void AdvanceEffects(microseconds_t delta);
  HitEffects m_effects;
  microseconds_t m_since_mote = 0;
  std::vector<microseconds_t> m_bar_lines;

  microseconds_t m_selection_start = 0, m_selection_end = 0;
  bool m_dragging = false, m_drag_moved = false;
  int m_drag_x = 0;

  bool m_split_on = true;
  int m_split = 60;       // lowest note of the right hand, at this time
  int m_new_split = 60;   // what a new tape starts with
  std::map<microseconds_t, int> m_recorded_splits;  // moved during the recording

  // What is dragged stays the same until it's dropped
  bool m_split_dragging = false, m_split_moved = false, m_split_remembered = false;
  bool m_split_recording = false;

  // The falling note of the first of two clicks
  TranslatedNote m_clicked = TranslatedNote();
  microseconds_t m_since_click = 1000000;

  // The last change was by the keys, to this part
  bool m_nudged = false;
  microseconds_t m_nudge_from = 0, m_nudge_to = 0;
  int m_split_drag_x = 0;
  microseconds_t m_split_from = 0, m_split_to = 0;
  ButtonState m_split_button, m_split_handle;

  ButtonState m_back, m_bar, m_sheet;
  bool m_hosting = false;   // in Free Play, as the host told the others
  microseconds_t m_jam_at = 0;  // the session's time a bar started, as told
  bool m_followed = false;  // the host's metronome, rather than the profile's
  bool m_own_on = false;
  int m_own_bpm = 100, m_own_beats = 4;  // the profile's, meanwhile
  ButtonState m_record, m_play, m_rewind, m_undo, m_erase, m_clear, m_save;
  ButtonState m_click, m_slower, m_bpm_box, m_faster, m_beats, m_speed_down, m_speed_box, m_speed_up;

  // Kept until the game is closed
  static Tape s_tape;
  static std::vector<Tape> s_undo;
  static bool s_saved;
  static std::string s_saved_path;
};

#endif // __FREE_PLAY_STATE_H
