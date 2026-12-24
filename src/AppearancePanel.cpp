// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "AppearancePanel.h"
#include "Appearance.h"
#include "Backdrop.h"
#include "FilePicker.h"
#include "Header.h"
#include "FullscreenButton.h"
#include "CompatibleSystem.h"
#include "Renderer.h"
#include "StringUtil.h"
#include "TextWriter.h"

#include <algorithm>
#include <cmath>

#include <glib.h>

using namespace std;

// Labels on the left, controls on the right
const static int PanelWidth = 340;
const static int PanelHeight = 426;
const static int PanelPadding = 14;
const static int LabelWidth = 84;
const static int ControlWidth = PanelWidth - 2*PanelPadding - LabelWidth;

const static int RowHeight = 34;

// Black to white
const static int Shades[] = { 0, 32, 64, 96, 168, 200, 232, 255 };
const static int ShadeCount = sizeof(Shades) / sizeof(Shades[0]);

const static int SwatchHues[] = { Appearance::NoHue, 0, 30, 55, 120, 180, 220, 285 };
const static int SwatchCount = sizeof(SwatchHues) / sizeof(SwatchHues[0]);

// The falling notes, and what a note hit on time bursts into
const static char *StyleKeys[4] = { "classic", "ice", "rock", "lava" };
const static char *StyleNames[4] = { "Classic", "Ice", "Rock", "Lava" };
const static char *EffectKeys[4] = { "off", "sparks", "fire", "drops" };
const static char *EffectNames[4] = { "Off", "Sparks", "Fire", "Drops" };

static SDL_Color Gray8(int v) {
  return Renderer::ToColor(v, v, v);
}

static void DrawBox(Renderer &renderer, const ButtonState &b, SDL_Color fill, SDL_Color border) {
  renderer.SetColor(border);
  renderer.DrawQuad(b.x, b.y, b.w, b.h);
  renderer.SetColor(fill);
  renderer.DrawQuad(b.x + 2, b.y + 2, b.w - 4, b.h - 4);
  renderer.SetColor(White);
}

static void DrawTextButton(Renderer &renderer, const ButtonState &b, const string &text, bool selected) {
  DrawBox(renderer, b,
          Appearance::Map(Gray8(b.hovering ? 0x70 : 0x50)),
          Appearance::Map(Gray8(selected ? 0xF0 : 0x38)));
  TextWriter writer(b.x + b.w/2, b.y + b.h/2 - 9, renderer, true, 14);
  writer << text;
}

static double LargestScale() {
  return min(4.0, Compatible::GetLargestUIScale());
}

static string Shorten(const string &s, size_t length) {
  return s.length() <= length ? s : s.substr(0, length - 2) + "..";
}

AppearancePanel::AppearancePanel() :
  m_width(0), m_height(0), m_page(0), m_list_open(false) {
}

