// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

// MIDI on Android. For now only the game's own input, the computer's
// keyboard (or the screen's), and no output: nothing is heard. Pianos over
// USB and Bluetooth come with AMidi. Linux has ALSA's sequencer
// (MidiComm.cpp), macOS CoreMIDI (MidiCommMac.cpp).

#include <deque>
#include <mutex>
#include <string>

#include "libmidi/MidiEvent.h"
#include "libmidi/MidiUtil.h"

#include "MidiComm.h"

using namespace std;

static const char *KeyboardName = "Linthesia Keyboard";
static const int KeyboardClient = -1;

static bool emulate_kb = false;

// What's played on the keyboard, until it's read
static mutex input_mutex;
static deque<MidiEventSimple> input;

static void Queue(const MidiEventSimple &e) {
  lock_guard<mutex> lock(input_mutex);
  input.push_back(e);
}

void midiInit() {
}

void midiStop() {
}

void sendNote(const unsigned char note, bool on) {

  // velocity ~ 60 for audio preview, as with ALSA
  if (emulate_kb)
    Queue(on ? MidiEventSimple(0x90, note, 60) : MidiEventSimple(0x80, note, 0));
}

static MidiCommDescription Description(unsigned int id, const string &name, int client) {
  MidiCommDescription d;
  d.id = id;
  d.name = name;
  d.client = client;
  d.port = 0;
  return d;
}

// Midi IN Ports

MidiCommIn::MidiCommIn(unsigned int device_id) {
  m_should_reconnect = false;
  m_description = GetDeviceList()[device_id];
  Reconnect();
}

MidiCommIn::~MidiCommIn() {
  if (m_description.client == KeyboardClient)
    emulate_kb = false;
}

MidiCommDescriptionList MidiCommIn::GetDeviceList() {
  midiInit();
  return MidiCommDescriptionList(1, Description(0, KeyboardName, KeyboardClient));
}

void MidiCommIn::UpdateDeviceList() {
}

MidiEvent MidiCommIn::Read() {

  MidiEventSimple simple;
  {
    lock_guard<mutex> lock(input_mutex);
    if (input.empty())
      return MidiEvent::NullEvent();
    simple = input.front();
    input.pop_front();
  }
  return MidiEvent::Build(simple);
}

bool MidiCommIn::KeepReading() const {

  lock_guard<mutex> lock(input_mutex);
  return !input.empty();
}

void MidiCommIn::Reset() {

  lock_guard<mutex> lock(input_mutex);
  input.clear();
}

bool MidiCommIn::ShouldReconnect() const {
  return m_should_reconnect;
}

void MidiCommIn::Reconnect() {
  m_should_reconnect = false;
  if (m_description.client == KeyboardClient)
    emulate_kb = true;
}


// Midi OUT Ports: none yet

MidiCommOut::MidiCommOut(unsigned int device_id) {
  const MidiCommDescriptionList devices = GetDeviceList();
  if (device_id < devices.size())
    m_description = devices[device_id];
}

MidiCommOut::~MidiCommOut() {
}

void MidiCommOut::UpdateDeviceList() {
}

MidiCommDescriptionList MidiCommOut::GetDeviceList() {
  midiInit();
  return MidiCommDescriptionList();
}

void MidiCommOut::Write(const MidiEvent &) {
}

void MidiCommOut::Reset() {
}

void MidiCommOut::Reconnect() {
}

void MidiCommOut::Release() {
}
