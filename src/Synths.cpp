// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "Synths.h"

#include <algorithm>
#include <cctype>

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

  bool MakesSound(const string &input) {
    // The computer's keyboard, and ALSA's loop for other programs
    if (input == "Linthesia Keyboard" || input.compare(0, 12, "Midi Through") == 0)
      return false;
    return !IsController(input);
  }
};
