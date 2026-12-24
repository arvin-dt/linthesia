// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __FULLSCREEN_BUTTON_H
#define __FULLSCREEN_BUTTON_H

#include "GameState.h"
#include "MenuLayout.h"

// Switches between full screen and a window, like F11 does
class FullscreenButton {
public:
  const static int Width = 34;
  const static int Height = 26;

  void Place(int x, int y);

  // Below the other controls at the top right
  void PlaceInHeader(int state_width);

  // Where Exit goes, left of it in the header, and as small
  static ButtonState ExitInHeader(int state_width);

  void Update(const MouseInfo &mouse);
  void Draw(Renderer &renderer) const;

  bool Hovering() const { return m_button.hovering; }
  const char *Tooltip() const;

private:
  ButtonState m_button;
};

#endif // __FULLSCREEN_BUTTON_H