void AppearancePanel::Resize(int width, int height) {

  m_width = width;
  m_height = height;

  const int left = Layout::ScreenMarginX;

  m_button = ButtonState(Header::ControlX(m_position, width), 12, Header::ControlWidth, 26);
  m_panel = ButtonState(width - left - PanelWidth, 44, PanelWidth, PanelHeight);

  const int x = m_panel.x + PanelPadding + LabelWidth;
  const int y = m_panel.y + PanelPadding;

  const int theme_width = (ControlWidth - 12) / 3;
  m_dark = ButtonState(x, y, theme_width, 28);
  m_light = ButtonState(x + theme_width + 6, y, theme_width, 28);
  m_system = ButtonState(x + 2*(theme_width + 6), y, theme_width, 28);

  const auto row = [&](vector<ButtonState> &buttons, int count, int row_y) {
    buttons.clear();
    const int step = ControlWidth / count;
    for (int i = 0; i < count; ++i)
      buttons.push_back(ButtonState(x + i * step, row_y, step - 4, step - 4));
  };
  row(m_shades, ShadeCount, y + 44);
  m_level_bar = ButtonState(x, y + 84, ControlWidth, 20);
  row(m_swatches, SwatchCount, y + 124);
  m_hue_bar = ButtonState(x, y + 164, ControlWidth, 20);
  m_font = ButtonState(x, y + 204, ControlWidth, 28);
  m_backdrop = ButtonState(x, y + 244, ControlWidth, 28);
  m_styles.clear();
  m_effects.clear();
  const int quarter = (ControlWidth + 4) / 4;
  for (int i = 0; i < 4; ++i) {
    m_styles.push_back(ButtonState(x + i * quarter, y + 284, quarter - 4, 28));
    m_effects.push_back(ButtonState(x + i * quarter, y + 324, quarter - 4, 28));
  }

  // Font list
  const int button_y = height - 56;
  m_prev = ButtonState(left + 24, button_y, 110, 32);
  m_next = ButtonState(left + 144, button_y, 110, 32);
  m_close = ButtonState(width - left - 134, button_y, 110, 32);

  m_default_size = ButtonState(width - left - 114, 14, 90, 28);
  m_larger = ButtonState(m_default_size.x - 44, 14, 36, 28);
  m_smaller = ButtonState(m_larger.x - 106, 14, 36, 28);

  const int columns = max(1, (width - 2*left - 48) / 300);
  const int column_width = (width - 2*left - 48) / columns;
  const int rows = max(1, (button_y - 80) / RowHeight);

  m_font_rows.clear();
  for (int c = 0; c < columns; ++c)
    for (int r = 0; r < rows; ++r)
      m_font_rows.push_back(ButtonState(left + 24 + c * column_width, 70 + r * RowHeight,
                                        column_width - 8, RowHeight - 4));

  // What can be behind the notes, in rows of four
  const int across = 4, down = static_cast<int>(Backdrop::Choices().size() + across - 1) / across;
  const int tile = min(240, (width - 2*left - 3*12) / across);
  const int tall = max(60, min(150, (height - 70 - 120) / down - 12));
  const int start = (width - across*tile - 3*12) / 2;
  m_backdrops.clear();
  for (size_t i = 0; i < Backdrop::Choices().size(); ++i)
    m_backdrops.push_back(ButtonState(start + static_cast<int>(i % across) * (tile + 12),
                                      60 + static_cast<int>(i / across) * (tall + 12), tile, tall));
  const int dim_y = height - 100;
  m_dims.clear();
  for (int i = 0; i < 3; ++i)
    m_dims.push_back(ButtonState(start + 110 + i * 112, dim_y, 106, 30));
  m_choose_picture = ButtonState(left + 64, button_y, 190, 32);  // right of Home

  if (m_list_open)
    m_page = min(m_page, PageCount() - 1);
}

int AppearancePanel::PageCount() const {
  const size_t fonts = Appearance::AvailableFonts().size();
  return static_cast<int>((fonts + PageSize() - 1) / PageSize());
}

void AppearancePanel::TurnPage(int delta) {
  m_page = max(0, min(PageCount() - 1, m_page + delta));
}

void AppearancePanel::Close() {
  // What was dragged to so far is kept
  if (m_drag != NoDrag)
    Appearance::Save();

  m_drag = NoDrag;
  m_pressed_outside = false;
  m_open = false;
  m_list_open = false;
  m_backdrop_open = false;
}

void AppearancePanel::OnEscape() {
  if (m_list_open || m_backdrop_open)
    m_list_open = m_backdrop_open = false;
  else
    Close();
}

void AppearancePanel::Update(const MouseInfo &mouse) {

  m_tooltip = "";

  if (m_list_open) {
    UpdateFontList(mouse);
    return;
  }
  if (m_backdrop_open) {
    UpdateBackdrops(mouse);
    return;
  }

  m_button.Update(mouse);
  if (m_button.hovering)
    m_tooltip = "Choose the theme, color and font.";

  if (m_open)
    UpdatePanel(mouse);
  else if (m_button.hit) {
    m_open = true;
    m_tooltip = "";

    // Not from when it was last open
    for (ButtonState *b : { &m_dark, &m_light, &m_system, &m_font, &m_backdrop, &m_level_bar, &m_hue_bar })
      b->Update(mouse);
    for (ButtonState &b : m_styles) b.Update(mouse);
    for (ButtonState &b : m_effects) b.Update(mouse);
  }
}

static int AlongBar(const ButtonState &bar, int x) {
  return max(0, min(bar.w - 1, x - bar.x));
}

