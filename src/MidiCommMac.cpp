// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

// MIDI through CoreMIDI, on macOS. Linux has ALSA's sequencer (MidiComm.cpp).
//
// Devices are CoreMIDI's sources (inputs) and destinations (outputs), known by
// their unique ID, kept in MidiCommDescription::client. Two more are the
// game's own: the computer's keyboard, an input, and since macOS has no synth
// that's a MIDI destination, its General MIDI one (DLSMusicDevice) as an output.

#include <atomic>
#include <deque>
#include <iostream>
#include <mutex>
#include <string>

#include <AudioToolbox/AudioToolbox.h>
#include <CoreMIDI/CoreMIDI.h>

#include "libmidi/MidiEvent.h"
#include "libmidi/MidiUtil.h"

#include "MidiComm.h"
#include "Synths.h"

// MIDIInputPortCreate and MIDIReceived are deprecated since macOS 11, for
// MIDI 2.0's, but are there and work, also on older ones
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

using namespace std;

static const char *KeyboardName = "Linthesia Keyboard";
static const char *SynthName = "Built-in synth";
static const int KeyboardClient = -1, SynthClient = -2;

static bool midi_initiated = false;
static MIDIClientRef midi_client = 0;
static MIDIPortRef in_port = 0, out_port = 0;
static AudioUnit synth = 0, speaker = 0;

// The metronome plays from its own thread
static mutex output_mutex;

// What's played, from CoreMIDI's thread and the computer's keyboard, until it's read
static mutex input_mutex;
static deque<MidiEventSimple> input;
static atomic<bool> emulate_kb(false), devices_added(false);

static string StringProperty(MIDIObjectRef object, CFStringRef property) {
  CFStringRef value = 0;
  if (MIDIObjectGetStringProperty(object, property, &value) != noErr || !value)
    return "";
  char text[256] = "";
  CFStringGetCString(value, text, sizeof(text), kCFStringEncodingUTF8);
  CFRelease(value);
  return text;
}

static int UniqueId(MIDIObjectRef object) {
  SInt32 id = 0;
  MIDIObjectGetIntegerProperty(object, kMIDIPropertyUniqueID, &id);
  return id;
}

static MIDIEndpointRef Endpoint(int unique_id) {
  MIDIObjectRef object = 0;
  MIDIObjectType type;
  if (MIDIObjectFindByUniqueID(unique_id, &object, &type) != noErr)
    return 0;
  return static_cast<MIDIEndpointRef>(object);
}

static void Queue(const MidiEventSimple &e) {
  lock_guard<mutex> lock(input_mutex);
  input.push_back(e);
}

// Notes, programs and bank selects, as with ALSA. A packet may hold several messages,
// and running status.
static void ReadPackets(const MIDIPacketList *list, void *, void *) {
  const MIDIPacket *packet = &list->packet[0];
  for (UInt32 p = 0; p < list->numPackets; ++p, packet = MIDIPacketNext(packet)) {
    unsigned char status = 0;
    for (UInt16 i = 0; i < packet->length;) {
      const unsigned char b = packet->data[i];
      if (b >= 0xF8) {               // real time, between anything
        ++i;
        continue;
      }
      if (b == 0xF0) {               // system exclusive, to its end
        const UInt16 start = i;
        while (i < packet->length && packet->data[i] != 0xF7)
          ++i;
        // A piano's panel data, if it's whole
        if (i < packet->length)
          Synths::HeardSysEx(packet->data + start, i - start + 1);
        ++i;
        status = 0;
        continue;
      }
      if (b & 0x80) {
        status = b;
        ++i;
      }
      if (!status) {                 // data without a status
        ++i;
        continue;
      }

      const unsigned char type = status & 0xF0;
      const int size = (type == 0xC0 || type == 0xD0 || status == 0xF1 || status == 0xF3) ? 1
                     : (status == 0xF6 || status == 0xF7) ? 0 : 2;
      if (i + size > packet->length)
        break;
      const unsigned char b1 = size > 0 ? packet->data[i] : 0, b2 = size > 1 ? packet->data[i + 1] : 0;
      i += size;

      if (type == 0x90)
        Queue(MidiEventSimple(status, b1, b2));
      else if (type == 0x80)
        Queue(MidiEventSimple(status, b1, 0));
      else if (type == 0xC0)
        Queue(MidiEventSimple(status, b1, 0));
      // Bank selects, for which voice a piano chose with a program
      else if (type == 0xB0 && (b1 == 0 || b1 == 32))
        Queue(MidiEventSimple(status, b1, b2));
      if (status >= 0xF0)
        status = 0;
    }
  }
}

// A device plugged in
static void Notified(const MIDINotification *message, void *) {
  if (message->messageID == kMIDIMsgObjectAdded)
    devices_added = true;
}

