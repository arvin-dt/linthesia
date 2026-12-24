// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Devices.h"
#include "Renderer.h"
#include "Synths.h"
#include "TextWriter.h"
#include "UserSettings.h"
#include "VolumeSlider.h"

#include "libmidi/Midi.h"

using namespace std;

const static string OutputKeySpecialDisabled = "[no output device]";
const static string InputKeySpecialDisabled = "[no input device]";

// Where it is in the list, or -1
static int Find(const MidiCommDescriptionList &list, const string &name);

namespace Devices {

  // Keyboards without sound are left out: they would play nothing
  static MidiCommDescriptionList Outputs() {
    MidiCommDescriptionList outputs;
    for (const MidiCommDescription &d : MidiCommOut::GetDeviceList())
      if (!Synths::IsController(d.name))
        outputs.push_back(d);
    return outputs;
  }

  // Kept as they were named before, with the spaces some ports pad them with
  static string Trimmed(string name) {
    name.erase(name.find_last_not_of(' ') + 1);
    return name;
  }

  MidiCommOut *OpenLastOutput() {
    const string last = Trimmed(UserSetting::Get(OUTPUT_DEVICE_KEY, ""));
    const MidiCommDescriptionList devices = Outputs();

    // The one used before, or else the first that makes sound: Midi
    // Through comes first, and would be silent while FluidSynth starts
    for (const MidiCommDescription &d : devices)
      if (d.name == last)
        return new MidiCommOut(d.id);
    if (last == OutputKeySpecialDisabled || devices.empty())
      return 0;
    for (const MidiCommDescription &d : devices)
      if (!IsSilent(d.name))
        return new MidiCommOut(d.id);
    return new MidiCommOut(devices[0].id);
  }

  bool SizeOfInput(const string &input) {
    const int keys = Synths::KeysOf(input);
    if (!keys || UserSetting::Get(KEYBOARD_SIZE_FOR_KEY, "") == input)
      return false;
    UserSetting::Set(KEYBOARD_SIZE_FOR_KEY, input);
    const string size = KeyboardSize(std::to_string(keys)).GetValue();
    if (UserSetting::Get(KEYBOARD_SIZE_KEY, "") == size)
      return false;
    UserSetting::Set(KEYBOARD_SIZE_KEY, size);
    return true;
  }

  bool IsSilent(const string &output) { return output.compare(0, 12, "Midi Through") == 0; }

  MidiCommDescriptionList OutputList() { return Outputs(); }

  int OpenOutput(const SharedState &state) {
    return state.midi_out ? Find(Outputs(), state.midi_out->GetDeviceDescription().name) : -1;
  }

  void ChooseOutput(SharedState &state, int index) {
    const MidiCommDescriptionList outputs = Outputs();
    if (state.midi_out)
      state.midi_out->Reset();
    delete state.midi_out;
    state.midi_out = 0;
    if (index >= 0 && index < static_cast<int>(outputs.size())) {
      state.midi_out = new MidiCommOut(outputs[index].id);
      UserSetting::Set(OUTPUT_DEVICE_KEY, outputs[index].name);
    }
    else
      UserSetting::Set(OUTPUT_DEVICE_KEY, OutputKeySpecialDisabled);
  }

  MidiCommIn *OpenLastInput() {
    const string last = Trimmed(UserSetting::Get(INPUT_DEVICE_KEY, ""));
    for (const MidiCommDescription &d : MidiCommIn::GetDeviceList()) {
      if (d.name != last)
        continue;
      try {
        return new MidiCommIn(d.id);
      }
      catch (MidiErrorCode) {
        return 0;
      }
    }
    return 0;
  }

  // Was it unplugged, or restarted, since it was opened?
  static bool IsThere(const MidiCommDescription &device, const MidiCommDescriptionList &devices) {
    for (const MidiCommDescription &d : devices)
      if (d.name == device.name && d.client == device.client && d.port == device.port)
        return true;
    return false;
  }

  // The one chosen, when it was missing and another took its place, and
  // it's plugged in again
  static bool IsBack(const MidiCommDescription &open, const string &key, const MidiCommDescriptionList &devices) {
    const string chosen = Trimmed(UserSetting::Get(key, ""));
    return open.name != chosen && Find(devices, chosen) >= 0;
  }

