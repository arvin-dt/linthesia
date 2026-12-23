// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "KeyArt.h"
#include "Tga.h"
#include "TrackProperties.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <vector>

using namespace std;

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

  typedef tuple<int, int, int, int, int, int, int> Key;

  const Tga *Make(int kind, int cell_w, int cell_h, int left, int right, int top, int bottom) {
    static map<Key, Tga *> kept;
    const Key key(kind, cell_w, cell_h, left, right, top, bottom);
    const auto found = kept.find(key);
    if (found != kept.end())
      return found->second;

    // Sizes change with the window and the keys: not all of them are kept
    if (kept.size() >= 12) {
      for (auto &entry : kept)
        Tga::Release(entry.second);
      kept.clear();
    }

    const bool black_key = (kind == 2);
    const int width = cell_w * Track::ColorCount;
    vector<unsigned char> pixels(static_cast<size_t>(width) * cell_h * 4, 0);

    const double w = right - left;
    const double radius = min(w * (black_key ? 0.16 : 0.22), (bottom - top) / 2.0);
    const double edge = max(1.0, w / 18.0);
    const double blur = max(1.5, w * 0.14);

    for (int color = 0; color < Track::ColorCount; ++color) {
      Rgb base = From(kind == 0 ? Track::ColorNoteWhite[color] : Track::ColorNoteBlack[color]);
      if (black_key && color == Track::MissedNote)
        base = { 34, 34, 38 };

      for (int y = 0; y < cell_h; ++y) {
        for (int x = 0; x < cell_w; ++x) {
          const double px = x + 0.5, py = y + 0.5;
          const double d = Distance(px, py, left, top, right, bottom, radius);
          const double inside = Clamp(0.5 - d);

          // A soft shadow beside it
          const double shade_d = Distance(px, py, left + edge, top + edge, right + edge, bottom + edge, radius);
          // A black key starts under the rail: nothing of it above that
          const double shadow = black_key && py < top ? 0 : 0.45 * Clamp(1.0 - shade_d / blur) * (1.0 - inside);

          // Rounded from side to side, lit from the left
          const double across = Clamp((px - left) / w);
          Rgb c = Lighten(base, 0.22 - 0.36 * across);

          // A darker rim, with a light line inside of it
          if (d > -edge)
            c = Lighten(base, -0.35);
          else if (d > -2 * edge)
            c = Lighten(c, 0.22);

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

  const Tga *Notes(bool black_key, int cell_w, int cell_h, int left, int right, int top, int bottom) {
    return Make(black_key ? 1 : 0, cell_w, cell_h, left, right, top, bottom);
  }

  const Tga *BlackKeys(int cell_w, int cell_h, int left, int right, int top, int bottom) {
    return Make(2, cell_w, cell_h, left, right, top, bottom);
  }
}
