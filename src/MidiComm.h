// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __MIDI_COMM_H
#define __MIDI_COMM_H

#include <string>
#include <vector>
#include <queue>

#include "libmidi/MidiEvent.h"

// ALSA's client and port, or on macOS CoreMIDI's unique ID and 0
struct MidiCommDescription {

  unsigned int id;
  std::string name;

  int client;
  int port;
};

typedef std::vector<MidiCommDescription> MidiCommDescriptionList;

// Start/Stop midi services (i.e. open/close sequencer)
void midiInit();
void midiStop();

// Emulate MIDI keyboard using PC keyboard
void sendNote(const unsigned char note, bool on);

// A system exclusive message (F0 to F7) to the device of that name, as an
// output, whether or not it's the output that's chosen
void midiSendSysEx(const std::string &device, const std::vector<unsigned char> &data);

#ifdef __ANDROID__
// Android lists a Bluetooth piano only once it's opened: it's searched for
// first (MidiCommAndroid.cpp, LinthesiaActivity.java)
enum MidiBluetoothState {
  MidiBluetoothIdle, MidiBluetoothAsking, MidiBluetoothSearching, MidiBluetoothConnecting,
  MidiBluetoothNotFound, MidiBluetoothDenied, MidiBluetoothOff, MidiBluetoothNoLocation,
  MidiBluetoothUnavailable
};
void midiBluetoothSearch(bool search);
MidiBluetoothState midiBluetoothState();
// The client of the piano that was searched for and opened, once; else -1
int midiBluetoothFound();
#endif

// Once you create a MidiCommIn object.  Use the Read() function
// to grab one event at a time from the buffer.
class MidiCommIn {
public:

  // The computer's keyboard is the input
  bool IsComputerKeyboard() const { return m_description.name == "Linthesia Keyboard"; }

  // A piano, and not the computer's keyboard or ALSA's own loop
  bool IsPiano() const {
    return !IsComputerKeyboard() && m_description.name.compare(0, 12, "Midi Through") != 0;
  }

  static MidiCommDescriptionList GetDeviceList();
  static void UpdateDeviceList();

   // device_id is obtained from GetDeviceList()
  MidiCommIn(unsigned int device_id);
  ~MidiCommIn();

  MidiCommDescription GetDeviceDescription() const {
    return m_description;
  }

  // Returns the next buffered input event.  Use KeepReading() (usually in
  // a while loop) to see if you should call this function.  If called when
  // KeepReading() is false, this will throw MidiError_NoInputAvailable.
  MidiEvent Read();

  // Discard events from the input buffer
  void Reset();

  // Returns whether the input device has more buffered events.
  bool KeepReading() const;
  bool ShouldReconnect() const;
  void Reconnect();

private:
  MidiCommDescription m_description;
  bool m_should_reconnect;

};

class MidiCommOut {
public:

  static MidiCommDescriptionList GetDeviceList();
  static void UpdateDeviceList();

  // device_id is obtained from GetDeviceList()
  MidiCommOut(unsigned int device_id);
  ~MidiCommOut();

  MidiCommDescription GetDeviceDescription() const {
    return m_description;
  }

  // Send a single event out to the device.
  void Write(const MidiEvent &out);

  // Turns all notes off and resets all controllers
  void Reset();

  void Reconnect();

private:
  void Release();

  MidiCommDescription m_description;
  std::vector<std::pair<int,int> > notes_on;

};

#endif // __MIDI_COMM_H
