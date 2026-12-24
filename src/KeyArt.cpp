// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "KeyArt.h"
#include "CompatibleSystem.h"
#include "Tga.h"
#include "TrackProperties.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <tuple>
#include <vector>

using namespace std;

namespace KeyArt {
  const int WidestDetail = 24;
}

namespace {

  struct Rgb { double r, g, b; };

  Rgb From(SDL_Color c) { return { double(c.r), double(c.g), double(c.b) }; }

  // Toward white, or black if below 0
  Rgb Lighten(Rgb c, double by) {
    const double to = by > 0 ? 255.0 : 0.0, f = fabs(by);
    return { c.r + (to - c.r) * f, c.g + (to - c.g) * f, c.b + (to - c.b) * f };
  }

  // How far a point is from a rectangle with round corners, below 0 inside
  double Distance(double x, double y, double left, double top, double right, double bottom, double radius) {
    const double dx = fabs(x - (left + right) / 2) - ((right - left) / 2 - radius);
    const double dy = fabs(y - (top + bottom) / 2) - ((bottom - top) / 2 - radius);
    return hypot(max(dx, 0.0), max(dy, 0.0)) + min(max(dx, dy), 0.0) - radius;
  }

  double Clamp(double v) { return max(0.0, min(1.0, v)); }

  // The same each time, from 0 to 1
  double Scatter(int x, int y, int salt) {
    unsigned int n = static_cast<unsigned int>(x) * 374761393u + static_cast<unsigned int>(y) * 668265263u +
                     static_cast<unsigned int>(salt) * 1442695041u;
    n = (n ^ (n >> 13)) * 1274126177u;
    return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0;
  }

  int Wrapped(int i, int count) { return ((i % count) + count) % count; }

  // Smooth noise at a point of a grid that repeats every that many rows
  double Noise(double x, double y, int rows, int salt) {
    const int ix = static_cast<int>(floor(x)), iy = static_cast<int>(floor(y));
    double fx = x - ix, fy = y - iy;
    fx = fx * fx * (3 - 2 * fx);
    fy = fy * fy * (3 - 2 * fy);
    const auto at = [&](int dx, int dy) { return Scatter(ix + dx, Wrapped(iy + dy, rows), salt); };
    return (at(0, 0) * (1 - fx) + at(1, 0) * fx) * (1 - fy) + (at(0, 1) * (1 - fx) + at(1, 1) * fx) * fy;
  }

  // How far a point of such a grid is from the edge between two of the
  // pieces it breaks into
  double Crack(double x, double y, int rows, int salt) {
    const int ix = static_cast<int>(floor(x)), iy = static_cast<int>(floor(y));
    double nearest = 9, next = 9;
    for (int dy = -1; dy <= 1; ++dy)
      for (int dx = -1; dx <= 1; ++dx) {
        const int cx = ix + dx, cy = iy + dy;
        const double d = hypot(cx + Scatter(cx, Wrapped(cy, rows), salt) - x,
                               cy + Scatter(cx, Wrapped(cy, rows), salt + 1) - y);
        if (d < nearest) {
          next = nearest;
          nearest = d;
        }
        else
          next = min(next, d);
      }
    return next - nearest;
  }

  // The inside of a note of a style: across and down in widths of detail,
  // repeating down every period of them. Lit is from 0 to 1 across the note.
  Rgb Styled(const string &style, Rgb base, double across, double down, double period, double lit) {
    // Pieces about half as wide as the note
    const int rows = max(1, static_cast<int>(lround(period * 2.2)));
    const double gx = across * 2.2, gy = down / period * rows;

    if (style == "ice") {
      Rgb c = Lighten(base, 0.45 - 0.25 * lit);
      // Slanted bands of shine
      const int bands = max(1, static_cast<int>(lround(period / 1.3)));
      const double band = sin(2 * M_PI * (down / period * bands + across * 0.7));
      c = Lighten(c, 0.55 * Clamp((band - 0.55) * 2.5));
      c = Lighten(c, 0.18 * (Noise(gx * 2, gy * 2, rows * 2, 11) - 0.5));
      const double crack = Crack(gx, gy, rows, 21);
      return Lighten(c, 0.8 * Clamp(1 - crack / 0.07));
    }

    if (style == "rock") {
      const Rgb stone = { 112, 104, 98 };
      Rgb c = { base.r * 0.6 + stone.r * 0.4, base.g * 0.6 + stone.g * 0.4, base.b * 0.6 + stone.b * 0.4 };
      const double lumps = Noise(gx * 1.6, down / period * rows * 2, rows * 2, 31);
      const double grain = Noise(gx * 6, down / period * rows * 7, rows * 7, 32);
      c = Lighten(c, 0.55 * (lumps - 0.5) + 0.45 * (grain - 0.5) - 0.18 * (lit - 0.5));
      const double crack = Crack(gx, gy, rows, 33);
      return Lighten(c, -0.65 * Clamp(1 - crack / 0.09));
    }

    // Lava: a dark crust, with what's molten showing through its cracks
    // The note's color with its gray taken out, so it glows rather than fades
    const double least = 0.7 * min(base.r, min(base.g, base.b));
    const double most = max(1.0, max(base.r, max(base.g, base.b)) - least);
    const Rgb pure = { (base.r - least) * 255 / most, (base.g - least) * 255 / most, (base.b - least) * 255 / most };
    Rgb crust = Lighten(pure, -0.78);
    crust = { crust.r + 14, crust.g + 4, crust.b + 2 };
    crust = Lighten(crust, 0.25 * (Noise(gx * 4, down / period * rows * 4, rows * 4, 41) - 0.5));
    const Rgb hot = Lighten(pure, 0.6);
    const double crack = Crack(gx, gy, rows, 42);
    const double glow = Clamp(1 - crack / 0.34), core = Clamp(1 - crack / 0.10);
    Rgb c = { crust.r + (pure.r - crust.r) * glow, crust.g + (pure.g - crust.g) * glow,
              crust.b + (pure.b - crust.b) * glow };
    return { c.r + (hot.r - c.r) * core, c.g + (hot.g - c.g) * core, c.b + (hot.b - c.b) * core };
  }

