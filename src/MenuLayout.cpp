// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "MenuLayout.h"
#include "TextWriter.h"
#include "Renderer.h"
#include "Appearance.h"
#include "Version.h"

#include <cmath>

using namespace std;

namespace Layout {
  static int s_bottom_inset = 0;
  int BottomInset() { return s_bottom_inset; }
  void SetBottomInset(int px) { s_bottom_inset = px; }
}

namespace Layout {

  void DrawTitle(Renderer &renderer, const string &title) {

    TextWriter title_writer(ScreenMarginX, ScreenMarginY - TitleFontSize - 10,
                            renderer, false, TitleFontSize);
    title_writer << title;
  }

  void DrawSubTitle(Renderer &renderer, const string &title) {

    TextWriter title_writer(ScreenMarginX, ScreenMarginY * 2 - TitleFontSize - 10,
                            renderer, false, TitleFontSize);
    title_writer << title;
  }

  void DrawHorizontalRule(Renderer &renderer, int state_width, int y) {

    renderer.SetColor(Appearance::Map(Renderer::ToColor(0x50, 0x50, 0x50)));
    renderer.DrawQuad(ScreenMarginX, y - 1, state_width - 2*ScreenMarginX, 3);
    renderer.SetColor(White);
  }

  ButtonState BottomLeft(int index, int state_height) {
    // The whole bottom row lifts above Android's gesture zone together (0 elsewhere)
    return ButtonState(ScreenMarginX + HomeButtonWidth + BottomButtonGap + index * (BottomButtonWidth + BottomButtonGap),
                       state_height - BottomInset() - ScreenMarginY/2 - BottomButtonHeight/2,
                       BottomButtonWidth, BottomButtonHeight);
  }

  vector<ButtonState> ChoiceRow(size_t count, int left, int right, int y, int height, int widest) {
    vector<ButtonState> row;
    if (count == 0)
      return row;
    const int gap = 6, n = static_cast<int>(count);
    const int width = min(widest, (right - left - (n - 1) * gap) / n);
    for (int i = 0; i < n; ++i)
      row.push_back(ButtonState(left + i * (width + gap), y, width, height));
    return row;
  }

  void DrawChoice(Renderer &renderer, const ButtonState &b, const string &text, bool chosen) {
    int size = 14;
    DrawTextButton(renderer, b, Fit(text, b.w - 8, size, 9), chosen);
  }

  void DrawVersion(Renderer &renderer, int state_width, int state_height) {
    // Capitals, but the commit as git writes it
    string version = "LINTHESIA " + LinthesiaVersionString;
    for (char &c : version)
      c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
    const string text = version + "  " + LINTHESIA_COMMIT;
    const int size = 10;
    TextWriter line(state_width - ScreenMarginX - TextWriter::Width(text, size), state_height - 18, renderer, false, size);
    line << Text(text, Gray);
  }

  ButtonState BottomRight(int index, int state_width, int state_height) {
    ButtonState b = BottomLeft(0, state_height);
    b.x = state_width - ScreenMarginX - BottomButtonWidth - index * (BottomButtonWidth + BottomButtonGap);
    return b;
  }

  void DrawFitted(Renderer &renderer, const string &text, int left, int right, int middle_y, int size, bool on_color) {
    while (size > 9 && TextWriter::Width(text, size) > right - left)
      --size;

    TextWriter writer((left + right) / 2, middle_y - size * 2 / 3, renderer, true, size);
    if (on_color)
      writer.keep_colors() << Text(text, White);
    else
      writer << text;
  }

  void DrawLabel(Renderer &renderer, const string &text, int x, int text_y, int size) {
    if (text.empty())
      return;

    const unsigned char back = Appearance::IsLight() ? 0xFF : 0x00;
    const unsigned char front = 0xFF - back;
    renderer.ForceTexture(0);
    renderer.SetColor(back, back, back);
    renderer.DrawQuad(x, 12, TextWriter::Width(text, size) + 2*LabelPadding, 26);
    renderer.SetColor(White);

    TextWriter writer(x + LabelPadding, text_y, renderer, false, size);
    writer.keep_colors() << Text(text, Renderer::ToColor(front, front, front));
  }

  string Fit(const string &text, int width, int &size, int smallest) {
    while (size > smallest && TextWriter::Width(text, size) > width)
      --size;
    if (TextWriter::Width(text, size) <= width)
      return text;

    // Whole characters, which may be several bytes
    string shorter = text;
    while (!shorter.empty() && TextWriter::Width(shorter + "..", size) > width) {
      while (shorter.size() > 1 && (static_cast<unsigned char>(shorter[shorter.size() - 1]) & 0xC0) == 0x80)
        shorter.erase(shorter.size() - 1);
      shorter.erase(shorter.size() - 1);
    }
    return shorter + "..";
  }

