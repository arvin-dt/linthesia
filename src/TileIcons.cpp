// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "TileIcons.h"
#include "Appearance.h"
#include "Renderer.h"
#include "TextWriter.h"

#include <cmath>

using namespace std;

namespace TileIcons {

  typedef vector<pair<float, float> > Points;

  static SDL_Color Shade(int v) {
    return Appearance::Map(Renderer::ToColor(v, v, v));
  }

  static void Ellipse(Renderer &renderer, float cx, float cy, float rx, float ry, float tilt) {
    const int Steps = 40;
    Points p;
    for (int i = 0; i < Steps; ++i) {
      const float a = 2 * float(M_PI) * i / Steps;
      const float x = rx * cos(a), y = ry * sin(a);
      p.push_back(make_pair(cx + x * cos(tilt) - y * sin(tilt), cy + x * sin(tilt) + y * cos(tilt)));
    }
    renderer.DrawPolygon(p);
  }

  static void Quad(Renderer &renderer, float x1, float y1, float x2, float y2,
                   float x3, float y3, float x4, float y4) {
    Points p;
    p.push_back(make_pair(x1, y1));
    p.push_back(make_pair(x2, y2));
    p.push_back(make_pair(x3, y3));
    p.push_back(make_pair(x4, y4));
    renderer.DrawPolygon(p);
  }

  // Readable on light and dark. The same in every tint, to be recognized.
  static const int Colors[ColorCount][3] = {
    { 0x4F, 0x8F, 0xE0 }, { 0xE0, 0x62, 0x62 }, { 0x55, 0xB0, 0x6A }, { 0xA8, 0x74, 0xD8 },
    { 0x35, 0xB0, 0xB8 }, { 0xE0, 0x80, 0x3C }, { 0xDB, 0x6A, 0xA8 }, { 0x9A, 0xAE, 0x3A },
    { 0x6C, 0x78, 0xDC }, { 0xB0, 0x80, 0x5A }, { 0x3F, 0x9C, 0x8C }, { 0x8C, 0x98, 0xA8 }
  };
  static const int Gold[3] = { 0xF0, 0xB4, 0x2C };

  static const int *ColorOf(int color) {
    return color == MyMusicColor ? Gold : color >= 0 && color < ColorCount ? Colors[color] : 0;
  }

  static void SetColor(Renderer &renderer, const int *c, int percent) {
    if (Appearance::IsLight())
      percent = percent * 88 / 100;
    renderer.SetColor(Renderer::ToColor(c[0] * percent / 100, c[1] * percent / 100, c[2] * percent / 100));
  }

  vector<int> FolderColors(const vector<string> &names) {
    // Each has the color of its place here. Those that were shipped once keep theirs.
    static const char *Known[] = { "Drills", "", "", "Classical", "Keyboard_Classics", "Learning" };
    const int KnownCount = sizeof(Known) / sizeof(Known[0]);

    vector<int> colors(names.size(), NoColor);
    vector<bool> used(ColorCount, false);
    for (size_t i = 0; i < names.size(); ++i)
      for (int k = 0; k < KnownCount; ++k)
        if (names[i] == Known[k]) {
          colors[i] = k;
          used[k] = true;
        }

    for (size_t i = 0; i < names.size(); ++i) {
      if (colors[i] != NoColor)
        continue;

      unsigned hash = 0;
      for (unsigned char c : names[i])
        hash = hash * 31 + c;
      int color = hash % ColorCount;
      for (int tries = 0; tries < ColorCount && used[color]; ++tries)
        color = (color + 1) % ColorCount;
      colors[i] = color;
      used[color] = true;
    }
    return colors;
  }

  // These are about 36 x 32
  static void Folder(Renderer &renderer, int x, int y, const int *color) {
    if (color) SetColor(renderer, color, 72);
    else renderer.SetColor(Shade(0x98));
    Quad(renderer, x, y + 2, x + 12, y + 2, x + 16, y + 7, x, y + 7);
    renderer.DrawQuad(x, y + 6, 36, 24);

    if (color) SetColor(renderer, color, 100);
    else renderer.SetColor(Shade(0xD0));
    renderer.DrawQuad(x, y + 11, 36, 19);
    renderer.SetColor(White);
  }

  void DrawFolder(Renderer &renderer, int x, int y, int color) {
    Folder(renderer, x, y, ColorOf(color));
  }

