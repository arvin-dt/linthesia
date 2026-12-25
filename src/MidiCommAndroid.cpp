// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

// MIDI on Android, through AMidi (Android 10). Linux has ALSA's sequencer
// (MidiComm.cpp), macOS CoreMIDI (MidiCommMac.cpp).
//
// Java's MidiManager lists and opens devices (LinthesiaActivity.java): a
// device's output ports are inputs here, its input ports outputs. A device is
// known by MidiManager's id, kept in MidiCommDescription::client, and the
// port's number in port; plugged in again, it has another id. Opening is
// asynchronous: notes sent before are dropped, and a thread reads the open
// input ports, since AMidi only polls. The computer's keyboard (or the
// screen's) is one more input. Android has no synth of its own that's a MIDI
// device, so the game has one (BuiltInSynth.cpp), the first output.

#include <atomic>
#include <chrono>
#include <deque>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <amidi/AMidi.h>
#include <jni.h>

#include <SDL.h>

#include "libmidi/MidiEvent.h"
#include "libmidi/MidiUtil.h"

#include "BuiltInSynth.h"
#include "MidiComm.h"
#include "MenuLayout.h"
#include "Synths.h"

using namespace std;

static const char *KeyboardName = "Linthesia Keyboard";
static const char *SynthName = "Built-in synth";
static const int KeyboardClient = -1, SynthClient = -2;
// In the APK's assets, beside its license (extra/android.sh)
static const char *Soundfont = "soundfonts/GeneralUser-GS.sf2";

static atomic<bool> emulate_kb(false);

// What's played, on a device or the keyboard, until it's read
static mutex input_mutex;
static deque<MidiEventSimple> input;

static void Queue(const MidiEventSimple &e) {
  lock_guard<mutex> lock(input_mutex);
  input.push_back(e);
}

// Java's side

static bool midi_initiated = false;
static jclass activity = 0;
static jmethodID java_stop = 0, java_ports = 0, java_open = 0, java_close = 0, java_bluetooth = 0;

// Set from Android's main thread: plugged in or out
static atomic<bool> devices_changed(true), devices_added(false);
static atomic<int> bluetooth_state(MidiBluetoothIdle), bluetooth_found(-1);

// Devices and the ports in use, guarded by ports_mutex; the metronome plays
// from its own thread, the reader reads from its own
struct InPort {
  int device, port;
  int users;
  AMidiOutputPort *amidi;
  unsigned char status;   // running status
};

struct OutPort {
  int device, port;
  int users;
  AMidiInputPort *amidi;
};

static mutex ports_mutex;
static map<int, AMidiDevice *> devices;   // opened, by id
static map<int, bool> requested;          // asked of Java, not opened yet
static vector<InPort> in_ports;
static vector<OutPort> out_ports;
// System exclusive messages for a port that's being opened, by device and port
static map<pair<int, int>, vector<uint8_t> > waiting;

static thread reader;
static atomic<bool> reading(false);

static JNIEnv *Env() {
  return static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv());
}

static bool Failed(JNIEnv *env) {
  if (!env->ExceptionCheck())
    return false;
  env->ExceptionDescribe();
  env->ExceptionClear();
  return true;
}

// Asks Java to open a device, unless it's open or asked for
// Called with ports_mutex held
static void Request(int device) {
  if (!activity || devices.count(device) || requested.count(device))
    return;
  requested[device] = true;
  JNIEnv *env = Env();
  env->CallStaticVoidMethod(activity, java_open, static_cast<jint>(device));
  Failed(env);
}

// The ports of a device that's open, once they're wanted
// Called with ports_mutex held
static void OpenPorts() {
  for (InPort &p : in_ports) {
    if (p.amidi || !devices.count(p.device))
      continue;
    if (AMidiOutputPort_open(devices[p.device], p.port, &p.amidi) != AMEDIA_OK) {
      p.amidi = 0;
      cout << "[WARNING] Input, cannot open port " << p.port << " of device " << p.device << endl;
    }
  }
  for (OutPort &p : out_ports) {
    if (p.amidi || !devices.count(p.device))
      continue;
    if (AMidiInputPort_open(devices[p.device], p.port, &p.amidi) != AMEDIA_OK) {
      p.amidi = 0;
      cout << "[WARNING] Output, cannot open port " << p.port << " of device " << p.device << endl;
      continue;
    }
    const auto w = waiting.find(make_pair(p.device, p.port));
    if (w != waiting.end()) {
      AMidiInputPort_send(p.amidi, w->second.data(), w->second.size());
      waiting.erase(w);
    }
  }
}

