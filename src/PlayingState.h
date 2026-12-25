// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __PLAYING_STATE_H
#define __PLAYING_STATE_H

#include <map>
#include <string>
#include <vector>
#include <map>
#include <set>

#include "libmidi/Midi.h"
#include "SharedState.h"
#include "GameState.h"
#include "HomeButton.h"
#include "FullscreenButton.h"
#include "VolumeSlider.h"
#include "Streak.h"
#include "StatIcons.h"
#include "Fireworks.h"
#include "HitEffects.h"
#include "SheetView.h"
#include "KeyboardDisplay.h"
#include "MidiComm.h"

struct ActiveNote {

  bool operator()(const ActiveNote &lhs, const ActiveNote &rhs) const {
    if (lhs.note_id < rhs.note_id)
      return true;

    if (lhs.note_id > rhs.note_id)
      return false;

    if (lhs.channel < rhs.channel)
      return true;

    if (lhs.channel > rhs.channel)
      return false;

    return false;
  }

  NoteId note_id;
  unsigned char channel;
  int velocity;
};

typedef std::set<ActiveNote, ActiveNote> ActiveNoteSet;

struct Binding;

class PlayingState : public GameState {
public:
  PlayingState(const SharedState &state);
  ~PlayingState();
  bool ResetKeyboardActive();

  // Saves the attempt being played, if there is one
  static void SaveActive();

protected:
  void Init() override;
  void Update() override;
  void Resize() override;
  void Draw(Renderer &renderer) const override;
  void Finish() override;
  void Interrupt() override;
  bool TypesNotes() const override { return m_state.midi_in && m_state.midi_in->IsComputerKeyboard(); }

private:

  std::set<int> m_pressed_notes;
  std::set<int> m_required_notes;

  // Song position before the most recent MIDI update.  Notes coming due in
  // that update start after this point, up to the current position.
  microseconds_t m_previous_song_position = 0;

  // Notes that came due in the most recent update.  While the song waits,
  // they all have to be held together.
  std::set<int> m_chord_notes;

  // Last track that started each note, so another track's
  // note-off doesn't cancel it
  std::map<int, size_t> m_note_owner;

  // Automatically played notes still sounding, as (channel, note)
  std::set<std::pair<int, int> > m_backing_notes;
  microseconds_t m_wait_time = 0;

  // For the input log: whether the song was waiting for keys last update
  bool m_log_waiting = false;
  TranslatedNoteSet::iterator findLearnAhead(int note_number);
  void logPress(int note_number, const TranslatedNote *hit, bool again) const;
  void logRequired(const char *what) const;

  void userPressedKey(int note_number, bool active);
  void filePressedKey(int note_number, bool active, size_t track_id);
  bool areAllRequiredKeysPressed();
  bool wasNoteHitEarly(int note_number) const;
  TranslatedNoteSet::const_iterator findHitNoteDueNow(int note_number) const;
  void silenceBackingNotes();
  int scaledVelocity(int velocity) const;

  // The cursor and home button only show while the mouse is moving
  void updateCursor();
  bool m_cursor_visible = false;
  bool m_cursor_known = false;
  int m_cursor_x = 0, m_cursor_y = 0;
  microseconds_t m_cursor_idle = 0;

  void StartAttempt();
  void SaveAttempt();

  // Restarting or leaving from the piano only keeps how long was played
  bool m_discard_score = false;

  // Keys of the piano that work like the computer's: the lowest key held,
  // and the first, second or third white key above it
  enum PianoCommand { PianoNone, PianoPause, PianoRestart, PianoClose };
  PianoCommand m_piano_command = PianoNone;
  bool m_lowest_held = false;
  bool m_piano_commands = true;  // unless turned off for the song
  std::set<int> m_command_keys;  // until they're released
  int lowestKey() const;
public:
  // The piano's lowest key, by the size of the keyboard that was chosen
  static int LowestKey(const SharedState &state);
  // Holding it, which white key above it a note is: 1, 2, 3; else 0
  static int WhiteAbove(int lowest, int note, int most = 3);
private:

