// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __FREE_PLAY_STATE_H
#define __FREE_PLAY_STATE_H

#include <algorithm>
#include <chrono>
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
#include "Tape.h"

// Play without a song, and record it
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
  void UpdatePointers();
  void HoldKey(const KeyId &id, int note, int velocity);
  void ReleaseKey(const KeyId &id);
  void NotePressed(int note, int velocity);
  void NoteReleased(int note);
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
  microseconds_t RecordTime() const { return std::max(m_position, m_count_end); }
  bool IsLeft(const TapeNote &n) const { return m_split_on && n.left; }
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
  ButtonState m_record, m_play, m_rewind, m_undo, m_erase, m_clear, m_save;
  ButtonState m_click, m_slower, m_bpm_box, m_faster, m_beats, m_speed_down, m_speed_box, m_speed_up;

  // Kept until the game is closed
  static Tape s_tape;
  static std::vector<Tape> s_undo;
  static bool s_saved;
  static std::string s_saved_path;
};

#endif // __FREE_PLAY_STATE_H
