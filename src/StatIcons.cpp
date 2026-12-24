// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "StatIcons.h"
#include "Renderer.h"
#include "TextWriter.h"

#include <cmath>
#include <vector>

using namespace std;

namespace StatIcons {

  typedef vector<pair<float, float> > Points;

  // On a grid of 16, scaled. Every shape is convex, as polygons are drawn so.
  struct Pen {
    Renderer &r;
    float x, y, k;

    void Color(int rgb) { r.SetColor(Renderer::ToColor(rgb >> 16, (rgb >> 8) & 0xFF, rgb & 0xFF)); }

    void Poly(const Points &p) {
      Points out;
      for (const auto &q : p)
        out.push_back(make_pair(x + q.first * k, y + q.second * k));
      r.DrawPolygon(out);
    }

    // From angle a0 to a1, in degrees, clockwise from the right
    void Arc(float cx, float cy, float rx, float ry, float a0, float a1, Points &p) {
      const int Steps = 24;
      for (int i = 0; i <= Steps; ++i) {
        const float a = float(M_PI) / 180 * (a0 + (a1 - a0) * i / Steps);
        p.push_back(make_pair(cx + rx * cos(a), cy + ry * sin(a)));
      }
    }

    void Circle(float cx, float cy, float radius) {
      Points p;
      Arc(cx, cy, radius, radius, 0, 360, p);
      Poly(p);
    }

    // A thick line
    void Line(float x1, float y1, float x2, float y2, float width) {
      const float dx = x2 - x1, dy = y2 - y1, len = sqrt(dx * dx + dy * dy);
      const float nx = -dy / len * width / 2, ny = dx / len * width / 2;
      Poly({ { x1 + nx, y1 + ny }, { x2 + nx, y2 + ny }, { x2 - nx, y2 - ny }, { x1 - nx, y1 - ny } });
    }
  };

  static void Star(Pen &p, float cx, float cy, float outer, float inner) {
    Points center;
    for (int i = 0; i < 5; ++i) {
      const float a = float(M_PI) * (-0.5f + 0.4f * i);
      const float b = a + float(M_PI) * 0.2f;
      center.push_back(make_pair(cx + inner * cos(b), cy + inner * sin(b)));
      p.Poly({ { cx + outer * cos(a), cy + outer * sin(a) },
               { cx + inner * cos(b), cy + inner * sin(b) },
               { cx + inner * cos(b - 0.4f * float(M_PI)), cy + inner * sin(b - 0.4f * float(M_PI)) } });
    }
    p.Poly(center);
  }

