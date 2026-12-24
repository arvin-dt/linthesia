// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Synths.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <sstream>
#include <vector>

#include <SDL.h>

#include "libmidi/MidiEvent.h"
#include "MidiComm.h"
#include "UserSettings.h"

using namespace std;

namespace Synths {

  static string Lower(string s) {
    transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
    return s;
  }

  static bool Has(const string &name, const char *part) {
    return name.find(part) != string::npos;
  }

  bool IsController(const string &device) {
    const string name = Lower(device);
    // A socket for another device, which may make sound
    if (Has(name, "din") || Has(name, "thru") || Has(name, "through"))
      return false;
    static const char *const Controllers[] = {
      "minilab", "keylab", "keystep", "launchkey", "nanokey", "microkey", "lpk25", "mpk mini", "mpk2", "mpk25",
      "mpk49", "mpk61", "mpk88", "keystation", "oxygen", "komplete kontrol", "impact lx", "xkey", "sl mkiii",
    };
    for (const char *c : Controllers)
      if (Has(name, c))
        return true;
    return false;
  }

  int KeysOf(const string &input) {
    if (!IsController(input))
      return 0;
    const string name = Lower(input);
    // The number of keys, alone or after MPK2 (MPK225, MPK249)
    for (size_t i = 0; i < name.size(); ++i) {
      if (!isdigit(static_cast<unsigned char>(name[i])) || (i > 0 && isdigit(static_cast<unsigned char>(name[i - 1])) &&
                                                             !(i >= 4 && name.compare(i - 4, 4, "mpk2") == 0)))
        continue;
      size_t end = i;
      while (end < name.size() && isdigit(static_cast<unsigned char>(name[end])))
        ++end;
      const int n = atoi(name.substr(i, end - i).c_str());
      // KeyStep 32 and others between: the next size up
      for (const int keys : { 25, 37, 49, 61, 76, 88 })
        if (n >= keys - 7 && n <= keys)
          return keys;
    }
    // Those that come in one size
    for (const char *small : { "minilab", "mpk mini", "nanokey", "lpk25", "xkey", "launchkey mini", "keystep" })
      if (Has(name, small))
        return Has(name, "keystep") ? 37 : 25;
    return 0;
  }

  bool MakesSound(const string &input) {
    // The computer's keyboard, and ALSA's loop for other programs
    if (input == "Linthesia Keyboard" || input.compare(0, 12, "Midi Through") == 0)
      return false;
    return !IsController(input);
  }

  // Yamaha's P-155 (its manual, MIDI Data Format): 17 voices, with bank MSB 0,
  // and programs that are General MIDI's for the same instruments
  namespace P155 {
    enum Name {
      GrandPiano1, GrandPiano2, ElectricPiano1, ElectricPiano2, JazzOrgan, ChurchOrgan1, Strings1, Strings2,
      ChurchOrgan2, Harpsichord, Clavichord, Vibraphone, Choir, Guitar, WoodBass, BassCymbal, ElectricBass
    };
    // Bank LSB and program (from 0) of each
    static const int Voices[][2] = {
      { 122, 0 }, { 112, 0 }, { 122, 5 }, { 122, 4 }, { 122, 16 }, { 123, 19 }, { 122, 48 }, { 125, 49 },
      { 122, 19 }, { 122, 6 }, { 122, 7 }, { 122, 11 }, { 122, 52 }, { 122, 24 }, { 122, 32 }, { 124, 32 }, { 122, 33 },
    };

    static bool Is(const string &device) {
      const string name = Lower(device);
      // It says Digital Piano over USB, as Yamaha's other pianos do
      return Has(name, "p-155") || Has(name, "p155") || Has(name, "digital piano");
    }