  void UseLastDevices(SharedState &state) {
    MidiCommOut::UpdateDeviceList();
    MidiCommIn::UpdateDeviceList();

    const MidiCommDescriptionList outputs = Outputs(), inputs = MidiCommIn::GetDeviceList();
    if (state.midi_out && (!IsThere(state.midi_out->GetDeviceDescription(), outputs) ||
                           IsBack(state.midi_out->GetDeviceDescription(), OUTPUT_DEVICE_KEY, outputs))) {
      state.midi_out->Reset();
      delete state.midi_out;
      state.midi_out = 0;
    }
    if (!state.midi_out)
      state.midi_out = OpenLastOutput();

    if (state.midi_in && (!IsThere(state.midi_in->GetDeviceDescription(), inputs) ||
                          IsBack(state.midi_in->GetDeviceDescription(), INPUT_DEVICE_KEY, inputs))) {
      delete state.midi_in;
      state.midi_in = 0;
    }
    if (!state.midi_in)
      state.midi_in = OpenLastInput();
    if (state.midi_in)
      SizeOfInput(state.midi_in->GetDeviceDescription().name);

    state.keyboard = Keyboard::GetKeyboardDefaults(KeyboardSize(UserSetting::Get(KEYBOARD_SIZE_KEY, "")));
  }
};

static int Find(const MidiCommDescriptionList &list, const string &name) {
  for (size_t i = 0; i < list.size(); ++i)
    if (list[i].name == name)
      return static_cast<int>(i);
  return -1;
}

void DeviceStrip::Open(SharedState &state) {
  // Unless it was turned off, or isn't there
  if (!state.midi_out)
    state.midi_out = Devices::OpenLastOutput();
  if (!state.midi_in)
    state.midi_in = Devices::OpenLastInput();
  if (state.midi_out)
    state.midi_out->Reset();
  if (state.midi_in) {
    state.midi_in->Reset();
    Devices::SizeOfInput(state.midi_in->GetDeviceDescription().name);
  }

  m_size = KeyboardSize(UserSetting::Get(KEYBOARD_SIZE_KEY, ""));
  m_outputs = Devices::Outputs();
  m_inputs = MidiCommIn::GetDeviceList();
  m_output = state.midi_out ? Find(m_outputs, state.midi_out->GetDeviceDescription().name) : -1;
  m_input = state.midi_in ? Find(m_inputs, state.midi_in->GetDeviceDescription().name) : -1;
  PlaceChoices();
}


void DeviceStrip::Place(int left, int right, int top) {
  m_left = left;
  m_right = right;
  m_top = top;
  PlaceChoices();
}

void DeviceStrip::PlaceChoices() {
  const int choices_left = m_left + LabelWidth, choices_right = m_right - PreviewWidth - 10;
  const int y0 = m_top, y1 = m_top + RowHeight + RowGap, y2 = m_top + 2 * (RowHeight + RowGap);
  // The devices, and Off
  m_output_choices = m_outputs.empty() ? vector<ButtonState>()
                   : Layout::ChoiceRow(m_outputs.size() + 1, choices_left, choices_right, y0, RowHeight, 170);
#ifdef __ANDROID__
  // The devices, Off, and Bluetooth
  m_input_choices = Layout::ChoiceRow(m_inputs.size() + 2, choices_left, choices_right, y1, RowHeight, 170);
  m_bluetooth_button = m_input_choices.back();
  m_input_choices.pop_back();
#else
  m_input_choices = m_inputs.empty() ? vector<ButtonState>()
                  : Layout::ChoiceRow(m_inputs.size() + 1, choices_left, choices_right, y1, RowHeight, 170);
#endif
  m_size_choices = Layout::ChoiceRow(m_size.Choices().size(), choices_left, choices_right, y2, RowHeight, WidestKeys);
  m_sample_button = ButtonState(m_right - PreviewWidth, y0, PreviewWidth, RowHeight);
  m_test_button = ButtonState(m_right - PreviewWidth, y1, PreviewWidth, RowHeight);
}

void DeviceStrip::StopPreviews(SharedState &state) {
  if ((m_sample || m_testing) && state.midi_out)
    state.midi_out->Reset();
  m_sample = m_testing = false;
  m_last_note = "";
}

void DeviceStrip::KeepKeyboard(SharedState &state) const {
  UserSetting::Set(KEYBOARD_SIZE_KEY, m_size.GetValue());
  state.keyboard = Keyboard::GetKeyboardDefaults(m_size);
}

static bool Starts(const string &name, const string &start) {
  return name.compare(0, start.size(), start) == 0;
}

// As it's shown on its button
static string Label(const MidiCommDescriptionList &list, size_t i) {
  if (i >= list.size())
    return "Off";
  return list[i].name == "Linthesia Keyboard" ? "Computer keyboard" : list[i].name;
}

