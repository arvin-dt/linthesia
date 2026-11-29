// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "EnumTile.h"
#include "TextWriter.h"
#include "Renderer.h"
#include "Tga.h"

EnumTile::EnumTile(int x, int y, EnumValue &value,
                   std::string tile_title,
                   Tga *frame_graphics) : m_x(x),
                                                                m_y(y),
                                                                m_frame_graphics(frame_graphics),
                                                                m_value(value),
                                                                m_tile_title(tile_title)
{

  // Initialize the size and position of each button
  whole_tile = ButtonState(0, 0, EnumTileWidth, EnumTileHeight);
  button_mode_left = ButtonState(16, 40, 30, 28);
  button_mode_right = ButtonState(464, 40, 30, 28);
}

void EnumTile::Update(const MouseInfo &translated_mouse)
{

  // Update the mouse state of each button
  whole_tile.Update(translated_mouse);
  button_mode_left.Update(translated_mouse);
  button_mode_right.Update(translated_mouse);

  if (button_mode_left.hit)
  {
    m_value.previous();
  }
  if (button_mode_right.hit)
  {
    m_value.next();
  }
}

void EnumTile::Draw(Renderer &renderer) const
{
  renderer.SetOffset(m_x, m_y);

  const SDL_Color hover = Renderer::ToColor(0xFF, 0xFF, 0xFF);
  const SDL_Color no_hover = Renderer::ToColor(0xE0, 0xE0, 0xE0);
  renderer.SetColor(whole_tile.hovering ? hover : no_hover);
  renderer.DrawTga(m_frame_graphics, 0, 0);

  renderer.SetColor(White);

  TextWriter title(18, 13, renderer, false, 16);
  title << Text(m_tile_title, Gray);

  Layout::DrawArrowButton(renderer, button_mode_left, false);
  Layout::DrawArrowButton(renderer, button_mode_right, true);
  Layout::DrawFitted(renderer, m_value.AsText(), button_mode_left.x + button_mode_left.w + 6,
                     button_mode_right.x - 6, button_mode_left.y + button_mode_left.h / 2, 15);

  renderer.ResetOffset();
}