  void DrawMyMusic(Renderer &renderer, int x, int y) {
    Folder(renderer, x, y, Gold);
    renderer.SetColor(Renderer::ToColor(0x3A, 0x28, 0x06));
    Ellipse(renderer, x + 13, y + 25.5f, 3.4f, 2.5f, -0.4f);
    Ellipse(renderer, x + 23, y + 24, 3.4f, 2.5f, -0.4f);
    Quad(renderer, x + 14.8f, y + 14, x + 16.3f, y + 14, x + 16.3f, y + 25, x + 14.8f, y + 25);
    Quad(renderer, x + 24.8f, y + 12.5f, x + 26.3f, y + 12.5f, x + 26.3f, y + 23.5f, x + 24.8f, y + 23.5f);
    Quad(renderer, x + 14.8f, y + 14, x + 26.3f, y + 12.5f, x + 26.3f, y + 15.8f, x + 14.8f, y + 17.3f);
    renderer.SetColor(White);
  }

  void DrawPlaylist(Renderer &renderer, int x, int y) {
    renderer.SetColor(Shade(0xD0));
    for (int i = 0; i < 3; ++i)
      renderer.DrawQuad(x, y + 3 + i * 8, i < 2 ? 22 : 13, 4);
    Ellipse(renderer, x + 22, y + 27, 5.5f, 4, -0.4f);
    Quad(renderer, x + 25, y + 8, x + 27.5f, y + 8, x + 27.5f, y + 26, x + 25, y + 26);
    Quad(renderer, x + 25, y + 8, x + 34, y + 12, x + 34, y + 16, x + 27.5f, y + 13);
    renderer.SetColor(White);
  }

  void DrawSearch(Renderer &renderer, int x, int y) {
    renderer.SetColor(Shade(0xD0));
    // A ring, around by pieces, and its handle
    const float cx = x + 14, cy = y + 13, outer = 11, inner = 7.5f;
    const int steps = 32;
    for (int i = 0; i < steps; ++i) {
      const float a = 2 * float(M_PI) * i / steps, b = 2 * float(M_PI) * (i + 1) / steps;
      Quad(renderer, cx + outer * cos(a), cy + outer * sin(a), cx + outer * cos(b), cy + outer * sin(b),
                     cx + inner * cos(b), cy + inner * sin(b), cx + inner * cos(a), cy + inner * sin(a));
    }
    Quad(renderer, x + 20, y + 23, x + 24, y + 19, x + 34, y + 29, x + 30, y + 33);
    renderer.SetColor(White);
  }

  void DrawNote(Renderer &renderer, int x, int y, int color) {
    if (const int *c = ColorOf(color)) SetColor(renderer, c, 100);
    else renderer.SetColor(Shade(0xD0));
    Ellipse(renderer, x + 8, y + 26, 6.5f, 4.8f, -0.4f);
    Ellipse(renderer, x + 26, y + 23, 6.5f, 4.8f, -0.4f);

    // Stems and beam
    Quad(renderer, x + 11.5f, y + 4, x + 14, y + 4, x + 14, y + 25, x + 11.5f, y + 25);
    Quad(renderer, x + 29.5f, y + 1, x + 32, y + 1, x + 32, y + 22, x + 29.5f, y + 22);
    Quad(renderer, x + 11.5f, y + 4, x + 32, y + 0, x + 32, y + 7, x + 11.5f, y + 11);
    renderer.SetColor(White);
  }

  void DrawSheet(Renderer &renderer, int x, int y) {
    renderer.SetColor(Shade(0xD8));
    renderer.DrawQuad(x, y, 14, 18);
    renderer.SetColor(Shade(0x70));
    for (int i = 0; i < 4; ++i)
      renderer.DrawQuad(x + 2, y + 4 + i * 3, 10, 1);

    renderer.SetColor(Shade(0x20));
    Ellipse(renderer, x + 6, y + 12.5f, 2.6f, 2, -0.4f);
    renderer.DrawQuad(x + 8, y + 4, 1, 9);
    renderer.SetColor(White);
  }

  // A line with a thickness
  static void Line(Renderer &renderer, float x1, float y1, float x2, float y2, float thickness) {
    const float length = hypot(x2 - x1, y2 - y1);
    const float dx = (y1 - y2) / length * thickness / 2, dy = (x2 - x1) / length * thickness / 2;
    Quad(renderer, x1 + dx, y1 + dy, x2 + dx, y2 + dy, x2 - dx, y2 - dy, x1 - dx, y1 - dy);
  }

  void DrawOpenOutside(Renderer &renderer, int x, int y) {
    renderer.SetColor(Shade(0xD8));
    Line(renderer, x + 1, y + 3, x + 1, y + 16, 2);
    Line(renderer, x, y + 15, x + 15, y + 15, 2);
    Line(renderer, x + 14, y + 16, x + 14, y + 10, 2);
    Line(renderer, x, y + 4, x + 7, y + 4, 2);

    // Up and out of it
    Line(renderer, x + 6, y + 11, x + 15.5f, y + 1.5f, 2.2f);
    Line(renderer, x + 10, y + 1, x + 17, y + 1, 2.2f);
    Line(renderer, x + 16, y, x + 16, y + 7, 2.2f);
    renderer.SetColor(White);
  }