void AppearancePanel::UpdatePanel(const MouseInfo &mouse) {

  // The whole click goes to closing it, so nothing below gets any of it
  m_panel.Update(mouse);
  if (mouse.newPress.left)
    m_pressed_outside = !m_panel.hovering && !m_button.hovering;

  if (m_drag == NoDrag && (m_button.hit || (m_pressed_outside && mouse.released.left))) {
    Close();
    return;
  }

  m_dark.Update(mouse);
  m_light.Update(mouse);
  m_system.Update(mouse);
  m_font.Update(mouse);
  m_backdrop.Update(mouse);
  m_level_bar.Update(mouse);
  m_hue_bar.Update(mouse);

  if (m_dark.hovering) m_tooltip = "Use the dark theme.";
  if (m_light.hovering) m_tooltip = "Use the light theme.";
  if (m_system.hovering) m_tooltip = "Light or dark, like the rest of the desktop.";
  if (m_font.hovering) m_tooltip = "Choose the text font and size.";
  if (m_level_bar.hovering) m_tooltip = "Drag to make it darker or lighter.";
  if (m_hue_bar.hovering) m_tooltip = "Drag to pick any color.";

  // Letting go of a slider elsewhere isn't a click there
  const bool can_click = (m_drag == NoDrag);

  if (can_click && (m_dark.hit || m_light.hit || m_system.hit)) {
    Appearance::SetTheme(m_system.hit ? Appearance::System : m_light.hit ? Appearance::Light : Appearance::Dark);
    Appearance::Save();
  }

  for (int i = 0; i < ShadeCount; ++i) {
    m_shades[i].Update(mouse);

    if (m_shades[i].hovering)
      m_tooltip = (Shades[i] == 0) ? "Black." : (Shades[i] == 255) ? "White." : "Use this gray.";

    if (can_click && m_shades[i].hit) {
      Appearance::SetShade(Shades[i]);
      Appearance::Save();
    }
  }

  for (int i = 0; i < SwatchCount; ++i) {
    m_swatches[i].Update(mouse);

    if (m_swatches[i].hovering)
      m_tooltip = (SwatchHues[i] == Appearance::NoHue) ? "No color." : "Use this color.";

    if (can_click && m_swatches[i].hit) {
      Appearance::SetHue(SwatchHues[i]);
      Appearance::Save();
    }
  }

  // A drag starts on the bar, but may wander off it
  if (mouse.newPress.left && m_hue_bar.hovering) m_drag = DragHue;
  if (mouse.newPress.left && m_level_bar.hovering) m_drag = DragLevel;

  if (m_drag == DragHue)
    Appearance::SetHue(AlongBar(m_hue_bar, mouse.x) * 360 / m_hue_bar.w);

  if (m_drag == DragLevel) {
    const bool light = Appearance::IsLight();
    const int lowest = Appearance::LowestLevel(light);
    const int range = Appearance::HighestLevel(light) - lowest;
    Appearance::SetLevel(lowest + static_cast<int>(lround(AlongBar(m_level_bar, mouse.x) * range / (m_level_bar.w - 1.0))));
  }

  if (m_drag != NoDrag && !mouse.held.left) {
    m_drag = NoDrag;
    Appearance::Save();
  }

  for (int i = 0; i < 4; ++i) {
    m_styles[i].Update(mouse);
    m_effects[i].Update(mouse);
    if (m_styles[i].hovering) m_tooltip = "What the falling notes look like.";
    if (m_effects[i].hovering) m_tooltip = "For a note you hit right on time.";
    if (can_click && m_styles[i].hit) {
      Appearance::SetNoteStyle(StyleKeys[i]);
      Appearance::Save();
    }
    if (can_click && m_effects[i].hit) {
      Appearance::SetHitEffect(EffectKeys[i]);
      Appearance::Save();
    }
  }

  if (m_backdrop.hovering) m_tooltip = "What is behind the falling notes.";
  if (can_click && m_backdrop.hit) {
    m_backdrop_open = true;
    m_backdrop_message.clear();
    m_tooltip = "";
    for (ButtonState &b : m_backdrops) b.Update(mouse);
    for (ButtonState &b : m_dims) b.Update(mouse);
    m_close.Update(mouse);
    m_choose_picture.Update(mouse);
    return;
  }

  if (can_click && m_font.hit) {
    m_list_open = true;
    m_tooltip = "";

    // Open on the page with the current font
    m_page = 0;
    const vector<Appearance::Font> &fonts = Appearance::AvailableFonts();
    for (size_t i = 0; i < fonts.size(); ++i)
      if (fonts[i].path == Appearance::GetFont().path)
        m_page = static_cast<int>(i / PageSize());
  }
}