static bool OpenSynth() {
  AudioComponentDescription d = {};
  d.componentManufacturer = kAudioUnitManufacturer_Apple;

  d.componentType = kAudioUnitType_MusicDevice;
  d.componentSubType = kAudioUnitSubType_DLSSynth;
  AudioComponent c = AudioComponentFindNext(0, &d);
  if (!c || AudioComponentInstanceNew(c, &synth) != noErr)
    return false;

  d.componentType = kAudioUnitType_Output;
  d.componentSubType = kAudioUnitSubType_DefaultOutput;
  c = AudioComponentFindNext(0, &d);
  if (!c || AudioComponentInstanceNew(c, &speaker) != noErr) {
    AudioComponentInstanceDispose(synth);
    synth = 0;
    return false;
  }

  AudioUnitConnection link = { synth, 0, 0 };
  if (AudioUnitSetProperty(speaker, kAudioUnitProperty_MakeConnection, kAudioUnitScope_Input, 0, &link, sizeof(link)) != noErr ||
      AudioUnitInitialize(synth) != noErr || AudioUnitInitialize(speaker) != noErr ||
      AudioOutputUnitStart(speaker) != noErr) {
    AudioComponentInstanceDispose(speaker);
    AudioComponentInstanceDispose(synth);
    synth = speaker = 0;
    return false;
  }
  return true;
}

static void CloseSynth() {
  if (speaker) {
    AudioOutputUnitStop(speaker);
    AudioComponentInstanceDispose(speaker);
  }
  if (synth)
    AudioComponentInstanceDispose(synth);
  synth = speaker = 0;
}

void midiInit() {

  if (midi_initiated)
    return;
  midi_initiated = true;

  // The tests have no MIDI, and no sound
  const char *none = getenv("LINTHESIA_NO_MIDI");
  if (none && *none)
    return;

  if (MIDIClientCreate(CFSTR("Linthesia"), Notified, 0, &midi_client) != noErr ||
      MIDIInputPortCreate(midi_client, CFSTR("Linthesia Input"), ReadPackets, 0, &in_port) != noErr ||
      MIDIOutputPortCreate(midi_client, CFSTR("Linthesia Output"), &out_port) != noErr) {
    cout << "WARNING :: could not open CoreMIDI. Only the built-in synth is there." << endl;
    if (midi_client)
      MIDIClientDispose(midi_client);
    midi_client = in_port = out_port = 0;
  }

  if (!OpenSynth())
    cout << "WARNING :: could not open the built-in synth" << endl;
}

