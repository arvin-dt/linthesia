// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __HOME_BUTTON_H
#define __HOME_BUTTON_H

#include "GameState.h"
#include "MenuLayout.h"
#include "Header.h"

// Small house at the left of the bottom row (or at the top left, while
// playing). It leads to the top of the song library, like the Home key
// does, and so does the logo.
class HomeButton {
public:
  HomeButton() : m_logo(Header::LogoX, Header::ButtonY, Header::LogoWidth, Header::ButtonHeight) {
    m_logo.hit = false;
  }

  HomeButton(int x, int y, int w, int h) : m_button(x, y, w, h) {
    m_button.hit = false;
  }

  // Before the others of the bottom row
  void PlaceAtBottom(int state_height);

  void Update(const MouseInfo &mouse) { m_button.Update(mouse); m_logo.Update(mouse); }
  bool Hit() const { return m_button.hit || m_logo.hit; }
  bool Hovering() const { return m_button.hovering || m_logo.hovering; }

  void Draw(Renderer &renderer) const;

  // Box of a small button in the header
  static void DrawFrame(Renderer &renderer, const ButtonState &b);

private:
  ButtonState m_button;

  // Nowhere, while playing
  ButtonState m_logo;
};

#endif // __HOME_BUTTON_H