  // Whether the note is part of a command, and then not played
  bool pianoCommand(const MidiEvent &ev);
  bool isLearningTrack(size_t track_id) const;
  bool isReplaying() const;
  void recordHit(const TranslatedNote &note);
  void recordWrong();

  static PlayingState *s_active;
  AttemptRecorder m_recorder;
  bool m_attempt_saved = false;

  // To tell when the user is practicing
  void countPractice();
  int m_last_press_count = 0;
  microseconds_t m_idle_time = 0;
  microseconds_t m_furthest_position = 0;
  bool isKeyPressed(int note_number);
  bool isUserPlayableTrack(size_t track_id);
  bool isNoteInPlayableRange(int note_number);

  int CalcKeyboardHeight() const;

  // Where the notes start to fall, below the sheet music if it's shown
  int notesTop() const;
  int sheetBottom() const;
  bool isSheetFull() const;
  void placeSheet();
  void updateSheet();
  void scrollSheet();
  void goToMeasure(size_t measure);
  void selectMeasures(size_t first, size_t last);
  microseconds_t measureEnd(size_t measure) const;
  microseconds_t sectionStart() const;
  microseconds_t sectionEnd() const;
  bool shownSection(microseconds_t &from, microseconds_t &to) const;
  // Returns where its box starts
  int drawMessage(Renderer &renderer, const std::string &message, int y) const;
  void drawSheet(Renderer &renderer) const;
  mutable SheetView m_sheet;  // what it draws with is made when it's needed
  // It came with the game for these tracks, so MuseScore isn't needed
  bool m_sheet_bundled = false;
  bool hasSheets() const;
  ButtonState m_sheet_button;

  // Fewer controls below the keys, for more falling notes: only the section
  // bar, the score and the first row of buttons. Kept for the profile.
  bool m_collapsed = false;
  ButtonState m_collapse_button;
  void loadCollapsed();
  void saveCollapsed() const;
  void toggleCollapsed();
  void placeControls();
  bool m_sheet_drag_moved = false, m_sheet_lit = false;
  bool m_sheet_selecting = false;
  int m_sheet_drag_x = 0, m_sheet_clicked = -1, m_sheet_selected = -1;
  microseconds_t m_sheet_notice = 0;
  bool m_sheet_dragging = false, m_sheet_wanted = false;
  int m_sheet_drag_y = 0;
  microseconds_t m_sheet_message = 0;  // for how long it's still shown
  int m_notes_top = 0;
  void SetupNoteState();

  void ResetSong();
  void Play(microseconds_t delta_microseconds);
  void Listen();
  void HandleNote(MidiEvent ev);

  struct ModeLabel {
    std::string text;
    bool has_color;
    Track::TrackColor color;
  };
  std::vector<ModeLabel> modeLabels() const;
  void drawModes(Renderer &renderer) const;

  // What the user plays and how, which can be changed at any time. Tracks
  // that are nobody's hand stay as they were chosen.
  enum How { HowLearn, HowPlay, HowAuto, HowCount };
  enum Who { WhoLeft, WhoRight, WhoBoth, WhoCount };
  How how() const;
  Who who() const;
  bool hasHands() const;
  // Only with a piano. What was chosen is kept for when there is one.
  bool canPlay() const;
  std::vector<Track::Properties> m_chosen_tracks;
  microseconds_t m_no_piano_left = 0;  // for how long that's said
  void leaveToTracks();

  // The section, or the song if there's none
  void restart();
  void restartWithoutScore();
  std::vector<size_t> ownTracks() const;
  void setPlayed(How how, Who who);
  void applyTracks(const std::vector<Track::Properties> &tracks);
  void countTracks();
  void updatePlayed();
  // What the keys do, over everything. The song is paused meanwhile.
  bool updateBindings();

