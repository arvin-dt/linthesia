// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "AppearancePanel.h"
#include "Appearance.h"
#include "Header.h"
#include "FullscreenButton.h"
#include "CompatibleSystem.h"
#include "Renderer.h"
#include "StringUtil.h"
#include "TextWriter.h"

#include <algorithm>
#include <cmath>

using namespace std;

// Narrow enough to fit beside the logo on an 800 wide screen
const static int PanelWidth = 126;
const static int RowHeight = 34;

const static int SwatchHues[] = { Appearance::NoHue, 0, 30, 55, 120, 180, 220, 285 };
const static int SwatchCount = sizeof(SwatchHues) / sizeof(SwatchHues[0]);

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
  m_width(0), m_height(0), m_page(0), m_list_open(false), m_hue_dragging(false) {
}

void AppearancePanel::Resize(int width, int height) {

  m_width = width;
  m_height = height;

  const int left = Layout::ScreenMarginX;
  // Below the home button
  const int top = 48;
  m_dark = ButtonState(left, top + 22, 60, 26);
  m_light = ButtonState(left + 66, top + 22, 60, 26);

  m_swatches.clear();
  for (int i = 0; i < SwatchCount; ++i)
    m_swatches.push_back(ButtonState(left + (i % 4) * 33, top + 76 + (i / 4) * 33, 27, 27));

  m_hue_bar = ButtonState(left, top + 144, PanelWidth, 18);
  m_font = ButtonState(width - left - PanelWidth, 34, PanelWidth, 26);

  if (m_compact) {
    const int x = width - left - 390;
    m_dark = ButtonState(x, 12, 60, 26);
    m_light = ButtonState(x + 66, 12, 60, 26);
    m_font = ButtonState(x + 132, 12, PanelWidth, 26);

    m_swatches.clear();
    for (int i = 0; i < SwatchCount; ++i)
      m_swatches.push_back(ButtonState(x + i * 26, 48, 22, 22));
    m_hue_bar = ButtonState(x + SwatchCount * 26 + 4, 50, 390 - SwatchCount * 26 - 4 - FullscreenButton::Width - 12, 18);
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

void AppearancePanel::Update(const MouseInfo &mouse) {

  m_tooltip = "";

  if (m_list_open) {
    UpdateFontList(mouse);
    return;
  }

  m_dark.Update(mouse);
  m_light.Update(mouse);
  m_font.Update(mouse);
  m_hue_bar.Update(mouse);

  if (m_dark.hovering) m_tooltip = "Use the dark theme.";
  if (m_light.hovering) m_tooltip = "Use the light theme.";
  if (m_font.hovering) m_tooltip = "Choose the text font and size.";
  if (m_hue_bar.hovering) m_tooltip = "Drag to pick any color.";

  if (m_dark.hit || m_light.hit) {
    Appearance::SetLight(m_light.hit);
    Appearance::Save();
  }

  for (int i = 0; i < SwatchCount; ++i) {
    m_swatches[i].Update(mouse);

    if (m_swatches[i].hovering)
      m_tooltip = (SwatchHues[i] == Appearance::NoHue) ? "Use plain gray." : "Use this color.";

    if (m_swatches[i].hit) {
      Appearance::SetHue(SwatchHues[i]);
      Appearance::Save();
    }
  }

  // A drag starts on the bar, but may wander off it
  if (m_hue_bar.hovering && mouse.newPress.left)
    m_hue_dragging = true;

  if (m_hue_dragging) {
    const int offset = max(0, min(m_hue_bar.w - 1, mouse.x - m_hue_bar.x));
    Appearance::SetHue(offset * 360 / m_hue_bar.w);

    if (!mouse.held.left) {
      m_hue_dragging = false;
      Appearance::Save();
    }
  }

  if (m_font.hit) {
    m_list_open = true;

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

void AppearancePanel::SetScale(double scale) {
  Compatible::SetUIScaleOverride(scale);
  Appearance::Save();

  Compatible::RequestLayout();
}

void AppearancePanel::Draw(Renderer &renderer) const {

  renderer.ForceTexture(0);
  renderer.SetColor(White);

  TextWriter theme(m_dark.x, m_dark.y - 22, renderer, false, 14);
  if (!m_compact) theme << "Theme";
  DrawTextButton(renderer, m_dark, "Dark", !Appearance::IsLight());
  DrawTextButton(renderer, m_light, "Light", Appearance::IsLight());

  TextWriter color(m_dark.x, m_dark.y + 32, renderer, false, 14);
  if (!m_compact) color << "Color";

  for (int i = 0; i < SwatchCount; ++i) {
    const SDL_Color fill = (SwatchHues[i] == Appearance::NoHue) ?
      Gray8(0x80) : Appearance::HueColor(SwatchHues[i]);
    const bool selected = (Appearance::GetHue() == SwatchHues[i]);
    DrawBox(renderer, m_swatches[i], fill,
            Appearance::Map(Gray8(selected ? 0xFF : (m_swatches[i].hovering ? 0xA0 : 0x38))));
  }

  for (int x = 0; x < m_hue_bar.w; ++x) {
    renderer.SetColor(Appearance::HueColor(x * 360 / m_hue_bar.w));
    renderer.DrawQuad(m_hue_bar.x + x, m_hue_bar.y, 1, m_hue_bar.h);
  }

  if (Appearance::GetHue() != Appearance::NoHue) {
    const int x = m_hue_bar.x + Appearance::GetHue() * m_hue_bar.w / 360;
    renderer.SetColor(Appearance::Map(Gray8(0xFF)));
    renderer.DrawQuad(x - 1, m_hue_bar.y - 3, 3, m_hue_bar.h + 6);
  }
  renderer.SetColor(White);

  TextWriter font(m_font.x, 12, renderer, false, 14);
  if (!m_compact) font << "Font";
  DrawTextButton(renderer, m_font, Shorten(Appearance::GetFont().name, 14), false);
}

void AppearancePanel::DrawFontList(Renderer &renderer) const {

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
                    f.path.empty() ? "FreeSans.ttf" : f.path);
    name << Shorten(f.name, 28);
  }

  if (m_page > 0)
    DrawTextButton(renderer, m_prev, "Previous", false);
  if (m_page + 1 < PageCount())
    DrawTextButton(renderer, m_next, "Next", false);
  DrawTextButton(renderer, m_close, "Close", false);

  TextWriter pages(m_width / 2, m_prev.y + 7, renderer, true, 14);
  pages << STRING("Page " << (m_page + 1) << " of " << PageCount());
}
