// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __DEVICES_H
#define __DEVICES_H

#include <string>
#include <vector>

#include "GameState.h"
#include "Keyboard.h"
#include "MenuLayout.h"
#include "MidiComm.h"
#include "SharedState.h"

namespace Devices {

  // The output that was used the last time, or else the first one.
  // Null if there is none, or if the user turned it off.
  MidiCommOut *OpenLastOutput();

  // The input that was used the last time, null if it isn't there
  MidiCommIn *OpenLastInput();

  // Everything the strip chooses, as it was the last time
  void UseLastDevices(SharedState &state);

  // The outputs that can be chosen, and which of them is open, or -1
  MidiCommDescriptionList OutputList();
  int OpenOutput(const SharedState &state);
  // Another one, or Off past the end of the list, kept for the next time
  void ChooseOutput(SharedState &state, int index);
  // Passes the notes on, without sound of its own (Midi Through)
  bool IsSilent(const std::string &output);

  // A controller whose size is known by its name has that many keys, the
  // first time it's used: after that, what the user chooses. True if the
  // size was changed.
  bool SizeOfInput(const std::string &input);
};

// Rows of buttons above the tracks of a song: what it's heard on, what's
// played on (each device, and Off), and how many keys the piano has. Output
// plays a sample of the song, and input shows the keys that are pressed.
class DeviceStrip {
public:
  const static int RowHeight = 28, RowGap = 6, Rows = 3;
  const static int Height = Rows * RowHeight + (Rows - 1) * RowGap;
  // Labels at the left, and the buttons of the samples at the right
  const static int LabelWidth = 80, PreviewWidth = 100;
  // The widest a button of a size of the keys is
  const static int WidestKeys = 110;

  // Opens the devices that were used the last time, if the state has none
  void Open(SharedState &state);
  void Place(int left, int right, int top);

  void Update(const MouseInfo &mouse, SharedState &state, microseconds_t delta);
  void Draw(Renderer &renderer) const;

  // A sample or a test of the keys, which uses the song or the input
  bool Previewing() const { return m_sample || m_testing; }
  bool StartedPreview() const { return m_started; }
  void StopPreviews(SharedState &state);

  // Kept for the next time, and for playing
  void KeepKeyboard(SharedState &state) const;
  const KeyboardSize &Size() const { return m_size; }
  void SetSize(KeyboardSize size) { m_size = size; }

  std::string Tooltip() const { return m_tooltip; }

private:
  void PlaceChoices();

  int m_left = 0, m_right = 0, m_top = 0;
  MidiCommDescriptionList m_outputs, m_inputs;
  int m_output = -1, m_input = -1;  // in the lists, or -1 for Off
  KeyboardSize m_size;

  std::vector<ButtonState> m_output_choices, m_input_choices, m_size_choices;
#ifdef __ANDROID__
  // After the inputs: looks for a Bluetooth piano, chosen once it's found
  ButtonState m_bluetooth_button;
  int m_bluetooth_found = -1;
#endif
  ButtonState m_sample_button, m_test_button;
  bool m_sample = false, m_testing = false, m_started = false;
  microseconds_t m_sample_left = 0;
  std::string m_last_note, m_tooltip;
};

#endif // __DEVICES_H