    // The nearest to an instrument of General MIDI
    static Name Nearest(int program) {
      switch (program) {
        case 0: return GrandPiano1;
        case 1: case 2: case 3: return GrandPiano2;
        case 4: return ElectricPiano2;    // tines, as General MIDI's first
        case 5: return ElectricPiano1;    // FM, as its second
        case 6: return Harpsichord;
        case 7: return Clavichord;
        case 19: return ChurchOrgan1;
        case 32: return WoodBass;
        case 48: return Strings1;
        case 49: case 50: case 51: return Strings2;
        case 52: case 53: case 54: return Choir;
        case 108: case 112: case 114: return Vibraphone;
        case 109: return JazzOrgan;      // bagpipe
        case 110: return Strings1;       // fiddle
      }
      if (program < 16) return Vibraphone;           // bells and mallets
      if (program < 24) return JazzOrgan;
      if (program < 32) return Guitar;
      if (program < 40) return ElectricBass;
      if (program < 64) return Strings1;             // strings, harp, timpani, brass
      if (program < 80) return Strings2;             // reeds and pipes
      if (program < 88) return ElectricPiano1;       // synth leads
      if (program < 104) return Strings2;            // pads, effects
      if (program < 108) return Guitar;              // sitar, banjo, shamisen, koto
      if (program < 112) return Strings2;
      if (program < 120) return Vibraphone;          // percussive
      return GrandPiano1;                            // sound effects
    }
  }

  Voice For(const string &device, int channel, int program) {
    Voice v;
    v.program = program;
    // Drums keep theirs
    if (channel == 9 || program < 0 || program > 127 || !IsP155(device))
      return v;
    const int *p = P155::Voices[P155::Nearest(program)];
    v.msb = 0;
    v.lsb = p[0];
    v.program = p[1];
    return v;
  }

  // Learned P-155s, by name, one per line in the settings
  static vector<string> LearnedP155() {
    vector<string> names;
    istringstream in(UserSetting::Get(P155_DEVICES_KEY, ""));
    for (string name; getline(in, name, ';');)
      if (!name.empty())
        names.push_back(name);
    return names;
  }

  bool IsP155(const string &device) {
    if (P155::Is(device))
      return true;
    for (const string &name : LearnedP155())
      if (name == device)
        return true;
    return false;
  }

  static void LearnP155(const string &device) {
    if (device.empty() || IsP155(device) || device.find(';') != string::npos)
      return;
    string names = UserSetting::Get(P155_DEVICES_KEY, "");
    UserSetting::Set(P155_DEVICES_KEY, names + (names.empty() ? "" : ";") + device);
  }

  // Which of its voices a bank and program are, or -1
  static int P155Voice(int lsb, int program) {
    for (int v = 0; v < static_cast<int>(sizeof(P155::Voices) / sizeof(P155::Voices[0])); ++v)
      if (P155::Voices[v][0] == lsb && P155::Voices[v][1] == program)
        return v;
    return -1;
  }

  // Per input: the bank last selected, and the voice on its panel (as
  // General MIDI's, and of a P-155 which of its own)
  static map<string, int> bank_lsb, panel_voice, panel_index;
  // A voice the game showed, until the piano says so back
  static string asked_of;
  static int asked_voice = -1;
  static Uint32 asked_at = 0;

  bool Heard(const string &input, const MidiEvent &ev) {
    if (ev.Type() == MidiEventType_Controller) {
      if (ev.ControllerNumber() == 32)
        bank_lsb[input] = ev.ControllerValue();
      return false;
    }
    if (ev.Type() != MidiEventType_ProgramChange)
      return false;

    const int program = ev.ProgramNumber();
    const auto lsb = bank_lsb.find(input);
    const int voice = lsb == bank_lsb.end() ? -1 : P155Voice(lsb->second, program);
    bank_lsb.erase(input);
    if (voice >= 0)
      LearnP155(input);
    panel_voice[input] = program;
    panel_index[input] = voice;

    // The piano telling of the voice the game showed
    if (voice >= 0 && input == asked_of && voice == asked_voice && SDL_GetTicks() - asked_at < 3000) {
      asked_voice = -1;
      return false;
    }
    return true;
  }