// What a device is, or what Off means, below
static string ChoiceText(const MidiCommDescriptionList &list, size_t i, bool output) {
  if (i >= list.size())
    return output ? "Off: notes are shown, without sound." : "Off: play along without a piano. You Play and Learn are played for you.";
  const string &name = list[i].name;
  if (name == "Linthesia Keyboard")
    return "The computer's keyboard as a piano: its rows of letters play notes. Good for Free Play and Test keys, "
           "but You Play and Learn need a real piano.";
  if (Starts(name, "Midi Through"))
    return output ? "Midi Through passes the notes on to other programs. It makes no sound itself."
                  : "Midi Through: notes other programs send. It isn't a piano, so songs are played for you.";
  if (name == "Built-in synth")
#ifdef __APPLE__
    return "Built-in synth: piano and other instruments made by macOS, on this computer's speakers.";
#else
    return "Built-in synth: piano and other instruments, on this device's speakers or headphones.";
#endif
  if (Starts(name, "FluidSynth"))
    return "FluidSynth: piano sound made by this computer.";
  if (Starts(name, "TiMidity") || Starts(name, "Timidity"))
    return "TiMidity: sound made by this computer.";
  if (Starts(name, "PipeWire"))
    return name + ": PipeWire's MIDI bridge, which passes notes on to other programs.";
  if (!output && Synths::IsController(name))
    return name + ": play on it. It has no sound of its own, so the output plays every key, wrong ones too.";
  return output ? "Sound on " + name + "." : name + ": play on it, and Test keys shows the notes.";
}

#ifdef __ANDROID__
static string BluetoothLabel(MidiBluetoothState state) {
  switch (state) {
  case MidiBluetoothSearching: return "Searching...";
  case MidiBluetoothConnecting: return "Connecting...";
  case MidiBluetoothNotFound: return "None found";
  case MidiBluetoothDenied: return "Not allowed";
  case MidiBluetoothOff: return "Bluetooth off";
  case MidiBluetoothNoLocation: return "Location off";
  case MidiBluetoothUnavailable: return "No Bluetooth";
  default: return "Bluetooth";
  }
}

static string BluetoothText(MidiBluetoothState state) {
  switch (state) {
  case MidiBluetoothAsking:
    return "Allow Linthesia to find nearby devices, so it finds your piano.";
  case MidiBluetoothSearching:
    return "Looking for a Bluetooth MIDI piano nearby. Tap to stop.";
  case MidiBluetoothConnecting:
    return "Connecting to the piano that was found.";
  case MidiBluetoothNotFound:
    return "No Bluetooth MIDI piano answered. Turn on its Bluetooth, keep it close, then tap to look again.";
  case MidiBluetoothDenied:
    return "Linthesia isn't allowed to find nearby devices. Allow it in Settings, Apps, Linthesia, Permissions, then tap again.";
  case MidiBluetoothOff:
    return "Bluetooth is off. Turn it on, then tap to look for your piano.";
  case MidiBluetoothNoLocation:
    return "On this Android, Bluetooth devices are found only with Location on. Turn it on, then tap again.";
  case MidiBluetoothUnavailable:
    return "This device has no Bluetooth Low Energy, which Bluetooth MIDI needs.";
  default:
    return "Find a piano with Bluetooth MIDI: turn its Bluetooth on, then tap here. It's added to the inputs, and chosen.";
  }
}
#endif