  static SDL_Color Shade(int v) {
    return Appearance::Map(Renderer::ToColor(v, v, v));
  }

  void DrawFocus(Renderer &renderer, int x, int y, int w, int h, int line) {
    renderer.ForceTexture(0);
    renderer.SetColor(0xFC, 0xAF, 0x3E);
    renderer.DrawQuad(x, y, w, line);
    renderer.DrawQuad(x, y + h - line, w, line);
    renderer.DrawQuad(x, y, line, h);
    renderer.DrawQuad(x + w - line, y, line, h);
    renderer.SetColor(White);
  }

  void DrawButtonBox(Renderer &renderer, const ButtonState &b, bool selected, bool enabled) {
    renderer.ForceTexture(0);
    renderer.SetColor(Shade(selected ? 0xF0 : enabled ? 0x38 : 0x40));
    renderer.DrawQuad(b.x, b.y, b.w, b.h);
    renderer.SetColor(Shade(!enabled ? 0x48 : b.hovering ? 0x70 : 0x50));
    renderer.DrawQuad(b.x + 2, b.y + 2, b.w - 4, b.h - 4);
    renderer.SetColor(White);
  }

  void DrawTextButton(Renderer &renderer, const ButtonState &b, const string &text, bool selected, bool enabled) {
    DrawButtonBox(renderer, b, selected, enabled);

    int size = 14;
    while (size > 9 && TextWriter::Width(text, size) > b.w - 8)
      --size;

    TextWriter writer(b.x + b.w/2, b.y + b.h/2 - size * 2 / 3, renderer, true, size);
    if (enabled)
      writer << text;
    else
      writer << Text(text, Renderer::ToColor(0x78, 0x78, 0x78));
  }

  typedef vector<pair<float, float> > Points;

  // Of a circle, or of an arc of it, from one angle to another (in degrees, counterclockwise from the right)
  static Points Arc(float cx, float cy, float rx, float ry, float from = 0, float to = 360, bool center = false) {
    Points p;
    if (center)
      p.push_back(make_pair(cx, cy));
    const int steps = 24;
    for (int i = 0; i <= steps; ++i) {
      const float a = (from + (to - from) * i / steps) * static_cast<float>(M_PI) / 180;
      p.push_back(make_pair(cx + rx * cos(a), cy - ry * sin(a)));
    }
    return p;
  }

