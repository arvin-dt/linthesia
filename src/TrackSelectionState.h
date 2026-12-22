// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __TRACKSELECTION_STATE_H
#define __TRACKSELECTION_STATE_H

#include "SharedState.h"
#include "GameState.h"
#include "SheetView.h"
#include "HomeButton.h"
#include "FullscreenButton.h"
#include "NetworkPanel.h"
#include <set>
#include "VolumeSlider.h"
#include "TrackTile.h"
#include "libmidi/MidiTypes.h"
#include "MidiComm.h"
#include "Devices.h"

#include <vector>

// In an ensemble, the part of this device goes on to the next song
void KeepRoles(const Midi &midi, const std::vector<Track::Properties> &tracks);

class TrackSelectionState : public GameState {
public:

  TrackSelectionState(const SharedState &state);

protected:
  virtual void Init();
  virtual void Update();
  virtual void Resize();
  virtual void Draw(Renderer &renderer) const;

private:
  void PlayTrackPreview(microseconds_t additional_time);
  void StopTrackPreview();
  std::vector<Track::Properties> BuildTrackProperties() const;

  // Splits a track at a note, moves the split there, or joins the hands (note -1)
  void SplitHands(size_t track, int note);

  // Gives a tile a color no other shown track has, if there's one left
  void DistinctColor(size_t tile, bool onwards);

  // What was chosen of the tracks, kept in the profile
  void KeepTracks();

  // Another instrument for a track of a song of the user's, chosen among
  // others over the whole screen. It's written in the song.
  void UpdateInstruments();

  // Voices chosen on the piano, and your part's instrument shown on it
  void ListenToPiano();
  int m_part_program = -2;   // not shown yet
  void DrawInstruments(Renderer &renderer) const;
  void ReadSongAgain();
  int m_instrument_track = -1;  // none, while it isn't chosen
  std::vector<ButtonState> m_instrument_buttons;
  ButtonState m_instrument_cancel, m_instrument_revert, m_instrument_revert_all;
  // So it, or all of them, can be put back as the song has them
  bool m_instrument_changed = false, m_any_instrument_changed = false;
  std::string m_instrument_error;

  int m_page_count;
  int m_current_page;
  int m_tiles_per_page;

  bool m_preview_on;
  bool m_first_update_after_seek;
  size_t m_preview_track_id;
  microseconds_t m_preview_left = 0;

  ButtonState m_continue_button;
  ButtonState m_back_button;
  ButtonState m_learn_button;
  ButtonState m_exit_button;  // small, beside Fullscreen

  // Above the tracks: what it's heard and played on, and the size of the piano
  DeviceStrip m_devices;
  bool m_devices_open = false;

  // What sheet music is of. Only if there's something to choose.
  ButtonState m_sheet_button;
  bool m_sheet_shown = false, m_sheet_all = false;

  // How sheet music is shown while this song is played, in a row of its
  // own, which isn't there where it can't be made at all. Its sheet came
  // with the game (for the tracks it starts with), or MuseScore makes it.
  bool m_sheet_row = false, m_sheet_bundled = false;
  bool HasSheets() const;
  ButtonState m_sheet_modes[SheetView::ModeCount];
  SheetView::Mode m_sheet_mode = SheetView::Off;
  int TracksRuleY() const;

  // Whether the piano's key combinations pause, restart and close this song
  ButtonState m_combos_button;
  bool m_combos_on = true;

  // How fast the song is played, beside the volume
  ButtonState m_slower, m_speed_box, m_faster;

  // One per mode, sets it for every track
  ButtonState m_apply_all[Track::ModeCount];

  std::string m_tooltip;

  // Tried to play a Learning track without an input device

  std::vector<TrackTile> m_track_tiles;

  SharedState m_state;
  FullscreenButton m_fullscreen;
  NetworkPanel m_network;

  // In a session: who starts the song, and who plays what. See Ensemble.
  std::string TogetherWho() const;
  std::string TogetherParts() const;
  std::string EffectOf(const TrackTile &tile) const;
  void DrawTogether(Renderer &renderer) const;
  void DrawPlayers(Renderer &renderer, const TrackTile &tile) const;
  int TogetherY() const;
  std::set<size_t> OwnPart() const;
  bool m_together_row = false;
  ButtonState m_anyone_button;

  // Host: its sheet music goes along, made first if need be
  void ShareSheet();
  bool m_sheet_sent = false;
  std::shared_ptr<SheetJob> m_sheet_job;

  // Guest: the song into My Music, unless it came with the game
  ButtonState m_keep_button;
  bool m_song_kept = false;
  std::string m_kept_message;
  HomeButton m_home_button;
  VolumeSlider m_volume;
};

#endif // __TRACKSELECTION_STATE_H
