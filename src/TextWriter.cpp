// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "TextWriter.h"
#include "DataPaths.h"
#include "Renderer.h"
#include "LinthesiaError.h"
#include "OSGraphics.h"
#include "UserSettings.h"
#include "CompatibleSystem.h"
#include "Appearance.h"

#include <map>
#include <cmath>
#include <algorithm>
#include <iostream>

#include <SDL_ttf.h>

using namespace std;


// TODO: This should be deleted at shutdown
static map<std::pair<int, string>, TTF_Font*> font_map;

static TTF_Font* get_font(int size, string fontname) {
  auto key = make_pair(size, fontname);
  TTF_Font* font = font_map[key];

  if (!font) {
    const bool bundled = (fontname[0] != '/');
    std::string font_path = bundled ? DataPaths::Graphics() + "/" + fontname : fontname;
    font = TTF_OpenFont(font_path.c_str(), size);

    // The layout is sized for FreeSans, so shrink system fonts to match it
    if (font && !bundled) {
      const char *sample = "The quick brown fox jumps over 0123456789";
      TTF_Font *reference = get_font(size, "FreeSans.ttf");
      int w = 0, ref_w = 0;
      TTF_SizeUTF8(font, sample, &w, nullptr);
      TTF_SizeUTF8(reference, sample, &ref_w, nullptr);

      double fit = 1.0;
      if (w > 0)
        fit = min(fit, 1.1 * ref_w / w);
      if (TTF_FontHeight(font) > 0)
        fit = min(fit, 1.2 * TTF_FontHeight(reference) / TTF_FontHeight(font));

      if (fit < 1.0) {
        TTF_CloseFont(font);
        font = TTF_OpenFont(font_path.c_str(), max(1, static_cast<int>(size * fit)));
      }
    }

    // A system font can disappear while we're running
    if (!font && !bundled)
      font = get_font(size, "FreeSans.ttf");

    if (!font)
      throw LinthesiaSDLTTFError("unable to load font " + fontname + " from " + font_path);
    
    font_map[key] = font;
  }
  return font;
}

TextWriter::TextWriter(int in_x, int in_y, Renderer &in_renderer,
                       bool in_centered, int in_size, string fontname) :
  x(in_x),
  y(in_y),
  size(in_size),
  original_x(0),
  last_line_height(0),
  centered(in_centered),
  themed(true),
  renderer(in_renderer) {

  x += renderer.m_xoffset;
  original_x = x;

  y += renderer.m_yoffset;
  point_size = size;

  // Only the default font is user selectable
  if (fontname.empty())
    fontname = Appearance::GetFont().path;
  if (fontname.empty())
    fontname = "FreeSans.ttf";

  // Rasterize at the on-screen size, so scaled text stays sharp
  const int pixel_size = static_cast<int>(lround(in_size * Compatible::GetPixelScale()));
  font = get_font(max(1, pixel_size), fontname);
}


// Names of files and profiles are UTF-8, but text in MIDI files is
// usually Latin-1, which is hardly ever valid UTF-8
static bool IsUTF8(const string &s) {
  for (size_t i = 0; i < s.size(); ++i) {
    const unsigned char b = static_cast<unsigned char>(s[i]);
    int more = (b < 0x80) ? 0 : (b >= 0xC2 && b < 0xE0) ? 1 : (b >= 0xE0 && b < 0xF0) ? 2 :
               (b >= 0xF0 && b < 0xF5) ? 3 : -1;
    if (more < 0)
      return false;

    for (; more > 0; --more) {
      ++i;
      if (i >= s.size() || (static_cast<unsigned char>(s[i]) & 0xC0) != 0x80)
        return false;
    }
  }
  return true;
}

static int SizeText(TTF_Font *font, const string &s, int *w, int *h) {
  return IsUTF8(s) ? TTF_SizeUTF8(font, s.c_str(), w, h) : TTF_SizeText(font, s.c_str(), w, h);
}