  // Crossed out, with a gap around the line
  static void Slash(Renderer &renderer, float x, float y) {
    renderer.SetColor(Shade(0x50));
    Line(renderer, x + 1, y + 20, x + 23, y, 6);
    renderer.SetColor(Shade(0xE8));
    Line(renderer, x + 1, y + 20, x + 23, y, 2.2f);
  }

  static void Piano(Renderer &renderer, int x, int y) {
    renderer.SetColor(Shade(0xD8));
    for (int i = 0; i < 3; ++i)
      renderer.DrawQuad(x + 1 + i * 8, y + 1, 7, 18);

    renderer.SetColor(Shade(0x38));
    renderer.DrawQuad(x + 6, y + 1, 5, 11);
    renderer.DrawQuad(x + 14, y + 1, 5, 11);
  }

  // An open book
  static void Book(Renderer &renderer, int x, int y) {
    renderer.SetColor(Shade(0xD8));
    Quad(renderer, x, y + 1, x + 11, y + 4, x + 11, y + 19, x, y + 16);
    Quad(renderer, x + 24, y + 1, x + 13, y + 4, x + 13, y + 19, x + 24, y + 16);

    renderer.SetColor(Shade(0x70));
    for (int i = 0; i < 2; ++i) {
      Line(renderer, x + 3, y + 6.5f + i * 4, x + 9, y + 8 + i * 4, 1.4f);
      Line(renderer, x + 21, y + 6.5f + i * 4, x + 15, y + 8 + i * 4, 1.4f);
    }
  }

  static void Eye(Renderer &renderer, int x, int y) {
    Points p;
    for (int i = 0; i <= 20; ++i)
      p.push_back(make_pair(x + i * 1.2f, y + 10 - 8 * sin(float(M_PI) * i / 20)));
    for (int i = 19; i > 0; --i)
      p.push_back(make_pair(x + i * 1.2f, y + 10 + 8 * sin(float(M_PI) * i / 20)));

    renderer.SetColor(Shade(0xD8));
    renderer.DrawPolygon(p);
    renderer.SetColor(Shade(0x38));
    Ellipse(renderer, x + 12, y + 10, 4, 4, 0);
  }

  void DrawMode(Renderer &renderer, int x, int y, Track::Mode mode) {
    switch (mode) {
    case Track::ModePlayedAutomatically: {
      Points p;
      p.push_back(make_pair(x + 5.f, y + 1.f));
      p.push_back(make_pair(x + 21.f, y + 10.f));
      p.push_back(make_pair(x + 5.f, y + 19.f));
      renderer.SetColor(Shade(0xD8));
      renderer.DrawPolygon(p);
      break;
    }

    case Track::ModeYouPlay:
    case Track::ModeYouPlaySilently:
      Piano(renderer, x, y);
      break;

    case Track::ModeLearning:
    case Track::ModeLearningSilently:
      Book(renderer, x, y);
      break;

    case Track::ModePlayedButHidden:
      Eye(renderer, x, y);
      break;

    case Track::ModeNotPlayed:
      renderer.SetColor(Shade(0xD8));
      Line(renderer, x + 4, y + 2, x + 20, y + 18, 3.2f);
      Line(renderer, x + 20, y + 2, x + 4, y + 18, 3.2f);
      break;

    case Track::ModeCount:
      break;
    }

    if (mode == Track::ModeYouPlaySilently || mode == Track::ModeLearningSilently ||
        mode == Track::ModePlayedButHidden)
      Slash(renderer, x, y);

    renderer.SetColor(White);
  }

  void DrawName(Renderer &renderer, int x, int middle_y, int width, const string &name, bool dimmed) {
    const int LargestSize = 24, SmallestSize = 16;

    int size = LargestSize;
    while (size > SmallestSize && TextWriter::Width(name, size) > width)
      --size;

    string text = name;
    for (size_t end = name.size(); end > 1 && TextWriter::Width(text, size) > width;) {
      // Only cut between characters
      do
        --end;
      while (end > 0 && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80);
      text = name.substr(0, end) + "..";
    }

    TextWriter writer(x, middle_y - size * 2 / 3, renderer, false, size);
    if (dimmed)
      writer << Text(text, Gray);
    else
      writer << text;
  }

  void DrawTextRight(Renderer &renderer, int right_x, int middle_y, const string &text) {
    const int Size = 14;
    TextWriter writer(right_x - TextWriter::Width(text, Size), middle_y - Size * 2 / 3, renderer, false, Size);
    writer << Text(text, Gray);
  }
};