void AppearancePanel::UpdateFontList(const MouseInfo &mouse) {

  m_prev.Update(mouse);
  m_next.Update(mouse);
  m_close.Update(mouse);

  if (m_prev.hit) TurnPage(-1);
  if (m_next.hit) TurnPage(1);
  if (m_close.hit) m_list_open = false;

  m_smaller.Update(mouse);
  m_larger.Update(mouse);
  m_default_size.Update(mouse);

  // The next or previous quarter
  const double scale = Compatible::GetUIScale();
  if (m_smaller.hit && scale > 1.0) SetScale(max(1.0, ceil(scale * 4 - 1) / 4));
  if (m_larger.hit && scale < LargestScale()) SetScale(min(LargestScale(), floor(scale * 4 + 1) / 4));
  if (m_default_size.hit) SetScale(0);

  const vector<Appearance::Font> &fonts = Appearance::AvailableFonts();
  for (size_t i = 0; i < m_font_rows.size(); ++i) {
    m_font_rows[i].Update(mouse);

    const size_t index = m_page * PageSize() + i;
    if (m_font_rows[i].hit && index < fonts.size()) {
      Appearance::SetFont(fonts[index]);
      Appearance::Save();
      m_list_open = false;
    }
  }
}

void AppearancePanel::UpdateBackdrops(const MouseInfo &mouse) {
  const string picture = FilePicker::TakePicture();
  if (!picture.empty()) {
    if (Backdrop::UsePicture(picture)) {
      Appearance::Save();
      m_backdrop_message.clear();
    }
    else
      m_backdrop_message = "That file couldn't be read as a picture.";
  }

  m_close.Update(mouse);
  if (m_close.hit)
    m_backdrop_open = false;

  const bool can_pick = FilePicker::Available();
  const auto pick = [&]() {
    const char *home = g_get_home_dir();
    m_backdrop_message = FilePicker::StartPicture(home ? home : "/") ? "Choose it in the other window." : "";
  };
  m_choose_picture.Update(mouse);
  if (can_pick && m_choose_picture.hit)
    pick();

  const vector<Backdrop::Choice> &choices = Backdrop::Choices();
  for (size_t i = 0; i < m_backdrops.size() && i < choices.size(); ++i) {
    m_backdrops[i].Update(mouse);
    if (!m_backdrops[i].hit)
      continue;
    if (choices[i].key == Backdrop::Picture && Appearance::GetBackdropPicture().empty()) {
      if (can_pick)
        pick();
      continue;
    }
    Appearance::SetBackdrop(choices[i].key);
    Appearance::Save();
  }

  for (int i = 0; i < 3; ++i) {
    m_dims[i].Update(mouse);
    if (m_dims[i].hit) {
      Appearance::SetBackdropDim(i);
      Appearance::Save();
    }
  }
}

void AppearancePanel::DrawBackdrops(Renderer &renderer) const {
  renderer.ForceTexture(0);
  renderer.SetColor(Appearance::Map(Gray8(0x40)));
  renderer.DrawQuad(0, 0, m_width, m_height);
  renderer.SetColor(White);

  TextWriter title(Header::TextX + 8, 16, renderer, false, Layout::TitleFontSize);
  title << "Behind the falling notes";

  // Without a way to choose a file, there's no picture to offer
  const bool can_pick = FilePicker::Available();
  const vector<Backdrop::Choice> &choices = Backdrop::Choices();
  for (size_t i = 0; i < m_backdrops.size() && i < choices.size(); ++i) {
    const ButtonState &b = m_backdrops[i];
    if (choices[i].key == Backdrop::Picture && !can_pick && Appearance::GetBackdropPicture().empty())
      continue;
    const bool chosen = choices[i].key == Appearance::GetBackdrop();
    DrawBox(renderer, b, Appearance::Map(Gray8(0x50)),
            Appearance::Map(Gray8(chosen ? 0xF0 : b.hovering ? 0xA0 : 0x38)));
    Backdrop::DrawThumbnail(renderer, choices[i].key, b.x + 3, b.y + 3, b.w - 6, b.h - 28);
    Layout::DrawFitted(renderer, choices[i].name, b.x + 4, b.x + b.w - 4, b.y + b.h - 13, 14);
  }

  TextWriter dim(m_dims[0].x - 110, m_dims[0].y + 6, renderer, false, 14);
  dim << "Dim it";
  const char *Dims[3] = { "Not at all", "A little", "A lot" };
  for (int i = 0; i < 3; ++i)
    DrawTextButton(renderer, m_dims[i], Dims[i], Appearance::GetBackdropDim() == i);

  if (can_pick)
    DrawTextButton(renderer, m_choose_picture, "Choose a picture...", false);
  DrawTextButton(renderer, m_close, "Close", false);
  Layout::DrawFitted(renderer, m_backdrop_message, m_choose_picture.x + m_choose_picture.w + 12, m_close.x - 12,
                     m_close.y + 16, 14);
}