  void Draw(Renderer &renderer, Icon icon, float x, float y, float size) {
    renderer.ForceTexture(0);
    Pen p = { renderer, x, y, size / 16 };

    switch (icon) {
    case Grade:
      p.Color(0x4F8FE0);
      p.Poly({ { 4, 0 }, { 7.5f, 0 }, { 9.5f, 7 }, { 6, 7 } });
      p.Color(0xE06262);
      p.Poly({ { 8.5f, 0 }, { 12, 0 }, { 10, 7 }, { 6.5f, 7 } });
      p.Color(0xF0B42C);
      p.Circle(8, 10.5f, 5.5f);
      p.Color(0xFFE08A);
      Star(p, 8, 10.6f, 3.4f, 1.4f);
      break;

    case Score:
      p.Color(0xF0B42C);
      Star(p, 8, 8.6f, 8, 3.3f);
      break;

    case Speed: {
      p.Color(0x35B0B8);
      Points half;
      half.push_back(make_pair(8.0f, 12.0f));
      p.Arc(8, 12, 8, 8, 180, 360, half);
      p.Poly(half);
      p.Color(0xFFFFFF);
      p.Line(8, 12, 12.5f, 6, 1.8f);
      p.Circle(8, 12, 1.6f);
      break;
    }

    case Good:
      p.Color(0x55B06A);
      p.Circle(8, 8, 8);
      p.Color(0xFFFFFF);
      p.Line(4, 8.3f, 7, 11.3f, 2.2f);
      p.Line(6.2f, 11.3f, 12.3f, 4.8f, 2.2f);
      break;

    case Wrong:
      p.Color(0xE06262);
      p.Circle(8, 8, 8);
      p.Color(0xFFFFFF);
      p.Line(4.8f, 4.8f, 11.2f, 11.2f, 2.2f);
      p.Line(11.2f, 4.8f, 4.8f, 11.2f, 2.2f);
      break;

    case Combo:
      p.Color(0xA874D8);
      p.Poly({ { 9.5f, 0 }, { 3, 9.5f }, { 8, 9.5f } });
      p.Poly({ { 9.5f, 0 }, { 8, 9.5f }, { 10, 6.5f } });
      p.Poly({ { 6, 16 }, { 13, 6.5f }, { 8, 6.5f } });
      p.Poly({ { 6, 16 }, { 8, 6.5f }, { 6, 9.5f } });
      break;

    case Streak: {
      Points outer, inner;
      outer.push_back(make_pair(8.6f, 0.0f));
      p.Arc(8, 10.6f, 5.4f, 5.4f, -25, 205, outer);
      p.Color(0xE0803C);
      p.Poly(outer);
      inner.push_back(make_pair(8.2f, 6.0f));
      p.Arc(8, 12.4f, 2.9f, 3.0f, -15, 195, inner);
      p.Color(0xF6D04D);
      p.Poly(inner);
      break;
    }

    case Save: {
      Points shield;
      shield.push_back(make_pair(1.8f, 1.6f));
      shield.push_back(make_pair(8.0f, 0.0f));
      shield.push_back(make_pair(14.2f, 1.6f));
      shield.push_back(make_pair(14.2f, 7.5f));
      p.Arc(8, 7.5f, 6.2f, 8.5f, 0, 180, shield);
      p.Color(0x4F8FE0);
      p.Poly(shield);
      p.Color(0x9CC4F2);
      Points shine;
      shine.push_back(make_pair(8.0f, 1.8f));
      shine.push_back(make_pair(8.0f, 14.0f));
      p.Arc(8, 7.5f, 4.4f, 6.5f, 90, 180, shine);
      shine.push_back(make_pair(3.6f, 3.0f));
      p.Poly(shine);
      break;
    }

    case Timing:
      p.Color(0xE06262);
      p.Circle(8, 8, 8);
      p.Color(0xFFFFFF);
      p.Circle(8, 8, 5.6f);
      p.Color(0xE06262);
      p.Circle(8, 8, 3.4f);
      p.Color(0xFFFFFF);
      p.Circle(8, 8, 1.3f);
      break;

    case TimingError:
      p.Color(0x6C78DC);
      p.Poly({ { 6.5f, 0 }, { 9.5f, 0 }, { 9.5f, 2 }, { 6.5f, 2 } });
      p.Line(12.2f, 3.2f, 13.8f, 4.8f, 1.6f);
      p.Circle(8, 9.3f, 6.7f);
      p.Color(0xFFFFFF);
      p.Circle(8, 9.3f, 5.1f);
      p.Color(0x6C78DC);
      p.Line(8, 9.3f, 8, 5.6f, 1.5f);
      p.Line(8, 9.3f, 10.6f, 10.8f, 1.5f);
      break;

    case Waited:
      p.Color(0xB0805A);
      p.Poly({ { 2.5f, 0 }, { 13.5f, 0 }, { 13.5f, 1.8f }, { 2.5f, 1.8f } });
      p.Poly({ { 2.5f, 14.2f }, { 13.5f, 14.2f }, { 13.5f, 16 }, { 2.5f, 16 } });
      p.Color(0xF0B42C);
      p.Poly({ { 4, 1.8f }, { 12, 1.8f }, { 8.8f, 8 }, { 7.2f, 8 } });
      p.Poly({ { 7.2f, 8 }, { 8.8f, 8 }, { 12, 14.2f }, { 4, 14.2f } });
      break;

    case Progress:
      p.Color(0x55B06A);
      p.Poly({ { 1, 10 }, { 5, 10 }, { 5, 16 }, { 1, 16 } });
      p.Poly({ { 6, 6 }, { 10, 6 }, { 10, 16 }, { 6, 16 } });
      p.Poly({ { 11, 1.5f }, { 15, 1.5f }, { 15, 16 }, { 11, 16 } });
      break;
    }

    renderer.SetColor(White);
  }
};
