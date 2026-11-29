// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "DeviceTile.h"
#include "TextWriter.h"
#include "Renderer.h"
#include "Tga.h"

DeviceTile::DeviceTile(int x, int y, int device_id, DeviceTileType type,
                       const MidiCommDescriptionList &device_list,
                       Tga *frame_graphics) :
  m_x(x),
  m_y(y),
  m_preview_on(false),
  m_device_id(device_id),
  m_device_list(device_list),
  m_tile_type(type),
  m_frame_graphics(frame_graphics) {

  // Initialize the size and position of each button
  whole_tile = ButtonState(0, 0, DeviceTileWidth, DeviceTileHeight);
  button_mode_left  = ButtonState( 16, 40, 30, 28);
  button_mode_right = ButtonState(362, 40, 30, 28);
  button_preview    = ButtonState(400, 40, 94, 28);
}

void DeviceTile::Update(const MouseInfo &translated_mouse) {

  // Update the mouse state of each button
  whole_tile.Update(translated_mouse);
  button_preview.Update(translated_mouse);
  button_mode_left.Update(translated_mouse);
  button_mode_right.Update(translated_mouse);

  if (m_device_list.size() > 0) {
    const int last_device = static_cast<int>(m_device_list.size() - 1);

    if (button_mode_left.hit) {
      if (m_device_id == -1)
        m_device_id = last_device;

      else
        --m_device_id;
    }

    if (button_mode_right.hit) {
      if (m_device_id == last_device)
        m_device_id = -1;

      else
        ++m_device_id;
    }
  }

  if (button_preview.hit)
    m_preview_on = !m_preview_on;

  // There's nothing to test
  if (!CanPreview())
    m_preview_on = false;
}

bool DeviceTile::CanPreview() const {
  return m_device_id >= 0 && m_device_id < static_cast<int>(m_device_list.size());
}

void DeviceTile::Draw(Renderer &renderer) const {

  renderer.SetOffset(m_x, m_y);

  const SDL_Color hover = Renderer::ToColor(0xFF,0xFF,0xFF);
  const SDL_Color no_hover = Renderer::ToColor(0xE0,0xE0,0xE0);
  renderer.SetColor(whole_tile.hovering ? hover : no_hover);
  renderer.DrawTga(m_frame_graphics, 0, 0);

  renderer.SetColor(White);

  const bool output = (m_tile_type == DeviceTileOutput);
  TextWriter title(18, 13, renderer, false, 16);
  title << Text(output ? "Sound output" : "Input: what you play on", Gray);

  Layout::DrawArrowButton(renderer, button_mode_left, false);
  Layout::DrawArrowButton(renderer, button_mode_right, true);
  Layout::DrawTextButton(renderer, button_preview,
                         m_preview_on ? "Stop" : output ? "Play sample" : "Test keys",
                         m_preview_on, CanPreview());

  // A -1 for device_id means "disabled"
  string text;
  if (m_device_list.size() == 0)
    text = "No devices found";
  else if (CanPreview())
    text = m_device_list[m_device_id].name;
  else
    text = output ? "Off (notes are shown, without sound)" : "Off (play along without a score)";

  Layout::DrawFitted(renderer, text, button_mode_left.x + button_mode_left.w + 6, button_mode_right.x - 6,
                     button_mode_left.y + button_mode_left.h / 2, 15);

  renderer.ResetOffset();
}

void DeviceTile::ReplaceDeviceList(const MidiCommDescriptionList &device_list)
{
  if (m_device_id != -1)
  {
      // Try to find currently selected device amoung devices in the new list
      std::string current_name = m_device_list[m_device_id].name;
      int device_id = 0;
      bool replaced = false;
      int size = device_list.size();
      for (; device_id < size; device_id++)
      {
        std::string iter_name = device_list[device_id].name;
        if (current_name == iter_name)
        {
          // Found device
          m_device_id = device_id;
          replaced = true;
          break;
        }
      }
      // The selected device was removed
      if (!replaced)
        m_device_id = -1;
  }
  m_device_list = device_list;
}