// The ports of a device that's gone, or of all of them
// Called with ports_mutex held
static void ClosePorts(int device, bool all) {
  for (InPort &p : in_ports)
    if (p.amidi && (all || p.device == device)) {
      AMidiOutputPort_close(p.amidi);
      p.amidi = 0;
    }
  for (OutPort &p : out_ports)
    if (p.amidi && (all || p.device == device)) {
      AMidiInputPort_close(p.amidi);
      p.amidi = 0;
    }
}

extern "C" {

JNIEXPORT void JNICALL Java_com_github_linthesia_LinthesiaActivity_setBottomInset(JNIEnv *, jclass, jint px) {
  Layout::SetBottomInset(static_cast<int>(px));
}

JNIEXPORT void JNICALL Java_com_github_linthesia_LinthesiaActivity_midiChanged(JNIEnv *, jclass) {
  devices_changed = true;
  devices_added = true;
}

JNIEXPORT void JNICALL Java_com_github_linthesia_LinthesiaActivity_midiOpened(JNIEnv *env, jclass, jint id, jobject device) {
  lock_guard<mutex> lock(ports_mutex);
  requested.erase(id);
  AMidiDevice *amidi = 0;
  if (devices.count(id) || AMidiDevice_fromJava(env, device, &amidi) != AMEDIA_OK)
    return;
  devices[id] = amidi;
  OpenPorts();
}

JNIEXPORT void JNICALL Java_com_github_linthesia_LinthesiaActivity_midiBluetoothState(JNIEnv *, jclass, jint state, jint id) {
  bluetooth_state = state;
  if (id >= 0)
    bluetooth_found = id;
}

// Before Java closes it
JNIEXPORT void JNICALL Java_com_github_linthesia_LinthesiaActivity_midiRemoved(JNIEnv *, jclass, jint id) {
  devices_changed = true;
  lock_guard<mutex> lock(ports_mutex);
  requested.erase(id);
  ClosePorts(id, false);
  if (devices.count(id)) {
    AMidiDevice_release(devices[id]);
    devices.erase(id);
  }
}

}