  // About 16 x 16 around the middle. Cut is the color of the button behind it.
  static void DrawIcon(Renderer &renderer, Icon icon, float cx, float cy, SDL_Color ink, SDL_Color cut) {
    renderer.ForceTexture(0);
    renderer.SetColor(ink);
    switch (icon) {
    case IconBack:
      renderer.DrawPolygon({ { cx - 7, cy }, { cx - 1, cy - 6 }, { cx - 1, cy + 6 } });
      renderer.DrawQuad(int(cx) - 1, int(cy) - 2, 8, 4);
      break;
    case IconPrevious:
      renderer.DrawPolygon({ { cx + 4, cy - 6 }, { cx - 5, cy }, { cx + 4, cy + 6 } });
      break;
    case IconNext:
      renderer.DrawPolygon({ { cx - 4, cy - 6 }, { cx + 5, cy }, { cx - 4, cy + 6 } });
      break;
    case IconPlay:
      renderer.DrawPolygon({ { cx - 5, cy - 7 }, { cx + 7, cy }, { cx - 5, cy + 7 } });
      break;
    case IconExit:
      // A door, and the way out of it
      renderer.DrawQuad(int(cx) - 8, int(cy) - 7, 2, 14);
      renderer.DrawQuad(int(cx) - 8, int(cy) - 7, 8, 2);
      renderer.DrawQuad(int(cx) - 8, int(cy) + 5, 8, 2);
      renderer.DrawQuad(int(cx) - 3, int(cy) - 1, 6, 3);
      renderer.DrawPolygon({ { cx + 3, cy - 4.5f }, { cx + 8, cy + 0.5f }, { cx + 3, cy + 5.5f } });
      break;
    case IconHelp: {
      // A question mark, cut out of a circle
      renderer.DrawPolygon(Arc(cx, cy, 8, 8));
      renderer.SetColor(cut);
      const Points a = Arc(cx, cy - 2.5f, 3.8f, 3.6f, 200, -60), b = Arc(cx, cy - 2.5f, 1.9f, 1.7f, 200, -60);
      for (size_t i = 0; i + 1 < a.size(); ++i)
        renderer.DrawPolygon({ a[i], a[i + 1], b[i + 1], b[i] });
      renderer.DrawQuad(int(cx) - 1, int(cy), 2, 2);
      renderer.DrawQuad(int(cx) - 1, int(cy) + 3, 2, 2);
      break;
    }
    case IconProgress:
      renderer.DrawQuad(int(cx) - 7, int(cy) + 1, 4, 6);
      renderer.DrawQuad(int(cx) - 2, int(cy) - 3, 4, 10);
      renderer.DrawQuad(int(cx) + 3, int(cy) - 7, 4, 14);
      break;
    case IconSong:
      renderer.DrawPolygon(Arc(cx - 2, cy + 4, 4.5f, 3.2f));
      renderer.DrawQuad(int(cx) + 1, int(cy) - 7, 2, 11);
      renderer.DrawPolygon({ { cx + 3, cy - 7 }, { cx + 7, cy - 3 }, { cx + 7, cy }, { cx + 3, cy - 4 } });
      break;
    case IconSearch:
      renderer.DrawPolygon(Arc(cx - 2, cy - 2, 6, 6));
      renderer.DrawPolygon({ { cx + 1, cy + 3 }, { cx + 3, cy + 1 }, { cx + 8, cy + 6 }, { cx + 6, cy + 8 } });
      renderer.SetColor(cut);
      renderer.DrawPolygon(Arc(cx - 2, cy - 2, 3.8f, 3.8f));
      break;
    case IconRetry: {
      // A circle that comes back to its start, with the head of an arrow there
      const float outer = 7, inner = 4.8f;
      const Points a = Arc(cx, cy, outer, outer, 60, 330), b = Arc(cx, cy, inner, inner, 60, 330);
      for (size_t i = 0; i + 1 < a.size(); ++i)
        renderer.DrawPolygon({ a[i], a[i + 1], b[i + 1], b[i] });
      const float r = (outer + inner) / 2, t = 60 * static_cast<float>(M_PI) / 180;
      const float px = cx + r * cos(t), py = cy - r * sin(t);
      // Along the circle, the way it goes back (clockwise), and across it
      const float dx = sin(t), dy = cos(t), nx = cos(t), ny = -sin(t);
      renderer.DrawPolygon({ { px + 4 * dx, py + 4 * dy }, { px + 4 * nx, py + 4 * ny }, { px - 4 * nx, py - 4 * ny } });
      break;
    }
    case IconTheme:
      // Light and dark
      renderer.DrawPolygon(Arc(cx, cy, 8, 8));
      renderer.SetColor(cut);
      renderer.DrawPolygon(Arc(cx, cy, 5.5f, 5.5f, -90, 90, true));
      break;
    case IconProfile:
      renderer.DrawPolygon(Arc(cx, cy - 3, 3.8f, 3.8f));
      renderer.DrawPolygon(Arc(cx, cy + 8, 7, 6, 0, 180));
      break;
    case IconTracks:
      for (int i = 0; i < 3; ++i) {
        renderer.DrawQuad(int(cx) - 8, int(cy) - 6 + i * 5, 2, 2);
        renderer.DrawQuad(int(cx) - 4, int(cy) - 6 + i * 5, 12, 2);
      }
      break;
    case IconKeys:
      // White keys, and the black ones between them
      renderer.DrawQuad(int(cx) - 8, int(cy) - 6, 16, 12);
      renderer.SetColor(cut);
      for (int i = 1; i < 4; ++i)
        renderer.DrawQuad(int(cx) - 8 + i * 4, int(cy) - 6, 1, 12);
      for (int i = 0; i < 3; ++i)
        renderer.DrawQuad(int(cx) - 6 + i * 4, int(cy) - 6, 3, 7);
      break;
    case IconLearn:
      // An open book
      renderer.DrawPolygon({ { cx - 8, cy - 5 }, { cx - 1, cy - 3 }, { cx - 1, cy + 7 }, { cx - 8, cy + 5 } });
      renderer.DrawPolygon({ { cx + 1, cy - 3 }, { cx + 8, cy - 5 }, { cx + 8, cy + 5 }, { cx + 1, cy + 7 } });
      break;
    case IconPlaylist:
      // Lines of a list, and a note at the end of the last one
      for (int i = 0; i < 3; ++i)
        renderer.DrawQuad(int(cx) - 8, int(cy) - 6 + i * 5, i < 2 ? 11 : 7, 2);
      renderer.DrawPolygon(Arc(cx + 3, cy + 5, 3, 2.3f));
      renderer.DrawQuad(int(cx) + 4, int(cy) - 6, 2, 11);
      renderer.DrawPolygon({ { cx + 6, cy - 6 }, { cx + 9, cy - 4 }, { cx + 9, cy - 2 }, { cx + 6, cy - 4 } });
      break;
    case IconNetwork: {
      // Waves going out from a dot, as of Wi-Fi
      renderer.DrawPolygon(Arc(cx, cy + 5, 1.8f, 1.8f));
      for (int i = 1; i <= 3; ++i) {
        const float outer = 2.2f + i * 3.4f, inner = outer - 2;
        const Points a = Arc(cx, cy + 5, outer, outer, 45, 135), b = Arc(cx, cy + 5, inner, inner, 45, 135);
        for (size_t j = 0; j + 1 < a.size(); ++j)
          renderer.DrawPolygon({ a[j], a[j + 1], b[j + 1], b[j] });
      }
      break;
    }
    case IconShare: {
      // Three dots, one joined to the others
      const Points a = Arc(cx + 5, cy - 5, 3, 3), b = Arc(cx - 5, cy, 3, 3), c = Arc(cx + 5, cy + 5, 3, 3);
      renderer.DrawPolygon({ { cx + 4, cy - 6.5f }, { cx + 6, cy - 3.5f }, { cx - 4, cy + 1.5f }, { cx - 6, cy - 1.5f } });
      renderer.DrawPolygon({ { cx - 6, cy + 1.5f }, { cx - 4, cy - 1.5f }, { cx + 6, cy + 3.5f }, { cx + 4, cy + 6.5f } });
      renderer.DrawPolygon(a);
      renderer.DrawPolygon(b);
      renderer.DrawPolygon(c);
      break;
    }
    case IconTogether:
      // Two people, one behind the other
      renderer.DrawPolygon(Arc(cx + 3.5f, cy - 4, 2.8f, 2.8f));
      renderer.DrawPolygon(Arc(cx + 3.5f, cy + 5, 5, 5, 0, 180));
      renderer.SetColor(cut);
      renderer.DrawPolygon(Arc(cx - 3, cy - 2, 4, 4));
      renderer.DrawPolygon(Arc(cx - 3, cy + 8, 6.3f, 6.3f, 0, 180));
      renderer.SetColor(ink);
      renderer.DrawPolygon(Arc(cx - 3, cy - 2, 3, 3));
      renderer.DrawPolygon(Arc(cx - 3, cy + 8, 5.3f, 5.3f, 0, 180));
      break;
    case IconLinked:
    case IconUnlinked: {
      // Two links of a chain, through each other, or apart
      const float apart = icon == IconLinked ? 3.5f : 5.5f, rx = icon == IconLinked ? 5.5f : 4.5f;
      for (float x : { cx - apart, cx + apart }) {
        renderer.SetColor(ink);
        renderer.DrawPolygon(Arc(x, cy, rx, 4));
        renderer.SetColor(cut);
        renderer.DrawPolygon(Arc(x, cy, rx - 2, 2));
      }
      // The first one in front of the second, where they cross
      if (icon == IconLinked) {
        renderer.SetColor(ink);
        renderer.DrawQuad(int(cx), int(cy) - 4, 2, 2);
      }
      break;
    }
    case NoIcon:
      break;
    }
    renderer.SetColor(White);
  }

