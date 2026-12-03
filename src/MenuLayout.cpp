// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "MenuLayout.h"
#include "TextWriter.h"
#include "Renderer.h"
#include "Appearance.h"

using namespace std;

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
    return ButtonState(ScreenMarginX + HomeButtonWidth + BottomButtonGap + index * (BottomButtonWidth + BottomButtonGap),
                       state_height - ScreenMarginY/2 - BottomButtonHeight/2,
                       BottomButtonWidth, BottomButtonHeight);
  }

  ButtonState BottomRight(int index, int state_width, int state_height) {
    ButtonState b = BottomLeft(0, state_height);
    b.x = state_width - ScreenMarginX - BottomButtonWidth - index * (BottomButtonWidth + BottomButtonGap);
    return b;
  }

  void DrawFitted(Renderer &renderer, const string &text, int left, int right, int middle_y, int size) {
    while (size > 9 && TextWriter::Width(text, size) > right - left)
      --size;

    TextWriter writer((left + right) / 2, middle_y - size * 2 / 3, renderer, true, size);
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
