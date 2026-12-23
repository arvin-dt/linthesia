// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __TRACK_TILE_H
#define __TRACK_TILE_H

#include "GameState.h"
#include "TextWriter.h"
#include "TrackProperties.h"
#include "MenuLayout.h"

#include "libmidi/Midi.h"

#include <vector>

// At least, and wider when there are few, up to the widest
const int TrackTileWidth = 336;
const int TrackTileWidestWidth = 560;
// With the name of its mode below the buttons of the modes
const int TrackTileHeight = 124;

enum TrackTileGraphic {

  GraphicLeftArrow = 0,
  GraphicRightArrow,
  GraphicColor,
  GraphicPreviewTurnOn,
  GraphicPreviewTurnOff,

  GraphicComputerPlays,
  GraphicHumanPlays,
  GraphicRetryOn,
  GraphicRetryOff,

  Graphic_COUNT
};

class TrackTile {
public:

  TrackTile(int x, int y, size_t track_id,
            Track::TrackColor color, Track::Mode mode,
            bool is_retry_on, int width = TrackTileWidth);

  void Update(const MouseInfo &translated_mouse);
  void Draw(Renderer &renderer, const Midi *midi, Tga *buttons, Tga *box, const Tga *icons) const;

  // Said below the modes instead of what's chosen, when something else
  // comes of it
  void SetEffect(const std::string &effect) { m_effect = effect; }

  // Learning waits for the notes, which an ensemble can't: not offered then
  void SetLearning(bool offered) { m_learning = offered; }
  const std::string &Effect() const { return m_effect; }

  int GetX() const {
    return m_x;
  }

  int GetY() const {
    return m_y;
  }

  int GetW() const {
    return m_w;
  }

  void SetMode(Track::Mode mode) {
    m_mode = mode;
  }

  Track::Mode GetMode() const {
    return m_mode;
  }

  Track::TrackColor GetColor() const {
    return m_color;
  }

  void SetColor(Track::TrackColor color) {
    m_color = color;
  }

  bool HitColor() const {
    return button_color.hit;
  }

  bool HitPreviewButton() const {
    return button_preview.hit;
  }

  bool IsPreviewOn() const {
    return m_preview_on;
  }

  bool IsRetryOn() const {
    return m_retry_on;
  }

  void TurnOffPreview() {
    m_preview_on = false;
  }

  size_t GetTrackId() const {
    return m_track_id;
  }

  const ButtonState WholeTile() const {
    return whole_tile;
  }

  const ButtonState ButtonPreview() const {
    return button_preview;
  }

  const ButtonState ButtonColor() const {
    return button_color;
  }

  const ButtonState ButtonRetry() const {
    return button_retry;
  }

  // One for each mode, with its icon as above all tracks. The mode hovered, or -1.
  const ButtonState ButtonMode(int mode) const {
    return button_modes[mode];
  }
  int HoveredMode() const;

  // Splitting the hands, or joining them again
  void SetSplit(bool can_split, bool is_split);

  bool HitSplit() const { return (m_can_split || m_is_split) && button_split.hit; }

  // By how much to move the split
  int SplitStep() const;

  const ButtonState ButtonSplit() const { return button_split; }
  const ButtonState ButtonSplitLower() const { return button_split_lower; }
  const ButtonState ButtonSplitHigher() const { return button_split_higher; }
  bool HasSplitButton() const { return m_can_split || m_is_split; }

  // Its instrument is a button, if it can be changed (see SongInstrument)
  void SetInstrumentChangeable(bool changeable) { m_instrument_changeable = changeable; }
  bool HitInstrument() const { return m_instrument_changeable && button_instrument.hit; }

  // A hand's, beside its instrument: whether both hands keep one together
  void SetLink(bool shown, bool linked);
  bool HitLink() const { return m_link_shown && button_link.hit; }
  const ButtonState ButtonLink() const { return button_link; }
  const ButtonState ButtonInstrument() const { return button_instrument; }

  // Over its hand, when the file doesn't say which it is
  bool HoveringGuessedHand() const { return m_hand_guessed && button_hand.hovering; }
  bool IsSplit() const { return m_is_split; }

private:
  int m_x;
  int m_y;
  int m_w;
  std::string m_effect;
  bool m_learning = true;
  bool m_hand_guessed = false;

  Track::Mode m_mode;
  Track::TrackColor m_color;

  bool m_preview_on;
  bool m_retry_on;
  bool m_can_split = false, m_is_split = false;
  bool m_instrument_changeable = false;
  bool m_link_shown = false, m_linked = false;
  ButtonState button_link;

  ButtonState whole_tile;
  ButtonState button_preview;
  ButtonState button_instrument;
  ButtonState button_hand;
  ButtonState button_color;
  ButtonState button_retry;
  ButtonState button_modes[Track::ModeCount];
  ButtonState button_split, button_split_lower, button_split_higher;

  int LookupGraphic(TrackTileGraphic graphic, bool button_hovering) const;

  // Link to the track index of the Midi object
  size_t m_track_id;
};

#endif // __TRACK_TILE_H