  void DrawIconButton(Renderer &renderer, const ButtonState &b, Icon icon, const string &text, bool selected, bool enabled) {
    DrawButtonBox(renderer, b, selected, enabled);

    const SDL_Color ink = enabled ? Shade(0xD8) : Renderer::ToColor(0x78, 0x78, 0x78);
    const SDL_Color cut = Shade(!enabled ? 0x48 : b.hovering ? 0x70 : 0x50);
    const float cy = b.y + b.h / 2.0f;
    if (text.empty()) {
      DrawIcon(renderer, icon, b.x + b.w / 2.0f, cy, ink, cut);
      return;
    }

    // The icon and the words, together in the middle
    const int icon_width = 16, gap = 5, room = b.w - 8 - icon_width - gap;
    int size = 14;
    while (size > 9 && TextWriter::Width(text, size) > room)
      --size;
    const int text_width = min(room, TextWriter::Width(text, size));
    const int left = b.x + (b.w - icon_width - gap - text_width) / 2;
    DrawIcon(renderer, icon, left + icon_width / 2.0f, cy, ink, cut);

    TextWriter writer(left + icon_width + gap + text_width / 2, b.y + b.h/2 - size * 2 / 3, renderer, true, size);
    if (enabled)
      writer << text;
    else
      writer << Text(text, Renderer::ToColor(0x78, 0x78, 0x78));
  }