int TextWriter::Width(const string &text, int size) {
  string fontname = Appearance::GetFont().path;
  if (fontname.empty())
    fontname = "FreeSans.ttf";

  // Measured like it's drawn
  const double scale = Compatible::GetPixelScale();
  int w = 0;
  SizeText(get_font(max(1, static_cast<int>(lround(size * scale))), fontname), text, &w, nullptr);
  return static_cast<int>(ceil(w / scale));
}

int TextWriter::get_point_size() {
  return point_size;
}

TextWriter& TextWriter::next_line() {
  y += max(last_line_height, get_point_size());
  x = original_x;

  last_line_height = 0;
  return *this;
}

void Text::DrawText(TextWriter& tw, SDL_Color color, int draw_x, int draw_y) const
{
  if (tw.themed) {
    // Surfaces are uploaded with red and blue swapped (see the color constants)
    const SDL_Color swapped = { color.b, color.g, color.r, color.a };
    const SDL_Color mapped = Appearance::Map(swapped);
    color = { mapped.b, mapped.g, mapped.r, mapped.a };
  }

  SDL_Surface* sFont = IsUTF8(m_text) ? TTF_RenderUTF8_Blended(tw.font, m_text.c_str(), color) :
                                        TTF_RenderText_Blended(tw.font, m_text.c_str(), color);
  if (sFont == nullptr)
    throw LinthesiaSDLTTFError("error rendering text");

  GLuint texture;
  glGenTextures(1, &texture);
  glBindTexture(GL_TEXTURE_2D, texture);

  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

  glPixelStorei(GL_UNPACK_ROW_LENGTH, sFont->pitch / sFont->format->BytesPerPixel);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, sFont->w, sFont->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, sFont->pixels);
  glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);

  glPushMatrix();

  // The surface is in pixels, but we draw in logical units
  const double scale = Compatible::GetPixelScale();
  const float w = static_cast<float>(sFont->w / scale);
  const float h = static_cast<float>(sFont->h / scale);

  glBegin(GL_QUADS);
  {
    glTexCoord2f(0,0); glVertex2f(draw_x, draw_y);
    glTexCoord2f(1,0); glVertex2f(draw_x + w, draw_y);
    glTexCoord2f(1,1); glVertex2f(draw_x + w, draw_y + h);
    glTexCoord2f(0,1); glVertex2f(draw_x, draw_y + h);
  }
  glEnd();

  glPopMatrix();
  glDeleteTextures(1, &texture);

  SDL_FreeSurface(sFont);

  // We changed the bound texture behind the renderer's back
  tw.renderer.ForceTexture(0);
}

TextWriter& Text::operator<<(TextWriter& tw) const {
  int draw_x = 0;
  int draw_y = 0;

  if (m_text.size() == 0)
    return tw;

  calculate_position_and_advance_cursor(tw, &draw_x, &draw_y);

  if (m_attrs.has_shadow)
    DrawText(tw, m_attrs.shadow, draw_x + 2, draw_y + 2);

  DrawText(tw, m_attrs.color, draw_x, draw_y);


  return tw;
}

void Text::calculate_position_and_advance_cursor(TextWriter &tw, int *out_x, int *out_y) const {
  int w, h;
  if(SizeText(tw.font, m_text, &w, &h)) {
    throw LinthesiaSDLTTFError("measuring text returned an error");
  }

  w = static_cast<int>(ceil(w / Compatible::GetPixelScale()));

  if (tw.centered) {
    *out_x = tw.x - w / 2;
  }
  else {
    *out_x = tw.x;
    tw.x += w;
  }
  *out_y = tw.y;
}

TextWriter& operator<<(TextWriter& tw, const Text& t) {
  return t.operator <<(tw);
}

TextWriter& newline(TextWriter& tw) {
  return tw.next_line();
}

TextWriter& operator<<(TextWriter& tw, const string& s)        { return tw << Text(s, White); }
TextWriter& operator<<(TextWriter& tw, const int& i)           { return tw << Text(i, White); }
TextWriter& operator<<(TextWriter& tw, const unsigned int& i)  { return tw << Text(i, White); }
TextWriter& operator<<(TextWriter& tw, const long& l)          { return tw << Text(l, White); }
TextWriter& operator<<(TextWriter& tw, const unsigned long& l) { return tw << Text(l, White); }