  typedef tuple<string, int, int, int, int, int, int, int> Key;

  const Tga *Make(int kind, int cell_w, int cell_h, int left, int right, int top, int bottom,
                  const string &style = "classic", int middle_top = 0, int middle_bottom = 0) {
    static map<Key, Tga *> kept;
    const Key key(style, kind, cell_w, cell_h, left, right, top, bottom);
    const auto found = kept.find(key);
    if (found != kept.end())
      return found->second;

    // Sizes change with the window and the keys: not all of them are kept
    if (kept.size() >= 16) {
      for (auto &entry : kept)
        Tga::Release(entry.second);
      kept.clear();
    }

    const bool black_key = (kind == 2);
    const int width = cell_w * Track::ColorCount;
    vector<unsigned char> pixels(static_cast<size_t>(width) * cell_h * 4, 0);

    const double w = right - left;
    // What the details are measured by: the width, up to that of a note on
    // 88 keys
    const double u = min(w, KeyArt::WidestDetail * Compatible::GetUIScale());
    const double radius = min(u * (black_key ? 0.16 : 0.22), (bottom - top) / 2.0);
    const double edge = max(1.0, u / 18.0);
    const double blur = max(1.5, u * 0.14);

    for (int color = 0; color < Track::ColorCount; ++color) {
      Rgb base = From(kind == 0 ? Track::ColorNoteWhite[color] : Track::ColorNoteBlack[color]);
      if (black_key && color == Track::MissedNote)
        base = { 34, 34, 38 };

      for (int y = 0; y < cell_h; ++y) {
        for (int x = 0; x < cell_w; ++x) {
          const double px = x + 0.5, py = y + 0.5;
          double d = Distance(px, py, left, top, right, bottom, radius);
          // The repeated part, counted in widths of the note
          const double period = max(1, middle_bottom - middle_top) / u;
          double down = fmod((py - middle_top) / u, period);
          if (down < 0)
            down += period;
          // Stone has a rough edge
          if (style == "rock")
            d += u * 0.13 * (Noise((px - left) / u * 4, down * 4, max(1, static_cast<int>(lround(period * 4))), 51) - 0.35);
          const double inside = Clamp(0.5 - d);

          // A soft shadow beside it
          const double shade_d = Distance(px, py, left + edge, top + edge, right + edge, bottom + edge, radius);
          // A black key starts under the rail: nothing of it above that
          const double shadow = black_key && py < top ? 0 : 0.55 * Clamp(1.0 - shade_d / blur) * (1.0 - inside);

          // Rounded from side to side, lit from the left
          const double across = Clamp((px - left) / w);
          Rgb c = Lighten(base, 0.22 - 0.36 * across);

          // A darker rim, with a light line inside of it
          if (d > -edge)
            c = Lighten(base, -0.35);
          else if (d > -2 * edge)
            c = Lighten(c, 0.22);

          if (kind != 2 && style != "classic") {
            c = Styled(style, base, (px - left) / u, down, period, across);
            // Rounded, with a rim
            c = Lighten(c, 0.10 - 0.22 * across);
            if (d > -edge)
              c = Lighten(c, style == "ice" ? 0.55 : -0.45);
          }

          // The front of a black key, which catches the light
          const double lip = w * 0.55;
          if (black_key && d <= -edge && px > left + 2 * edge && px < right - 2 * edge &&
              py > bottom - lip && py < bottom - 2 * edge)
            c = Lighten(base, 0.30 - 0.18 * (py - (bottom - lip)) / lip);

          const double alpha = inside + shadow;
          unsigned char *out = &pixels[(static_cast<size_t>(cell_h - 1 - y) * width + color * cell_w + x) * 4];
          out[0] = static_cast<unsigned char>(alpha > 0 ? c.r * inside / alpha : 0);
          out[1] = static_cast<unsigned char>(alpha > 0 ? c.g * inside / alpha : 0);
          out[2] = static_cast<unsigned char>(alpha > 0 ? c.b * inside / alpha : 0);
          out[3] = static_cast<unsigned char>(alpha * 255 + 0.5);
        }
      }
    }

    Tga *art = Tga::FromPixels(pixels.data(), width, cell_h);
    art->SetSmooth(true);
    kept[key] = art;
    return art;
  }
}

namespace KeyArt {

  const Tga *Notes(const string &style, bool black_key, int cell_w, int cell_h, int left, int right,
                   int top, int bottom, int middle_top, int middle_bottom) {
    return Make(black_key ? 1 : 0, cell_w, cell_h, left, right, top, bottom, style, middle_top, middle_bottom);
  }

  const Tga *BlackKeys(int cell_w, int cell_h, int left, int right, int top, int bottom) {
    return Make(2, cell_w, cell_h, left, right, top, bottom);
  }
}
