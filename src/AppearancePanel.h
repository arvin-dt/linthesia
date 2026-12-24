// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __APPEARANCE_PANEL_H
#define __APPEARANCE_PANEL_H

#include <string>
#include <vector>

#include "GameState.h"
#include "MenuLayout.h"

class Renderer;

// A button in the header, and the panel with theme, shade, color and font it opens
class AppearancePanel {
public:
  AppearancePanel();

  // Where the button goes, see Header::ControlX
  void SetPosition(int index) { m_position = index; }

  void Resize(int width, int height);
  void Update(const MouseInfo &mouse);

  // Only the button. The panel goes on top of everything else.
  void Draw(Renderer &renderer) const;
  void DrawPanel(Renderer &renderer) const;

  // While the panel or the font list is open, nothing else should react to input
  bool IsOpen() const { return m_open || m_list_open || m_backdrop_open; }
  void Close();

  // From the font list back to the panel, or out of that
  void OnEscape();

  // The font list covers the screen
  // (and so does the chooser of what is behind the notes)
  bool IsFontListOpen() const { return m_list_open || m_backdrop_open; }
  void TurnPage(int delta);
  void DrawFontList(Renderer &renderer) const;

  const std::string &Tooltip() const { return m_tooltip; }

private:
  enum Drag { NoDrag, DragHue, DragLevel };

  void UpdatePanel(const MouseInfo &mouse);
  void UpdateFontList(const MouseInfo &mouse);
  void UpdateBackdrops(const MouseInfo &mouse);
  void DrawBackdrops(Renderer &renderer) const;
  size_t PageSize() const { return m_font_rows.size(); }
  int PageCount() const;

  ButtonState m_button;
  ButtonState m_panel;
  ButtonState m_level_bar;
  std::vector<ButtonState> m_shades;
  ButtonState m_dark;
  ButtonState m_light;
  ButtonState m_system;
  ButtonState m_font;
  ButtonState m_backdrop;
  std::vector<ButtonState> m_styles, m_effects;
  std::vector<ButtonState> m_backdrops;
  std::vector<ButtonState> m_dims;
  ButtonState m_choose_picture;
  bool m_backdrop_open = false;
  std::string m_backdrop_message;
  ButtonState m_hue_bar;
  std::vector<ButtonState> m_swatches;

  ButtonState m_prev;
  ButtonState m_next;
  ButtonState m_close;

  void SetScale(double scale);
  ButtonState m_smaller;
  ButtonState m_larger;
  ButtonState m_default_size;
  std::vector<ButtonState> m_font_rows;

  int m_width;
  int m_height;
  int m_page;
  int m_position = 1;
  bool m_open = false;
  bool m_list_open;
  bool m_pressed_outside = false;
  Drag m_drag = NoDrag;
  std::string m_tooltip;
};

#endif // __APPEARANCE_PANEL_H
