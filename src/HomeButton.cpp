// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "HomeButton.h"
#include "MenuLayout.h"
#include "Appearance.h"
#include "Renderer.h"
#include "TextWriter.h"

using namespace std;

static SDL_Color Shade(int v) {
  return Appearance::Map(Renderer::ToColor(v, v, v));
}

static SDL_Color Fill(const ButtonState &b) {
  return Shade(b.hovering ? 0x70 : 0x50);
}

void HomeButton::DrawFrame(Renderer &renderer, const ButtonState &b) {
  renderer.ForceTexture(0);
  renderer.SetColor(Shade(0x38));
  renderer.DrawQuad(b.x, b.y, b.w, b.h);
  renderer.SetColor(Fill(b));
  renderer.DrawQuad(b.x + 2, b.y + 2, b.w - 4, b.h - 4);

  renderer.SetColor(White);
}

void HomeButton::PlaceAtBottom(int state_height) {
  m_button = Layout::BottomLeft(0, state_height);
  m_button.x = Layout::ScreenMarginX;
  m_button.w = Layout::HomeButtonWidth;
}

void HomeButton::Draw(Renderer &renderer) const {
  const ButtonState &b = m_button;
  if (b.w == 0)
    return;
  DrawFrame(renderer, b);

  // Roof, walls and door
  const int cx = b.x + b.w / 2, cy = b.y + b.h / 2;
  renderer.SetColor(Shade(0xE0));

  vector<pair<float, float> > roof;
  roof.push_back(make_pair(float(cx), float(cy - 12)));
  roof.push_back(make_pair(float(cx + 13), float(cy)));
  roof.push_back(make_pair(float(cx - 13), float(cy)));
  renderer.DrawPolygon(roof);
  renderer.DrawQuad(cx - 9, cy, 18, 10);

  renderer.SetColor(Fill(b));
  renderer.DrawQuad(cx - 3, cy + 3, 6, 7);
  renderer.SetColor(White);
}