void AppearancePanel::SetScale(double scale) {
  Compatible::SetUIScaleOverride(scale);
  Appearance::Save();

  Compatible::RequestLayout();
}

void AppearancePanel::Draw(Renderer &renderer) const {
  renderer.ForceTexture(0);
  Layout::DrawIconButton(renderer, m_button, Layout::IconTheme, "Theme", m_open);
}

static void DrawKnob(Renderer &renderer, const ButtonState &bar, int x) {
  renderer.SetColor(Appearance::Map(Gray8(0xFF)));
  renderer.DrawQuad(bar.x + x - 2, bar.y - 4, 5, bar.h + 8);
  renderer.SetColor(Appearance::Map(Gray8(0x40)));
  renderer.DrawQuad(bar.x + x - 1, bar.y - 3, 3, bar.h + 6);
}

void AppearancePanel::DrawPanel(Renderer &renderer) const {
  if (!m_open)
    return;

  renderer.ForceTexture(0);
  DrawBox(renderer, m_panel, Appearance::Map(Gray8(0x40)), Appearance::Map(Gray8(0xA0)));

  const auto label = [&](const char *text, const ButtonState &beside) {
    TextWriter writer(m_panel.x + PanelPadding, beside.y + beside.h/2 - 9, renderer, false, 14);
    writer << text;
  };
  label("Theme", m_dark);
  label("Shade", m_shades[0]);
  label("Lightness", m_level_bar);
  label("Color", m_swatches[0]);
  label("Any color", m_hue_bar);
  label("Font", m_font);
  label("Playing", m_backdrop);
  label("Notes", m_styles[0]);
  label("On time", m_effects[0]);
  for (int i = 0; i < 4; ++i) {
    DrawTextButton(renderer, m_styles[i], StyleNames[i], Appearance::GetNoteStyle() == StyleKeys[i]);
    DrawTextButton(renderer, m_effects[i], EffectNames[i], Appearance::GetHitEffect() == EffectKeys[i]);
  }

  DrawTextButton(renderer, m_dark, "Dark", Appearance::GetTheme() == Appearance::Dark);
  DrawTextButton(renderer, m_light, "Light", Appearance::GetTheme() == Appearance::Light);
  DrawTextButton(renderer, m_system, "Auto", Appearance::GetTheme() == Appearance::System);

  const auto border = [](bool selected, bool hovering) {
    return Appearance::Map(Gray8(selected ? 0xFF : hovering ? 0xA0 : 0x60));
  };

  for (int i = 0; i < ShadeCount; ++i)
    DrawBox(renderer, m_shades[i], Gray8(Shades[i]),
            border(Appearance::GetLevel() == Shades[i], m_shades[i].hovering));

  const bool light = Appearance::IsLight();
  const int lowest = Appearance::LowestLevel(light);
  const int range = Appearance::HighestLevel(light) - lowest;
  DrawBox(renderer, ButtonState(m_level_bar.x - 2, m_level_bar.y - 2, m_level_bar.w + 4, m_level_bar.h + 4),
          Gray8(lowest), border(false, m_level_bar.hovering));
  for (int x = 0; x < m_level_bar.w; ++x) {
    renderer.SetColor(Gray8(lowest + x * range / (m_level_bar.w - 1)));
    renderer.DrawQuad(m_level_bar.x + x, m_level_bar.y, 1, m_level_bar.h);
  }
  DrawKnob(renderer, m_level_bar, (Appearance::GetLevel() - lowest) * (m_level_bar.w - 1) / range);

  for (int i = 0; i < SwatchCount; ++i) {
    const bool none = (SwatchHues[i] == Appearance::NoHue);
    DrawBox(renderer, m_swatches[i], none ? Gray8(0x80) : Appearance::HueColor(SwatchHues[i]),
            border(Appearance::GetHue() == SwatchHues[i], m_swatches[i].hovering));
  }

  for (int x = 0; x < m_hue_bar.w; ++x) {
    renderer.SetColor(Appearance::HueColor(x * 360 / m_hue_bar.w));
    renderer.DrawQuad(m_hue_bar.x + x, m_hue_bar.y, 1, m_hue_bar.h);
  }
  if (Appearance::GetHue() != Appearance::NoHue)
    DrawKnob(renderer, m_hue_bar, Appearance::GetHue() * m_hue_bar.w / 360);
  renderer.SetColor(White);

  DrawTextButton(renderer, m_font, Shorten(Appearance::GetFont().name, 22), false);
  string behind = "Background";
  for (const Backdrop::Choice &choice : Backdrop::Choices())
    if (choice.key == Appearance::GetBackdrop())
      behind = choice.name + " background";
  DrawTextButton(renderer, m_backdrop, behind, false);

  Layout::DrawFitted(renderer, m_tooltip, m_panel.x + PanelPadding, m_panel.x + m_panel.w - PanelPadding,
                     m_panel.y + m_panel.h - 24, 14);
}

