// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __TITLE_STATE_H
#define __TITLE_STATE_H

#include "SharedState.h"
#include "GameState.h"
#include "HomeButton.h"
#include "FullscreenButton.h"
#include "MenuLayout.h"
#include "libmidi/MidiTypes.h"
#include "DeviceTile.h"
#include "StringTile.h"
#include "EnumTile.h"
#include "AppearancePanel.h"
#include "ProfilePanel.h"


// class Midi;
// class MidiCommOut;
// class Tga;

class TitleState : public GameState {
public:

  // You can pass 0 in for state.midi_out to have the title
  // screen pick a device for you.
  TitleState(const SharedState &state) :
    m_state(state),
    m_output_tile(0),
    m_input_tile(0),
    m_keyboard_size_tile(nullptr),
    m_file_tile(0),
    m_skip_next_mouse_up(false) {
  }

  // The output that was used the last time, or else the first one.
  // Null if there is none, or if the user turned it off.
  static MidiCommOut *OpenLastOutput();

  // The input that was used the last time, null if it isn't there
  static MidiCommIn *OpenLastInput();

  // Everything this screen chooses, as it was the last time
  static void UseLastDevices(SharedState &state);

  ~TitleState();

protected:
  virtual void Init();
  virtual void Update();
  virtual void Resize();
  virtual void Draw(Renderer &renderer) const;

private:
  void PlayDevicePreview(microseconds_t delta_microseconds);

  KeyboardSize m_keyboard_size;

  ButtonState m_continue_button;
  ButtonState m_learn_button;
  ButtonState m_back_button;
  ButtonState m_exit_button;

  SharedState m_state;
  FullscreenButton m_fullscreen;
  HomeButton m_home_button;

  std::string m_last_input_note_name;
  std::string m_tooltip;

  DeviceTile *m_output_tile;
  DeviceTile *m_input_tile;

  EnumTile *m_keyboard_size_tile;
  StringTile *m_file_tile;

  AppearancePanel m_appearance;
  ProfilePanel m_profile;

  bool m_skip_next_mouse_up;

  // How much of the sample is left to play
  microseconds_t m_sample_left = 0;
};

#endif // __TITLE_STATE_H