// Only notes and programs, as with ALSA. A message may hold several, and
// running status.
static void Parse(const unsigned char *data, size_t size, unsigned char &status) {
  for (size_t i = 0; i < size;) {
    const unsigned char b = data[i];
    if (b >= 0xF8) {               // real time, between anything
      ++i;
      continue;
    }
    if (b == 0xF0) {               // system exclusive, to its end
      const size_t start = i;
      while (i < size && data[i] != 0xF7)
        ++i;
      // A piano's panel data, if it's whole
      if (i < size)
        Synths::HeardSysEx(data + start, i - start + 1);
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
    const size_t length = (type == 0xC0 || type == 0xD0 || status == 0xF1 || status == 0xF3) ? 1
                        : (status == 0xF6 || status == 0xF7) ? 0 : 2;
    if (i + length > size)
      break;
    const unsigned char b1 = length > 0 ? data[i] : 0, b2 = length > 1 ? data[i + 1] : 0;
    i += length;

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

// AMidi has no callback: the open input ports are polled
static void Read() {
  // The most Android sends at once
  unsigned char buffer[1024];
  while (reading) {
    bool received = false;
    {
      lock_guard<mutex> lock(ports_mutex);
      for (InPort &p : in_ports) {
        int32_t opcode;
        size_t size;
        int64_t timestamp;
        while (p.amidi && AMidiOutputPort_receive(p.amidi, &opcode, buffer, sizeof(buffer), &size, &timestamp) > 0) {
          received = true;
          if (opcode == AMIDI_OPCODE_DATA)
            Parse(buffer, size, p.status);
        }
      }
    }
    if (!received)
      this_thread::sleep_for(chrono::milliseconds(1));
  }
}

void midiInit() {

  if (midi_initiated)
    return;
  midi_initiated = true;

  if (!BuiltInSynth::Start(Soundfont))
    cout << "WARNING :: no built-in synth" << endl;

  JNIEnv *env = Env();
  jobject object = env ? static_cast<jobject>(SDL_AndroidGetActivity()) : 0;
  if (!object) {
    cout << "WARNING :: no activity, no MIDI devices" << endl;
    return;
  }
  jclass c = env->GetObjectClass(object);
  env->DeleteLocalRef(object);
  jmethodID start = env->GetStaticMethodID(c, "midiStart", "()Z");
  java_stop = env->GetStaticMethodID(c, "midiStop", "()V");
  java_ports = env->GetStaticMethodID(c, "midiPorts", "(Z)[Ljava/lang/String;");
  java_open = env->GetStaticMethodID(c, "midiOpen", "(I)V");
  java_close = env->GetStaticMethodID(c, "midiClose", "(I)V");
  java_bluetooth = env->GetStaticMethodID(c, "midiBluetooth", "(Z)V");
  if (Failed(env) || !start || !java_stop || !java_ports || !java_open || !java_close) {
    cout << "WARNING :: the activity has no MIDI" << endl;
    env->DeleteLocalRef(c);
    return;
  }

  const bool there = env->CallStaticBooleanMethod(c, start);
  if (Failed(env) || !there) {
    cout << "WARNING :: no MIDI on this device" << endl;
    env->DeleteLocalRef(c);
    return;
  }
  activity = static_cast<jclass>(env->NewGlobalRef(c));
  env->DeleteLocalRef(c);
  if (!java_bluetooth)
    bluetooth_state = MidiBluetoothUnavailable;

  reading = true;
  reader = thread(Read);
}

void midiStop() {

  BuiltInSynth::Stop();
  if (reading) {
    reading = false;
    reader.join();
  }
  if (!activity)
    return;

  {
    lock_guard<mutex> lock(ports_mutex);
    ClosePorts(0, true);
    for (const pair<const int, AMidiDevice *> &d : devices)
      AMidiDevice_release(d.second);
    devices.clear();
    requested.clear();
  }

  JNIEnv *env = Env();
  env->CallStaticVoidMethod(activity, java_stop);
  Failed(env);
  env->DeleteGlobalRef(activity);
  activity = 0;
}

void midiBluetoothSearch(bool search) {
  midiInit();
  if (!activity || !java_bluetooth)
    return;
  JNIEnv *env = Env();
  env->CallStaticVoidMethod(activity, java_bluetooth, static_cast<jboolean>(search));
  Failed(env);
}

MidiBluetoothState midiBluetoothState() {
  return activity && java_bluetooth ? static_cast<MidiBluetoothState>(bluetooth_state.load()) : MidiBluetoothUnavailable;
}

int midiBluetoothFound() {
  return bluetooth_found.exchange(-1);
}

void sendNote(const unsigned char note, bool on) {

  // velocity ~ 60 for audio preview, as with ALSA
  if (emulate_kb)
    Queue(on ? MidiEventSimple(0x90, note, 60) : MidiEventSimple(0x80, note, 0));
}

static MidiCommDescription Description(unsigned int id, const string &name, int client, int port) {
  MidiCommDescription d;
  d.id = id;
  d.name = name;
  d.client = client;
  d.port = port;
  return d;
}

// Java's list of ports, after the keyboard's, if any
static void Ports(bool inputs, MidiCommDescriptionList &list) {
  if (!activity)
    return;
  JNIEnv *env = Env();
  jobjectArray ports = static_cast<jobjectArray>(env->CallStaticObjectMethod(activity, java_ports, static_cast<jboolean>(inputs)));
  if (Failed(env) || !ports)
    return;

  const jsize count = env->GetArrayLength(ports);
  for (jsize i = 0; i < count; ++i) {
    jstring s = static_cast<jstring>(env->GetObjectArrayElement(ports, i));
    const char *text = env->GetStringUTFChars(s, 0);
    const string line(text);
    env->ReleaseStringUTFChars(s, text);
    env->DeleteLocalRef(s);

    const size_t tab1 = line.find('\t'), tab2 = line.find('\t', tab1 + 1);
    if (tab1 == string::npos || tab2 == string::npos)
      continue;
    const int device = atoi(line.substr(0, tab1).c_str()), port = atoi(line.substr(tab1 + 1, tab2 - tab1 - 1).c_str());
    list.push_back(Description(list.size(), line.substr(tab2 + 1), device, port));
  }
  env->DeleteLocalRef(ports);
}

// Lists are made again only when something was plugged in or out: they're
// asked for at every frame of the devices' panel
static MidiCommDescriptionList in_list, out_list;
static bool in_listed = false, out_listed = false;

static void Relist() {
  if (devices_changed.exchange(false))
    in_listed = out_listed = false;
}

// The same device and port, or, plugged in again, one of the same name
static bool Refind(MidiCommDescription &d, const MidiCommDescriptionList &list) {
  for (const MidiCommDescription &l : list)
    if (l.client == d.client && l.port == d.port) {
      d = l;
      return true;
    }
  for (const MidiCommDescription &l : list)
    if (l.name == d.name) {
      d = l;
      return true;
    }
  return false;
}

// Midi IN Ports

MidiCommIn::MidiCommIn(unsigned int device_id) {
  m_should_reconnect = false;
  const MidiCommDescriptionList devices = GetDeviceList();
  if (device_id >= devices.size())
    throw MidiError_MM_BadDeviceID;
  m_description = devices[device_id];
  if (m_description.client == KeyboardClient) {
    emulate_kb = true;
    return;
  }

  lock_guard<mutex> lock(ports_mutex);
  for (InPort &p : in_ports)
    if (p.device == m_description.client && p.port == m_description.port) {
      ++p.users;
      return;
    }
  in_ports.push_back({ m_description.client, m_description.port, 1, 0, 0 });
  OpenPorts();
  Request(m_description.client);
}

static void UnuseIn(const MidiCommDescription &d) {
  lock_guard<mutex> lock(ports_mutex);
  for (vector<InPort>::iterator p = in_ports.begin(); p != in_ports.end(); ++p)
    if (p->device == d.client && p->port == d.port) {
      if (--p->users > 0)
        return;
      if (p->amidi)
        AMidiOutputPort_close(p->amidi);
      in_ports.erase(p);
      return;
    }
}

MidiCommIn::~MidiCommIn() {
  if (m_description.client == KeyboardClient)
    emulate_kb = false;
  else
    UnuseIn(m_description);
}

MidiCommDescriptionList MidiCommIn::GetDeviceList() {
  midiInit();
  Relist();
  if (in_listed)
    return in_list;

  in_listed = true;
  in_list = MidiCommDescriptionList(1, Description(0, KeyboardName, KeyboardClient, 0));
  Ports(true, in_list);
  return in_list;
}

void MidiCommIn::UpdateDeviceList() {
  // Unless nothing changed
  GetDeviceList();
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
  m_should_reconnect = devices_added = false;
  if (m_description.client == KeyboardClient) {
    emulate_kb = true;
    return;
  }

  // Plugged in again, it has another id
  MidiCommDescription d = m_description;
  if (!Refind(d, GetDeviceList())) {
    cout << "[WARNING] Input, cannot connect from '" << m_description.name << "'" << endl;
    return;
  }
  if (d.client == m_description.client && d.port == m_description.port) {
    lock_guard<mutex> lock(ports_mutex);
    Request(d.client);
    return;
  }

  UnuseIn(m_description);
  m_description = d;
  lock_guard<mutex> lock(ports_mutex);
  in_ports.push_back({ d.client, d.port, 1, 0, 0 });
  OpenPorts();
  Request(d.client);
}


// Midi OUT Ports

static void UseOut(const MidiCommDescription &d) {
  if (d.client == SynthClient)
    return;
  lock_guard<mutex> lock(ports_mutex);
  for (OutPort &p : out_ports)
    if (p.device == d.client && p.port == d.port) {
      ++p.users;
      return;
    }
  out_ports.push_back({ d.client, d.port, 1, 0 });
  OpenPorts();
  Request(d.client);
}

static void UnuseOut(const MidiCommDescription &d) {
  if (d.client == SynthClient)
    return;
  lock_guard<mutex> lock(ports_mutex);
  for (vector<OutPort>::iterator p = out_ports.begin(); p != out_ports.end(); ++p)
    if (p->device == d.client && p->port == d.port) {
      if (--p->users > 0)
        return;
      if (p->amidi)
        AMidiInputPort_close(p->amidi);
      out_ports.erase(p);
      return;
    }
}

MidiCommOut::MidiCommOut(unsigned int device_id) {
  const MidiCommDescriptionList devices = GetDeviceList();
  if (device_id >= devices.size())
    throw MidiError_MM_BadDeviceID;
  m_description = devices[device_id];
  UseOut(m_description);
}

MidiCommOut::~MidiCommOut() {
  Release();
}

void MidiCommOut::UpdateDeviceList() {
  // Unless nothing changed
  GetDeviceList();
}

MidiCommDescriptionList MidiCommOut::GetDeviceList() {
  midiInit();
  Relist();
  if (out_listed)
    return out_list;

  out_listed = true;
  out_list.clear();
  if (BuiltInSynth::Started())
    out_list.push_back(Description(0, SynthName, SynthClient, 0));
  Ports(false, out_list);
  return out_list;
}

static void Send(const MidiCommDescription &to, unsigned char status, unsigned char b1, unsigned char b2) {
  if (to.client == SynthClient) {
    BuiltInSynth::Send(status, b1, b2);
    return;
  }
  lock_guard<mutex> lock(ports_mutex);
  for (OutPort &p : out_ports)
    if (p.device == to.client && p.port == to.port) {
      if (p.amidi) {
        const uint8_t data[3] = { status, b1, b2 };
        AMidiInputPort_send(p.amidi, data, (status & 0xF0) == 0xC0 ? 2 : 3);
      }
      return;
    }
}

void midiSendSysEx(const string &device, const vector<unsigned char> &data) {
  for (const MidiCommDescription &d : MidiCommOut::GetDeviceList()) {
    if (d.name != device || d.client == SynthClient || data.empty())
      continue;
    lock_guard<mutex> lock(ports_mutex);
    for (OutPort &p : out_ports)
      if (p.device == d.client && p.port == d.port && p.amidi) {
        AMidiInputPort_send(p.amidi, data.data(), data.size());
        return;
      }
    // Opened for it, and kept open: sent once it is
    bool listed = false;
    for (OutPort &p : out_ports)
      listed |= p.device == d.client && p.port == d.port;
    if (!listed)
      out_ports.push_back({ d.client, d.port, 1, 0 });
    waiting[make_pair(d.client, d.port)] = data;
    OpenPorts();
    Request(d.client);
    return;
  }
}

void MidiCommOut::Write(const MidiEvent &out) {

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

  // Note-Off to every open note
  for (const pair<int,int> &n : notes_on)
    Send(m_description, 0x80 | (n.first & 0x0F), n.second, 0);
  notes_on.clear();
}

void MidiCommOut::Reconnect() {

  if (m_description.client == SynthClient)
    return;
  // Plugged in again, it has another id
  MidiCommDescription d = m_description;
  if (!Refind(d, GetDeviceList())) {
    cout << "[WARNING] Output, cannot connect to '" << m_description.name << "'" << endl;
    return;
  }
  if (d.client == m_description.client && d.port == m_description.port) {
    lock_guard<mutex> lock(ports_mutex);
    Request(d.client);
    return;
  }
  Release();
  m_description = d;
  UseOut(m_description);
}

void MidiCommOut::Release() {
  UnuseOut(m_description);
}
