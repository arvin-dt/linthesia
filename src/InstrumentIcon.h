// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __INSTRUMENT_ICON_H
#define __INSTRUMENT_ICON_H

#include <string>

#include "MenuLayout.h"

class Renderer;
class Tga;

// A picture of each kind of instrument, from graphics/instruments.png (made
// by extra/make-instrument-icons.py). That texture is given to each.
namespace InstrumentIcon {

  // In the middle of that square, for a General MIDI program, or
  // InstrumentIdPercussion or InstrumentIdVarious
  void Draw(Renderer &renderer, const Tga *icons, int program, int x, int y, int size, SDL_Color color);

  // A button with the icon, and the name in one or two lines beside it
  void DrawButton(Renderer &renderer, const Tga *icons, const ButtonState &button, int program,
                  const std::string &name, bool chosen);
}

#endif // __INSTRUMENT_ICON_H
