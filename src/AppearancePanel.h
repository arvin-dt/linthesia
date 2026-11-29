// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __APPEARANCE_PANEL_H
#define __APPEARANCE_PANEL_H

#include <string>
#include <vector>

#include "GameState.h"
#include "MenuLayout.h"

class Renderer;

// Light/dark, color and font controls, placed either side of the title logo
class AppearancePanel {
public:
  AppearancePanel();

  // In a row at the top right, without headings
  void SetCompact() { m_compact = true; }

  void Resize(int width, int height);
  void Update(const MouseInfo &mouse);
  void Draw(Renderer &renderer) const;

  // The font list covers the screen. While it's open nothing else should
  // react to input.
  bool IsFontListOpen() const { return m_list_open; }
  void CloseFontList() { m_list_open = false; }
  void TurnPage(int delta);
  void DrawFontList(Renderer &renderer) const;

  const std::string &Tooltip() const { return m_tooltip; }

private:
  void UpdateFontList(const MouseInfo &mouse);
  size_t PageSize() const { return m_font_rows.size(); }
  int PageCount() const;

  ButtonState m_dark;
  ButtonState m_light;
  ButtonState m_font;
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
  bool m_list_open;
  bool m_hue_dragging;
  bool m_compact = false;
  std::string m_tooltip;
};

#endif // __APPEARANCE_PANEL_H