  // While paused, a right click or a double click on a falling note gives it to the
  // other hand, in the song's file. True if it did, as the song was read again.
  bool updateHands();
  void readSongAgain();
  int handsLeft() const;
  bool handsShown() const;
  // Sheet and Hands
  void drawHands(Renderer &renderer) const;
  TranslatedNote m_hand_clicked = TranslatedNote();
  microseconds_t m_since_hand_click = 0;
  std::string m_hand_message;
  microseconds_t m_hand_message_left = 0;
  int m_hands_editable = -1;  // not known yet
  bool m_hand_editing = false;  // the notes are shown instead of the pause, to be clicked
  ButtonState m_hands_button, m_hands_undo;
  void drawBindings(Renderer &renderer) const;
  bool isUsable(const Binding &binding) const;
  std::string bindingText(const Binding &binding) const;
  // The keys used most, in two columns as large as fit, centered there
  void drawKeyLegend(Renderer &renderer, int center_x, int center_y, int width, int height, double alpha) const;
  ButtonState m_bindings_button;
  bool m_bindings_shown = false, m_paused_before = false;

  ButtonState m_how_buttons[HowCount], m_who_buttons[WhoCount];
  // Auto has none of them, and the tracks that were the user's
  Who m_last_who = WhoBoth;
  std::vector<size_t> m_last_tracks;

  // Section of the song being practiced
  size_t barAt(microseconds_t time) const;
  size_t barAtX(int x) const;
  int timeToX(microseconds_t time) const;
  microseconds_t barStart(size_t bar) const;
  microseconds_t barEnd(size_t bar) const;
  microseconds_t sectionLeadIn() const;
  std::string sectionText(size_t first, size_t last) const;
  void selectSection(size_t first, size_t last);

  // Goes on from a little before the bar, leaving the section if it's outside
  void playFromBar(size_t bar);
  void clearSection();
  void goToSectionStart();
  void updateSection();
  void setRemember(bool remember);
  void saveSection();
  void advance(microseconds_t delta_microseconds);
  void filterNotesBySection();
  void sendProgramsUntil(microseconds_t time);

  // The piano chose another of its voices: the notes you play sound with
  // it on the output too, until it chooses again
  void pianoVoice(int program);
  void sendPianoVoice();
  int m_piano_program = -1;   // none chosen during this song

  // A keyboard without sound of its own: keys that aren't the song's are
  // played on the output too, unless your part is silent
  bool soundsWrongKeys() const;
  void drawSection(Renderer &renderer) const;
  void drawMeasures(Renderer &renderer) const;

  std::vector<microseconds_t> m_bars;  // where each bar starts
  ButtonState m_back_button;
  ButtonState m_section_bar, m_repeat_button, m_clear_button, m_remember_button;
  std::string m_song_id;
  // Pressed on the bar below the keyboard. A click plays from there; dragging
  // over it, holding it or a double click selects a section.
  bool m_section_dragging = false;
  size_t m_drag_from = 0, m_drag_to = 0;
  bool m_drag_moved = false;
  microseconds_t m_press_time = 0;
  size_t m_clicked_bar = 0;
  microseconds_t m_since_click = -1;  // none yet
  bool dragShown() const;

  // The section was played once, and can be started again
  bool m_section_done = false;

  // Keeps only the section, of a song of the user's (see SongTrim). Asks first.
  void updateTrim();
  void readTrimmed(const std::string &done);
  ButtonState m_trim_button;
  int m_trimmable = -1;  // not known yet
  bool m_trim_sure = false, m_trim_reloaded = false;
  size_t m_trim_first = 0, m_trim_last = 0;
  std::string m_trim_message;
  microseconds_t m_trim_message_left = 0;
  // Said once the song is played again, trimmed
  static std::string s_trim_message;

  double CalculateScoreMultiplier() const;

  bool m_paused;

  int MinPlayableNote = 0;
  int MaxPlayableNote = 120;

  KeyboardDisplay *m_keyboard;
  // A smaller keyboard than 88 keys is shown where it's played: by the
  // octave it's slid to, which a song starts with where most of your part is
  Keyboard m_shown_keyboard;
  int m_shown_octaves = 0;
  void rebuildKeyboard();
  void followOctave();
  int bestOctaves();

  // Before your first note, and while paused: where your hands go (the
  // keys of your next notes, in their colors), and the key of the song
  void updateHints();
  void drawHints(Renderer &renderer, int y) const;
  bool showsHints() const;
  std::map<int, Track::TrackColor> m_hint_keys;
  std::string m_hint_text;
  std::string m_song_key;
  microseconds_t m_first_own_note = 0;