void midiStop() {

  lock_guard<mutex> lock(output_mutex);
  CloseSynth();
  if (midi_client)
    MIDIClientDispose(midi_client);
  midi_client = in_port = out_port = 0;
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

static void Endpoints(bool sources, MidiCommDescriptionList &devices) {
  if (!midi_client)
    return;
  const ItemCount count = sources ? MIDIGetNumberOfSources() : MIDIGetNumberOfDestinations();
  for (ItemCount i = 0; i < count; ++i) {
    const MIDIEndpointRef e = sources ? MIDIGetSource(i) : MIDIGetDestination(i);
    // The name with its device's, as Audio MIDI Setup shows it
    string name = StringProperty(e, kMIDIPropertyDisplayName);
    if (name.empty())
      name = StringProperty(e, kMIDIPropertyName);
    name.erase(name.find_last_not_of(' ') + 1);
    if (!e || name.empty())
      continue;
    devices.push_back(Description(devices.size(), name, UniqueId(e)));
  }
}

// Midi IN Ports

static bool built_input_list = false;
static MidiCommDescriptionList in_list(MidiCommIn::GetDeviceList());

MidiCommIn::MidiCommIn(unsigned int device_id) {
  m_should_reconnect = false;
  m_description = GetDeviceList()[device_id];
  Reconnect();
}

MidiCommIn::~MidiCommIn() {

  if (m_description.client == KeyboardClient)
    emulate_kb = false;
  else if (MIDIEndpointRef e = Endpoint(m_description.client))
    MIDIPortDisconnectSource(in_port, e);
}

MidiCommDescriptionList MidiCommIn::GetDeviceList() {

  if (built_input_list)
    return in_list;

  built_input_list = true;
  midiInit();
  MidiCommDescriptionList devices;
  if (!midi_client && !synth)
    return devices;

  devices.push_back(Description(0, KeyboardName, KeyboardClient));
  Endpoints(true, devices);
  return devices;
}

void MidiCommIn::UpdateDeviceList()
{
  built_input_list = false;
  in_list = MidiCommIn::GetDeviceList();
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

  return m_should_reconnect || devices_added;
}

void MidiCommIn::Reconnect() {
  // A device keeps its unique ID when it's plugged in again
  m_should_reconnect = devices_added = false;
  if (m_description.client == KeyboardClient) {
    emulate_kb = true;
    return;
  }

  // Not twice, if it's still connected
  const MIDIEndpointRef e = Endpoint(m_description.client);
  if (e)
    MIDIPortDisconnectSource(in_port, e);
  if (!e || MIDIPortConnectSource(in_port, e, 0) != noErr)
    cout << "[WARNING] Input, cannot connect from '" << m_description.name << "'" << endl;
}


// Midi OUT Ports

static bool built_output_list = false;
static MidiCommDescriptionList out_list(MidiCommOut::GetDeviceList());

MidiCommOut::MidiCommOut(unsigned int device_id) {

  m_description = GetDeviceList()[device_id];
  if (m_description.client != SynthClient && !Endpoint(m_description.client))
    cout << "[WARNING] Output, cannot connect to '" << m_description.name << "'" << endl;
}

MidiCommOut::~MidiCommOut() {
}

void MidiCommOut::UpdateDeviceList()
{
  built_output_list = false;
  out_list = MidiCommOut::GetDeviceList();
}

MidiCommDescriptionList MidiCommOut::GetDeviceList() {

  if (built_output_list)
    return out_list;

  built_output_list = true;
  midiInit();
  MidiCommDescriptionList devices;

  // First, so that it's the one used until another is chosen
  if (synth)
    devices.push_back(Description(0, SynthName, SynthClient));
  Endpoints(false, devices);
  return devices;
}

// Called with output_mutex held
static void Send(const MidiCommDescription &to, unsigned char status, unsigned char b1, unsigned char b2) {
  if (to.client == SynthClient) {
    if (synth)
      MusicDeviceMIDIEvent(synth, status, b1, b2, 0);
    return;
  }

  const MIDIEndpointRef e = Endpoint(to.client);
  if (!e || !out_port)
    return;
  Byte buffer[64];
  MIDIPacketList *list = reinterpret_cast<MIDIPacketList *>(buffer);
  MIDIPacket *packet = MIDIPacketListInit(list);
  const Byte data[3] = { status, b1, b2 };
  const ByteCount size = (status & 0xF0) == 0xC0 ? 2 : 3;
  packet = MIDIPacketListAdd(list, sizeof(buffer), packet, 0, size, data);
  if (packet)
    MIDISend(out_port, e, list);
}

void midiSendSysEx(const string &device, const vector<unsigned char> &data) {
  MidiCommDescriptionList outputs;
  Endpoints(false, outputs);

  lock_guard<mutex> lock(output_mutex);
  for (const MidiCommDescription &d : outputs) {
    const MIDIEndpointRef e = d.name == device ? Endpoint(d.client) : 0;
    if (!e || !out_port || data.empty() || data.size() > 200)
      continue;
    Byte buffer[256];
    MIDIPacketList *list = reinterpret_cast<MIDIPacketList *>(buffer);
    MIDIPacket *packet = MIDIPacketListInit(list);
    packet = MIDIPacketListAdd(list, sizeof(buffer), packet, 0, data.size(), data.data());
    if (packet)
      MIDISend(out_port, e, list);
    return;
  }
}

void MidiCommOut::Write(const MidiEvent &out) {

  lock_guard<mutex> lock(output_mutex);

  switch (out.Type()) {
  case MidiEventType_NoteOn: {
    const int ch = out.Channel(), note = out.NoteNumber();
    Send(m_description, 0x90 | (ch & 0x0F), note, out.NoteVelocity());

    // save for reset
    notes_on.push_back(pair<int,int>(ch, note));
    break;
  }

  case MidiEventType_NoteOff: {
    const int ch = out.Channel(), note = out.NoteNumber();
    Send(m_description, 0x80 | (ch & 0x0F), note, out.NoteVelocity());

    // remove from reset
    const pair<int,int> p(ch, note);
    for (vector<pair<int,int> >::iterator i = notes_on.begin(); i != notes_on.end(); ++i) {
      if (*i == p) {
        notes_on.erase(i);
        break;
      }
    }
    break;
  }

  case MidiEventType_ProgramChange: {
    // With the bank of the device's own voice, if it has them
    const int ch = out.Channel() & 0x0F;
    const Synths::Voice voice = Synths::For(m_description.name, ch, out.ProgramNumber());
    if (voice.msb >= 0) {
      Send(m_description, 0xB0 | ch, 0, voice.msb);
      Send(m_description, 0xB0 | ch, 32, voice.lsb);
    }
    Send(m_description, 0xC0 | ch, voice.program, 0);
    break;
  }

  // Unknown type, do nothing
  default:
    break;
  }
}

void MidiCommOut::Reset() {

  lock_guard<mutex> lock(output_mutex);

  // Note-Off to every open note
  for (const pair<int,int> &n : notes_on)
    Send(m_description, 0x80 | (n.first & 0x0F), n.second, 0);
  notes_on.clear();
}

void MidiCommOut::Reconnect() {
  // Nothing to connect: each note is sent to the device by its ID
}