void AppearancePanel::DrawFontList(Renderer &renderer) const {
  if (m_backdrop_open) {
    DrawBackdrops(renderer);
    return;
  }

  renderer.ForceTexture(0);
  renderer.SetColor(Appearance::Map(Gray8(0x40)));
  renderer.DrawQuad(0, 0, m_width, m_height);
  renderer.SetColor(White);

  TextWriter title(Header::TextX + 8, 16, renderer, false, Layout::TitleFontSize);
  title << "Font and size";

  const double scale = Compatible::GetUIScale();
  const string percent = STRING(lround(scale * 100) << "%");
  TextWriter size_label(m_smaller.x - 12 - TextWriter::Width("Size", 14), 19, renderer, false, 14);
  size_label << "Size";
  TextWriter size_value((m_smaller.x + m_smaller.w + m_larger.x) / 2, 19, renderer, true, 14);
  size_value << percent;

  if (scale > 1.0)
    DrawTextButton(renderer, m_smaller, "-", false);
  if (scale < LargestScale())
    DrawTextButton(renderer, m_larger, "+", false);
  DrawTextButton(renderer, m_default_size, "Default", Compatible::GetUIScaleOverride() == 0);

  const vector<Appearance::Font> &fonts = Appearance::AvailableFonts();
  for (size_t i = 0; i < m_font_rows.size(); ++i) {

    const size_t index = m_page * PageSize() + i;
    if (index >= fonts.size())
      break;

    const ButtonState &row = m_font_rows[i];
    const Appearance::Font &f = fonts[index];
    const bool selected = (f.path == Appearance::GetFont().path);
    DrawBox(renderer, row,
            Appearance::Map(Gray8(row.hovering ? 0x70 : 0x50)),
            Appearance::Map(Gray8(selected ? 0xF0 : 0x40)));

    // Each name is a preview of its own font
    TextWriter name(row.x + 10, row.y + 5, renderer, false, 16,
                    f.path.empty() ? "Roboto-Regular.ttf" : f.path);
    name << Shorten(f.name, 28);
  }

  if (m_page > 0)
    Layout::DrawIconButton(renderer, m_prev, Layout::IconPrevious, "Previous", false);
  if (m_page + 1 < PageCount())
    Layout::DrawIconButton(renderer, m_next, Layout::IconNext, "Next", false);
  DrawTextButton(renderer, m_close, "Close", false);

  TextWriter pages(m_width / 2, m_prev.y + 7, renderer, true, 14);
  pages << STRING("Page " << (m_page + 1) << " of " << PageCount());
}