  // The panel data of a P-155 (its manual, System Exclusive Messages):
  // F0 43 0n 7C, 00 and its length, then "CL  CLP'08", its version, the
  // settings, a check sum, F7
  const static size_t PanelHeader = 6, PanelVoiceAt = PanelHeader + 14;

  static bool IsPanelData(const unsigned char *data, size_t size) {
    static const unsigned char Model[] = { 0x43, 0x4C, 0x20, 0x20, 0x43, 0x4C, 0x50, 0x27, 0x30, 0x38 };
    if (size < PanelHeader + sizeof(Model) + 4 || data[0] != 0xF0 || data[1] != 0x43 || (data[2] & 0xF0) != 0 ||
        data[3] != 0x7C || data[4] != 0 || size != PanelHeader + data[5] + 2 || data[size - 1] != 0xF7)
      return false;
    unsigned sum = 0;
    for (size_t i = PanelHeader; i < size - 2; ++i)
      sum += data[i];
    return ((0x80 - (sum & 0x7F)) & 0x7F) == data[size - 2] && equal(Model, Model + sizeof(Model), data + PanelHeader);
  }

  void HeardSysEx(const unsigned char *data, size_t size) {
    if (!IsPanelData(data, size))
      return;
    string hex;
    char byte[4];
    for (size_t i = 0; i < size; ++i) {
      snprintf(byte, sizeof(byte), "%02X", data[i]);
      hex += byte;
    }
    UserSetting::Set(P155_PANEL_KEY, hex);
  }

  // The last panel data that was sent, or else one of a P-155 as it came
  static vector<unsigned char> PanelData() {
    vector<unsigned char> data;
    const string hex = UserSetting::Get(P155_PANEL_KEY, "");
    for (size_t i = 0; i + 1 < hex.size(); i += 2)
      data.push_back(static_cast<unsigned char>(strtol(hex.substr(i, 2).c_str(), nullptr, 16)));
    if (IsPanelData(data.data(), data.size()))
      return data;
    static const unsigned char Sample[] = {
      0xF0, 0x43, 0x00, 0x7C, 0x00, 0x31, 0x43, 0x4C, 0x20, 0x20, 0x43, 0x4C, 0x50, 0x27, 0x30, 0x38, 0x31, 0x31,
      0x66, 0x19, 0x07, 0x00, 0x01, 0x00, 0x00, 0x01, 0x01, 0x14, 0x00, 0x00, 0x0E, 0x36, 0x0A, 0x01, 0x01, 0x0A,
      0x0A, 0x01, 0x03, 0x03, 0x0E, 0x0E, 0x00, 0x00, 0x0A, 0x00, 0x02, 0x40, 0x01, 0x03, 0x78, 0x00, 0x0A, 0x7F,
      0x05, 0x67, 0xF7
    };
    return vector<unsigned char>(Sample, Sample + sizeof(Sample));
  }

  int PanelVoice(const string &input) {
    const auto v = panel_voice.find(input);
    return v == panel_voice.end() ? -1 : v->second;
  }

  void SetPanelVoice(const string &input, int program) {
    if (program < 0 || program > 127 || !IsP155(input))
      return;
    const int voice = P155::Nearest(program);
    const int *p = P155::Voices[voice];
    // It shows that one, or the piano chose this instrument itself
    const auto shown = panel_index.find(input);
    if ((shown != panel_index.end() && shown->second == voice) || PanelVoice(input) == program)
      return;

    vector<unsigned char> data = PanelData();
    data[PanelVoiceAt] = static_cast<unsigned char>(voice);
    unsigned sum = 0;
    for (size_t i = PanelHeader; i < data.size() - 2; ++i)
      sum += data[i];
    data[data.size() - 2] = static_cast<unsigned char>((0x80 - (sum & 0x7F)) & 0x7F);
    // Kept with the voice, as the piano has it now
    HeardSysEx(data.data(), data.size());

    midiSendSysEx(input, data);
    panel_voice[input] = p[1];
    panel_index[input] = voice;
    asked_of = input;
    asked_voice = voice;
    asked_at = SDL_GetTicks();
  }
};
