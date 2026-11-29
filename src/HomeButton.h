// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __HOME_BUTTON_H
#define __HOME_BUTTON_H

#include "GameState.h"
#include "MenuLayout.h"
#include "Header.h"

// Small house beside the logo (or alone, while playing). It leads to
// the top of the song library, like the Home key does.
class HomeButton {
public:
  HomeButton() : m_button(Header::HomeX, Header::ButtonY, 40, Header::ButtonHeight) {
    m_button.hit = false;
  }

  HomeButton(int x, int y, int w, int h) : m_button(x, y, w, h) {
    m_button.hit = false;
  }

  void Update(const MouseInfo &mouse) { m_button.Update(mouse); }
  bool Hit() const { return m_button.hit; }
  bool Hovering() const { return m_button.hovering; }

  void Draw(Renderer &renderer) const;

  // Box of a small button in the header
  static void DrawFrame(Renderer &renderer, const ButtonState &b);

private:
  ButtonState m_button;
};

#endif // __HOME_BUTTON_H