void DeviceStrip::Update(const MouseInfo &mouse, SharedState &state, microseconds_t delta) {
  m_started = false;
  m_tooltip = "";

  // Plugged in, or out, meanwhile
  MidiCommOut::UpdateDeviceList();
  MidiCommIn::UpdateDeviceList();
  const MidiCommDescriptionList outputs = Devices::Outputs(), inputs = MidiCommIn::GetDeviceList();
  if (outputs.size() != m_outputs.size() || inputs.size() != m_inputs.size()) {
    const string output = m_output >= 0 ? m_outputs[m_output].name : "", input = m_input >= 0 ? m_inputs[m_input].name : "";
    m_outputs = outputs;
    m_inputs = inputs;
    m_output = output.empty() ? -1 : Find(m_outputs, output);
    m_input = input.empty() ? -1 : Find(m_inputs, input);

    // The one chosen, plugged in again, instead of what took its place
    const int chosen_output = Find(m_outputs, Devices::Trimmed(UserSetting::Get(OUTPUT_DEVICE_KEY, "")));
    const int chosen_input = Find(m_inputs, Devices::Trimmed(UserSetting::Get(INPUT_DEVICE_KEY, "")));
    if (chosen_output >= 0)
      m_output = chosen_output;
    if (chosen_input >= 0)
      m_input = chosen_input;
    PlaceChoices();
  }

  int output = m_output, input = m_input;
  bool output_chosen = false, input_chosen = false;
  for (size_t i = 0; i < m_output_choices.size(); ++i) {
    m_output_choices[i].Update(mouse);
    if (m_output_choices[i].hovering)
      m_tooltip = ChoiceText(m_outputs, i, true);
    if (m_output_choices[i].hit) {
      output = i < m_outputs.size() ? static_cast<int>(i) : -1;
      output_chosen = true;
    }
  }
  for (size_t i = 0; i < m_input_choices.size(); ++i) {
    m_input_choices[i].Update(mouse);
    if (m_input_choices[i].hovering)
      m_tooltip = ChoiceText(m_inputs, i, false);
    if (m_input_choices[i].hit) {
      input = i < m_inputs.size() ? static_cast<int>(i) : -1;
      input_chosen = true;
    }
  }
#ifdef __ANDROID__
  m_bluetooth_button.Update(mouse);
  const MidiBluetoothState bluetooth = midiBluetoothState();
  if (m_bluetooth_button.hovering)
    m_tooltip = BluetoothText(bluetooth);
  if (m_bluetooth_button.hit && bluetooth != MidiBluetoothUnavailable)
    midiBluetoothSearch(bluetooth != MidiBluetoothSearching);
  // The piano that was found, once it's listed
  const int found = midiBluetoothFound();
  if (found >= 0)
    m_bluetooth_found = found;
  for (size_t i = 0; m_bluetooth_found >= 0 && i < m_inputs.size(); ++i)
    if (m_inputs[i].client == m_bluetooth_found) {
      input = static_cast<int>(i);
      input_chosen = true;
      m_bluetooth_found = -1;
    }
#endif
  for (size_t i = 0; i < m_size_choices.size(); ++i) {
    m_size_choices[i].Update(mouse);
    if (m_size_choices[i].hovering)
      m_tooltip = "How many keys your piano has.";
    if (m_size_choices[i].hit)
      m_size.Choose(static_cast<int>(i));
  }

  // Another output
  const int open_output = state.midi_out ? Find(m_outputs, state.midi_out->GetDeviceDescription().name) : -1;
  if (output != open_output || (output < 0 && state.midi_out)) {
    StopPreviews(state);
    if (state.midi_out)
      state.midi_out->Reset();
    delete state.midi_out;
    state.midi_out = 0;
    if (output >= 0) {
      state.midi_out = new MidiCommOut(m_outputs[output].id);
      UserSetting::Set(OUTPUT_DEVICE_KEY, m_outputs[output].name);
    }
    // Only if it was chosen: a device that is missing isn't forgotten
    else if (output_chosen)
      UserSetting::Set(OUTPUT_DEVICE_KEY, OutputKeySpecialDisabled);
  }
  m_output = output;

  // Another input
  const int open_input = state.midi_in ? Find(m_inputs, state.midi_in->GetDeviceDescription().name) : -1;
  if (input != open_input || (input < 0 && state.midi_in)) {
    m_testing = false;
    m_last_note = "";
    if (state.midi_in)
      state.midi_in->Reset();
    delete state.midi_in;
    state.midi_in = 0;
    if (input >= 0) {
      try {
        state.midi_in = new MidiCommIn(m_inputs[input].id);
        UserSetting::Set(INPUT_DEVICE_KEY, m_inputs[input].name);
        // As many keys as it has, if it's known
        if (Devices::SizeOfInput(m_inputs[input].name)) {
          m_size = KeyboardSize(UserSetting::Get(KEYBOARD_SIZE_KEY, ""));
          m_tooltip = m_inputs[input].name + " has " + m_size.GetValue() + " keys.";
        }
      }
      catch (MidiErrorCode) {
        state.midi_in = 0;
        input = -1;
      }
    }
    else if (input_chosen)
      UserSetting::Set(INPUT_DEVICE_KEY, InputKeySpecialDisabled);
  }
  m_input = input;

  // A sample of the song on the output
  m_sample_button.Update(mouse);
  if (m_sample_button.hovering)
    m_tooltip = m_sample ? "Stop playing the sample." : "Play the first few seconds of the song on this device.";
  if (m_sample_button.hit && state.midi_out) {
    state.midi_out->Reset();
    m_sample = !m_sample;
    if (m_sample) {
      const microseconds_t LeadIn = 250000, LeadOut = 250000;
      state.midi->Reset(LeadIn, LeadOut);
      Synths::SendPrograms(*state.midi_out, *state.midi, state.midi->GetSongPositionInMicroseconds(),
                           [](size_t) { return true; });
      m_sample_left = SampleLength;
      m_started = true;
    }
  }
  else if (m_sample && state.midi_out) {
    for (const auto &e : state.midi->Update(delta)) {
      MidiEvent ev = e.second;
      if (ev.Type() == MidiEventType_NoteOn)
        ev.SetVelocity(VolumeSlider::Velocity(ev.NoteVelocity(), state.base_volume));
      state.midi_out->Write(ev);
    }
    m_sample_left -= delta;
    if (m_sample_left <= 0 || state.midi->IsSongOver()) {
      m_sample = false;
      state.midi_out->Reset();
    }
  }
  if (!state.midi_out)
    m_sample = false;

  // The keys that are pressed, heard on the output
  m_test_button.Update(mouse);
  if (m_test_button.hovering)
    m_tooltip = m_testing ? "Stop testing the keys." : "Press keys on your piano, and their notes show up here.";
  if (m_test_button.hit && state.midi_in) {
    m_testing = !m_testing;
    m_last_note = "";
    if (m_testing)
      m_started = true;
  }
  if (!state.midi_in)
    m_testing = false;
  if (m_testing) {
    while (state.midi_in->KeepReading()) {
      const MidiEvent ev = state.midi_in->Read();
      if (state.midi_out)
        state.midi_out->Write(ev);
      if (ev.Type() == MidiEventType_NoteOn && ev.NoteVelocity() > 0)
        m_last_note = MidiEvent::NoteName(ev.NoteNumber());
      else if ((ev.Type() == MidiEventType_NoteOff || ev.Type() == MidiEventType_NoteOn) &&
               MidiEvent::NoteName(ev.NoteNumber()) == m_last_note)
        m_last_note = "";
    }
  }
}