  microseconds_t m_show_duration;
  TranslatedNoteSet m_notes;
  TranslatedNoteSet m_notes_history;

  bool m_any_you_play_tracks;
  bool m_any_learning_track;
  size_t m_look_ahead_you_play_note_count;

  ActiveNoteSet m_active_notes;

  bool m_first_update;

  // Playing together, see Ensemble: the song goes by the host's clock
  enum Together { Solo, Host, Guest };
  bool updateTogether();
  void joinTogether();
  microseconds_t togetherDelta();
  void tellPart();
  int countInBeat() const;
  void countIn();
  void goOnTogether(microseconds_t position);
  void drawCountIn(Renderer &renderer) const;
  void drawPlayers(Renderer &renderer) const;
  void updateOthers(microseconds_t frame_time);
  void silenceOthers();
  void drawOthers(Renderer &renderer) const;
  // Whether this device hosts the together session or follows another, shown in a corner
  void drawTogetherRole(Renderer &renderer) const;
  void tellScore(bool over);

  // Keys the others hold, by who and which, and those just released, which
  // stay a moment to be seen
  struct OtherKey {
    int color = 0, channel = 0;
    bool hit = false, held = true;
    microseconds_t left = 0;
  };
  std::map<std::pair<std::string, int>, OtherKey> m_other_keys;

  // How long after the others' notes they're heard here, in real time
  const static microseconds_t HearBehind = 40000;

  // Heard here: a while after the others played them, where the song is
  // then, so always as late. Those that sound, to be stopped.
  struct OtherSound {
    std::string player;
    int note = 0, velocity = 0, channel = 0;
    microseconds_t due = 0;
  };
  std::vector<OtherSound> m_other_due;
  std::map<std::pair<std::string, int>, int> m_other_sounding;   // the channel
  void soundOthers();
  int partChannel() const;

  // Host: a section starts with a bar counted for all
  bool m_count_section = false;
  void countSection();
  void seekTo(microseconds_t new_time);
  Together m_together = Solo;
  int m_together_run = 0;
  bool m_together_paused = false;
  bool m_song_over = false;
  int m_count_beats = 0, m_counted = 0;     // Before the first note
  // Alone, going on after a pause: a bar is counted first, while the song
  // waits. By the clock, left of it.
  microseconds_t m_resume_left = 0, m_resume_beat = 0;
  int m_resume_beats = 0;
  void countResume();
  // The section is all of the bars (R)
  bool isWholeSong() const;
  microseconds_t m_count_length = 0;
  microseconds_t m_together_position = 0;   // Host: where the clock left it
  microseconds_t m_together_message_left = 0;

  SharedState m_state;
  FullscreenButton m_fullscreen;
  HomeButton m_home_button = HomeButton(Layout::ScreenMarginX, 8, 40, 34);
  VolumeSlider m_volume;

  // For the mouse. The keys do the same.
  std::vector<ButtonState *> controls();
  bool isOverControls();
  void updateControls();
  void drawControls(Renderer &renderer) const;
  void drawScore(Renderer &renderer) const;
  void drawStreak(Renderer &renderer) const;

  Streak m_streak;
  Fireworks m_fireworks;
  HitEffects m_hit_effects;
  std::string m_praise;
  microseconds_t m_praise_left = 0;
  void countStreak(microseconds_t note_start);
  void slip();
  void drawStreakCount(Renderer &renderer, int center_x, int y, int size, bool boxed) const;
  ButtonState m_pause, m_backward, m_forward, m_slower, m_speed_box, m_faster, m_zoom_out, m_zoom_box, m_zoom_in,
              m_octave_down, m_octave_box, m_octave_up, m_quieter, m_louder, m_volume_box;
  int m_current_combo;

  double m_title_alpha;
  double m_max_allowed_title_alpha;

  // For octave sliding
  int m_note_offset = 0;

  // For retries
  bool m_should_retry;
  bool m_should_wait_after_retry;
  microseconds_t m_retry_start;

  void eraseUntilTime(microseconds_t time);

  NoteState findNodeState(const TranslatedNote& note, TranslatedNoteSet& notes, NoteState default_note_state);
};

#endif // __PLAYING_STATE_H