  void DrawSmallIcon(Renderer &renderer, Icon icon, int middle_x, int middle_y) {
    DrawIcon(renderer, icon, static_cast<float>(middle_x), static_cast<float>(middle_y), Shade(0xD8), Shade(0x48));
  }

  void DrawLitButton(Renderer &renderer, const ButtonState &b, Icon icon, bool waiting) {
    const bool light = Appearance::IsLight();
    const SDL_Color fill = waiting ? (light ? Renderer::ToColor(0x1D, 0x4E, 0xD8) : Renderer::ToColor(0x60, 0xA5, 0xFA))
                                   : (light ? Renderer::ToColor(0x15, 0x80, 0x3D) : Renderer::ToColor(0x4A, 0xDE, 0x80));
    const SDL_Color hovered = waiting ? (light ? Renderer::ToColor(0x25, 0x63, 0xEB) : Renderer::ToColor(0x93, 0xC5, 0xFD))
                                      : (light ? Renderer::ToColor(0x1C, 0x9A, 0x4B) : Renderer::ToColor(0x86, 0xEF, 0xAC));
    const SDL_Color ink = light ? Renderer::ToColor(0xFF, 0xFF, 0xFF) : Renderer::ToColor(0x10, 0x20, 0x16);
    renderer.ForceTexture(0);
    renderer.SetColor(Appearance::Map(Renderer::ToColor(0xF0, 0xF0, 0xF0)));
    renderer.DrawQuad(b.x, b.y, b.w, b.h);
    renderer.SetColor(b.hovering ? hovered : fill);
    renderer.DrawQuad(b.x + 2, b.y + 2, b.w - 4, b.h - 4);
    DrawIcon(renderer, icon, b.x + b.w / 2.0f, b.y + b.h / 2.0f, ink, fill);
  }

  SDL_Color PlayerColor(int color) {
    const static SDL_Color Colors[] = {
      { 0xFF, 0x9A, 0x3C, 0xFF }, { 0x4F, 0xD8, 0xFF, 0xFF }, { 0xFF, 0x7A, 0xC8, 0xFF },
      { 0xFF, 0xE1, 0x4D, 0xFF }, { 0xB8, 0xF5, 0x5A, 0xFF }, { 0xC3, 0xA2, 0xFF, 0xFF },
    };
    return Colors[max(0, color) % (sizeof(Colors) / sizeof(Colors[0]))];
  }

  int DrawTag(Renderer &renderer, int x, int y, const string &text, SDL_Color color, int widest) {
    int size = 13;
    const string fitted = Fit(text, widest - 14, size, 10);
    const int width = TextWriter::Width(fitted, size) + 14;
    renderer.ForceTexture(0);
    renderer.SetColor(Renderer::ToColor(0x18, 0x18, 0x18));
    renderer.DrawQuad(x - 1, y - 1, width + 2, 20);
    renderer.SetColor(color);
    renderer.DrawQuad(x, y, width, 18);
    renderer.SetColor(White);
    // Dark in either look: the color under it is the same
    TextWriter writer(x + 7, y + 1 + (13 - size) / 2, renderer, false, size);
    writer.keep_colors() << Text(fitted, Renderer::ToColor(0x18, 0x18, 0x18));
    return width;
  }

  void DrawArrowButton(Renderer &renderer, const ButtonState &b, bool right) {
    DrawButtonBox(renderer, b);

    const float cx = b.x + b.w / 2.0f, cy = b.y + b.h / 2.0f;
    const float side = right ? 1 : -1;
    vector<pair<float, float> > p;
    p.push_back(make_pair(cx - side * 4, cy - 7));
    p.push_back(make_pair(cx + side * 6, cy));
    p.push_back(make_pair(cx - side * 4, cy + 7));

    renderer.SetColor(Shade(0xD8));
    renderer.DrawPolygon(p);
    renderer.SetColor(White);
  }

  void DrawButton(Renderer &renderer, const ButtonState &button, const Tga *tga) {

    const static SDL_Color color = Renderer::ToColor(0xE0,0xE0,0xE0);
    const static SDL_Color color_hover = Renderer::ToColor(0xFF,0xFF, 0xFF);

    renderer.SetColor(button.hovering ? color_hover : color);
    renderer.DrawTga(tga, button.x, button.y);
  }


} // End namespace Layout