void DeviceStrip::Draw(Renderer &renderer) const {
  const char *labels[Rows] = { "Output", "Input", "Keys" };
  for (int i = 0; i < Rows; ++i) {
    TextWriter label(m_left, m_top + i * (RowHeight + RowGap) + RowHeight / 2 - 9, renderer, false, 15);
    label << Text(labels[i], Gray);
  }

  const int choices_left = m_left + LabelWidth, choices_right = m_right - PreviewWidth - 10;
  if (m_outputs.empty())
    Layout::DrawFitted(renderer, "No devices found", choices_left, choices_right, m_top + RowHeight / 2, 14);
  for (size_t i = 0; i < m_output_choices.size(); ++i)
    Layout::DrawChoice(renderer, m_output_choices[i], Label(m_outputs, i),
                       i < m_outputs.size() ? m_output == static_cast<int>(i) : m_output < 0);

  const int input_y = m_top + RowHeight + RowGap;
  if (m_inputs.empty())
    Layout::DrawFitted(renderer, "No devices found", choices_left, choices_right, input_y + RowHeight / 2, 14);
  for (size_t i = 0; i < m_input_choices.size(); ++i)
    Layout::DrawChoice(renderer, m_input_choices[i], Label(m_inputs, i),
                       i < m_inputs.size() ? m_input == static_cast<int>(i) : m_input < 0);
#ifdef __ANDROID__
  const MidiBluetoothState bluetooth = midiBluetoothState();
  Layout::DrawChoice(renderer, m_bluetooth_button, BluetoothLabel(bluetooth),
                     bluetooth == MidiBluetoothAsking || bluetooth == MidiBluetoothSearching ||
                     bluetooth == MidiBluetoothConnecting);
#endif

  const vector<string> sizes = m_size.Choices();
  for (size_t i = 0; i < m_size_choices.size() && i < sizes.size(); ++i)
    Layout::DrawChoice(renderer, m_size_choices[i], sizes[i], static_cast<int>(i) == m_size.Index());

  Layout::DrawTextButton(renderer, m_sample_button, m_sample ? "Stop" : "Play sample", m_sample, m_output >= 0);
  // The note that's held, while testing
  Layout::DrawTextButton(renderer, m_test_button, !m_testing ? "Test keys" : m_last_note.empty() ? "Stop" : m_last_note,
                         m_testing, m_input >= 0);
}
