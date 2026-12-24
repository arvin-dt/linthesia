// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "FullscreenButton.h"
#include "Appearance.h"
#include "CompatibleSystem.h"
#include "HomeButton.h"
#include "Renderer.h"
#include "TextWriter.h"

const int FullscreenButton::Width;
const int FullscreenButton::Height;

void FullscreenButton::Place(int x, int y) {
  m_button.x = x;
  m_button.y = y;
  m_button.w = Width;
  m_button.h = Height;
}

void FullscreenButton::PlaceInHeader(int state_width) {
  Place(state_width - Layout::ScreenMarginX - Width, 46);
}

ButtonState FullscreenButton::ExitInHeader(int state_width) {
  return ButtonState(state_width - Layout::ScreenMarginX - 2*Width - 6, 46, Width, Height);
}

void FullscreenButton::Update(const MouseInfo &mouse) {
  m_button.Update(mouse);
  if (m_button.hit)
    Compatible::SetFullscreen(!Compatible::IsFullscreen());
}

const char *FullscreenButton::Tooltip() const {
  return Compatible::IsFullscreen() ? "Leave full screen (F11)." : "Use the full screen (F11).";
}

void FullscreenButton::Draw(Renderer &renderer) const {
  renderer.ForceTexture(0);
  HomeButton::DrawFrame(renderer, m_button);
  renderer.SetColor(Appearance::Map(Renderer::ToColor(0xE0, 0xE0, 0xE0)));

  // Four corners, pointing in when that's where it leads
  const bool in = Compatible::IsFullscreen();
  const int cx = m_button.x + Width / 2, cy = m_button.y + Height / 2;

  for (int sx = -1; sx <= 1; sx += 2) {
    for (int sy = -1; sy <= 1; sy += 2) {
      // Tip of the corner, and the directions its arms go
      const int x = cx + sx * (in ? 3 : 10), y = cy + sy * (in ? 2 : 7);
      const int dx = in ? sx : -sx, dy = in ? sy : -sy;

      renderer.DrawQuad(dx > 0 ? x : x - 6, dy > 0 ? y : y - 2, 6, 2);
      renderer.DrawQuad(dx > 0 ? x : x - 2, dy > 0 ? y : y - 6, 2, 6);
    }
  }
  renderer.SetColor(White);
}
