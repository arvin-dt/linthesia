// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "InstrumentIcon.h"
#include "Appearance.h"
#include "Renderer.h"
#include "TextWriter.h"
#include "Tga.h"
#include "libmidi/MidiUtil.h"

#include <algorithm>

using namespace std;

namespace {

  // As in the picture
  enum Kind { Grand, ElectricPiano, Harpsichord, Bells, Mallets, Organ, Pipes, Accordion,
              Harmonica, Guitar, ElectricGuitar, Bass, Violin, Cello, Strings, Choir,
              Trumpet, Sax, Flute, Synth, Drums, Note };
  const int Columns = 8, Cell = 96;

  Kind KindOf(int program) {
    if (program == InstrumentIdPercussion) return Drums;
    if (program < 0 || program > 127) return Note;
    if (program < 4) return Grand;
    if (program < 6) return ElectricPiano;
    if (program < 8) return Harpsichord;
    if (program == 8 || program == 10 || program == 14) return Bells;
    if (program < 16) return Mallets;
    if (program == 19 || program == 20) return Pipes;
    if (program == 21 || program == 23) return Accordion;
    if (program == 22) return Harmonica;
    if (program < 24) return Organ;
    if (program < 26) return Guitar;
    if (program < 32) return ElectricGuitar;
    if (program < 40) return Bass;
    if (program < 42) return Violin;
    if (program < 44) return Cello;
    if (program >= 52 && program < 55) return Choir;
    if (program < 56) return Strings;
    if (program < 64) return Trumpet;
    if (program < 72) return Sax;
    if (program < 80) return Flute;
    if (program < 104) return Synth;
    if (program < 112) return Guitar;
    if (program < 120) return Drums;
    return Note;
  }

  // Split at the space that leaves the longer line the shortest
  void Halve(const string &text, int size, string &first, string &second) {
    int best = -1;
    for (size_t i = text.find(' '); i != string::npos; i = text.find(' ', i + 1)) {
      const int longer = max(TextWriter::Width(text.substr(0, i), size), TextWriter::Width(text.substr(i + 1), size));
      if (best < 0 || longer < best) {
        best = longer;
        first = text.substr(0, i);
        second = text.substr(i + 1);
      }
    }
    if (best < 0)
      first = text;
  }
}

namespace InstrumentIcon {

  void Draw(Renderer &renderer, const Tga *icons, int program, int x, int y, int size, SDL_Color color) {
    const Kind kind = KindOf(program);
    renderer.SetColor(color);
    renderer.DrawStretchedTga(icons, x, y, size, size, kind % Columns * Cell, kind / Columns * Cell, Cell, Cell);
    renderer.SetColor(Renderer::ToColor(255, 255, 255));
  }

  void DrawButton(Renderer &renderer, const Tga *icons, const ButtonState &b, int program,
                  const string &name, bool chosen) {
    Layout::DrawButtonBox(renderer, b, chosen);

    const int icon = min(44, b.h - 8);
    Draw(renderer, icons, program, b.x + 8, b.y + (b.h - icon) / 2, icon,
         Appearance::Map(Renderer::ToColor(0xE8, 0xE8, 0xE8)));

    const int left = b.x + icon + 16, room = b.x + b.w - 6 - left;
    int size = 16;
    string first = name, second;
    while (size > 13 && TextWriter::Width(name, size) > room)
      --size;
    if (TextWriter::Width(name, size) > room) {
      size = 15;
      Halve(name, size, first, second);
      while (size > 9 && max(TextWriter::Width(first, size), TextWriter::Width(second, size)) > room)
        --size;
    }

    int y = b.y + b.h / 2 - size * 2 / 3 - (second.empty() ? 0 : size * 3 / 5);
    TextWriter writer(left, y, renderer, false, size);
    writer << first;
    if (!second.empty()) {
      TextWriter below(left, y + size * 6 / 5, renderer, false, size);
      below << second;
    }
  }
}
