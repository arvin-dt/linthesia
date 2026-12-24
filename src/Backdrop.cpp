// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Backdrop.h"
#include "Appearance.h"
#include "CompatibleSystem.h"
#include "Renderer.h"
#include "Tga.h"

#include <algorithm>
#include <cmath>
#include <map>

#include <glib.h>
#include <glib/gstdio.h>
#include <SDL_image.h>

using namespace std;

namespace {

  struct Rgb { double r, g, b; };

  Rgb Mix(Rgb a, Rgb b, double t) {
    t = max(0.0, min(1.0, t));
    return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };
  }

  // The same each time, from 0 to 1
  double Scatter(int x, int y, int salt) {
    unsigned int n = static_cast<unsigned int>(x) * 374761393u + static_cast<unsigned int>(y) * 668265263u +
                     static_cast<unsigned int>(salt) * 1442695041u;
    n = (n ^ (n >> 13)) * 1274126177u;
    return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0;
  }

  // The color at a point: u and v go from 0 to 1, unit is about 1/720 of
  // the height of the screen, in these pixels
  Rgb At(const string &key, double x, double y, double w, double h, double unit) {
    const double u = x / w, v = y / h;

    if (key == "midnight") return Mix({ 14, 20, 40 }, { 28, 42, 76 }, v);
    if (key == "forest")   return Mix({ 12, 30, 26 }, { 26, 58, 46 }, v);
    if (key == "plum")     return Mix({ 34, 16, 40 }, { 66, 32, 70 }, v);
    if (key == "black")    return { 0, 0, 0 };

    if (key == "stars") {
      Rgb c = Mix({ 6, 8, 22 }, { 24, 28, 58 }, v);
      // One in some of the squares, in a place of its own
      const double cell = 26 * unit;
      const int cx = static_cast<int>(x / cell), cy = static_cast<int>(y / cell);
      if (Scatter(cx, cy, 1) < 0.45) {
        const double sx = (cx + 0.15 + 0.7 * Scatter(cx, cy, 2)) * cell, sy = (cy + 0.15 + 0.7 * Scatter(cx, cy, 3)) * cell;
        const double size = (0.6 + 1.6 * pow(Scatter(cx, cy, 4), 3)) * unit;
        const double near = 1.0 - (hypot(x - sx, y - sy) - size) / max(1.0, unit);
        c = Mix(c, { 235, 240, 255 }, near * (0.4 + 0.6 * Scatter(cx, cy, 5)));
      }
      return c;
    }

    if (key == "sunset") {
      Rgb c = v < 0.55 ? Mix({ 28, 20, 66 }, { 120, 44, 92 }, v / 0.55)
                       : Mix({ 120, 44, 92 }, { 214, 104, 62 }, (v - 0.55) / 0.45);
      const double sun = hypot(x - w * 0.5, y - h * 0.95) - h * 0.28;
      return Mix(c, { 244, 168, 84 }, 0.8 * (0.5 - sun / (2 * unit)));
    }

    if (key == "aurora") {
      Rgb c = Mix({ 6, 10, 24 }, { 12, 24, 40 }, v);
      const Rgb colors[3] = { { 40, 190, 130 }, { 40, 140, 180 }, { 130, 80, 180 } };
      for (int i = 0; i < 3; ++i) {
        const double middle = 0.25 + 0.2 * i + 0.11 * sin(u * (5 + 2 * i) + i * 2.1) + 0.05 * sin(u * 13 + i);
        const double away = (v - middle) / (v < middle ? 0.20 : 0.07);
        c = Mix(c, colors[i], 0.5 * exp(-away * away) * (0.75 + 0.25 * sin(u * 37 + i * 5)));
      }
      return c;
    }

    if (key == "waves") {
      Rgb c = { 12, 40, 66 };
      for (int i = 0; i < 5; ++i) {
        const double top = h * (0.25 + 0.15 * i) + sin(u * 9 + i * 1.7) * h * 0.035;
        c = Mix(c, { 14.0 + 3 * i, 56.0 + 13 * i, 84.0 + 13 * i }, 0.5 + (y - top) / unit);
      }
      return c;
    }

    if (key == "dots") {
      const double cell = 30 * unit;
      const int row = static_cast<int>(y / cell);
      const double shift = (row % 2) ? cell / 2 : 0;
      const double dx = fmod(x + shift, cell) - cell / 2, dy = fmod(y, cell) - cell / 2;
      return Mix({ 44, 46, 56 }, { 92, 96, 116 }, 0.5 - (hypot(dx, dy) - 3 * unit));
    }

    return { 96, 96, 96 };
  }

  Tga *Pattern(const string &key, int w, int h, double unit) {
    vector<unsigned char> pixels(static_cast<size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y) {
      unsigned char *out = &pixels[static_cast<size_t>(h - 1 - y) * w * 4];
      for (int x = 0; x < w; ++x, out += 4) {
        const Rgb c = At(key, x + 0.5, y + 0.5, w, h, unit);
        // Gradients are smoother with a little grain
        const double grain = Scatter(x, y, 7) - 0.5;
        out[0] = static_cast<unsigned char>(max(0.0, min(255.0, c.r + grain)));
        out[1] = static_cast<unsigned char>(max(0.0, min(255.0, c.g + grain)));
        out[2] = static_cast<unsigned char>(max(0.0, min(255.0, c.b + grain)));
        out[3] = 0xFF;
      }
    }
    Tga *art = Tga::FromPixels(pixels.data(), w, h);
    art->SetSmooth(true);
    return art;
  }

  // Not larger than needed, as some devices have little room for pictures
  Tga *ReadPicture(const string &path) {
    SDL_Surface *file = IMG_Load(path.c_str());
    if (!file)
      return nullptr;
    const double shrink = min(1.0, 2048.0 / max(file->w, file->h));
    const int w = max(1, static_cast<int>(file->w * shrink)), h = max(1, static_cast<int>(file->h * shrink));
    SDL_Surface *image = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
    SDL_Surface *source = SDL_ConvertSurfaceFormat(file, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_FreeSurface(file);
    if (!image || !source) {
      SDL_FreeSurface(image);
      SDL_FreeSurface(source);
      return nullptr;
    }
    SDL_SetSurfaceBlendMode(source, SDL_BLENDMODE_NONE);
    SDL_BlitScaled(source, nullptr, image, nullptr);
    SDL_FreeSurface(source);

    vector<unsigned char> pixels(static_cast<size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y)
      memcpy(&pixels[static_cast<size_t>(h - 1 - y) * w * 4],
             static_cast<const unsigned char *>(image->pixels) + y * image->pitch, w * 4);
    SDL_FreeSurface(image);

    Tga *art = Tga::FromPixels(pixels.data(), w, h);
    art->SetSmooth(true);
    return art;
  }

  // The user's, read once for each path
  const Tga *ThePicture() {
    static Tga *art = nullptr;
    static string read;
    const string &path = Appearance::GetBackdropPicture();
    if (path != read) {
      if (art)
        Tga::Release(art);
      art = path.empty() ? nullptr : ReadPicture(path);
      read = path;
    }
    return art;
  }

  // Filling the rectangle without being stretched: its sides are cut off
  void DrawCovering(Renderer &renderer, const Tga *art, int x, int y, int w, int h) {
    const int tw = art->GetWidth(), th = art->GetHeight();
    int sw = tw, sh = static_cast<int>(static_cast<long long>(tw) * h / w);
    if (sh > th) {
      sh = th;
      sw = static_cast<int>(static_cast<long long>(th) * w / h);
    }
    renderer.SetColor(Renderer::ToColor(255, 255, 255));
    renderer.DrawStretchedTga(art, x, y, w, h, (tw - sw) / 2, (th - sh) / 2, sw, sh);
  }
}

namespace Backdrop {

  const char *const Picture = "picture";

  const vector<Choice> &Choices() {
    static const vector<Choice> choices = {
      { "", "Gray" }, { "black", "Black" }, { "midnight", "Midnight" }, { "forest", "Forest" },
      { "plum", "Plum" }, { "stars", "Night sky" }, { "sunset", "Sunset" }, { "aurora", "Aurora" },
      { "waves", "Waves" }, { "dots", "Dots" }, { Picture, "Your picture" },
    };
    return choices;
  }

  bool Draw(Renderer &renderer, int x, int y, int w, int h) {
    const string key = Appearance::GetBackdrop();
    if (key.empty() || w <= 0 || h <= 0)
      return false;

    if (key == Picture) {
      const Tga *art = ThePicture();
      if (!art)
        return false;
      DrawCovering(renderer, art, x, y, w, h);
    }
    else {
      // Made to measure, and kept while it's the same
      static Tga *art = nullptr;
      static string made;
      const double scale = Compatible::GetUIScale();
      const int pw = max(1, min(2048, static_cast<int>(w * scale))), ph = max(1, min(2048, static_cast<int>(h * scale)));
      const string wanted = key + " " + to_string(pw) + "x" + to_string(ph);
      if (wanted != made) {
        if (art)
          Tga::Release(art);
        art = Pattern(key, pw, ph, pw / double(w));
        made = wanted;
      }
      renderer.SetColor(Renderer::ToColor(255, 255, 255));
      renderer.DrawStretchedTga(art, x, y, w, h);
    }

    const int Dim[3] = { 0, 90, 165 };
    renderer.SetColor(0, 0, 0, Dim[Appearance::GetBackdropDim()]);
    renderer.DrawQuad(x, y, w, h);
    renderer.SetColor(Renderer::ToColor(255, 255, 255));
    return true;
  }

  void DrawThumbnail(Renderer &renderer, const string &key, int x, int y, int w, int h) {
    if (key == Picture) {
      if (const Tga *art = ThePicture()) {
        DrawCovering(renderer, art, x, y, w, h);
        return;
      }
      renderer.SetColor(Renderer::ToColor(0x60, 0x60, 0x60));
      renderer.DrawQuad(x, y, w, h);
      renderer.SetColor(Renderer::ToColor(255, 255, 255));
      return;
    }

    static map<string, Tga *> small;
    const string wanted = key + " " + to_string(w) + "x" + to_string(h);
    if (!small.count(wanted)) {
      // Cleared when the window's been many sizes
      if (small.size() >= 40) {
        for (auto &entry : small)
          Tga::Release(entry.second);
        small.clear();
      }
      // As it looks on a screen several times the size
      small[wanted] = Pattern(key, w * 2, h * 2, 1.0);
    }
    renderer.SetColor(Renderer::ToColor(255, 255, 255));
    renderer.DrawStretchedTga(small[wanted], x, y, w, h);
  }

  bool UsePicture(const string &path) {
    SDL_Surface *check = IMG_Load(path.c_str());
    if (!check)
      return false;
    SDL_FreeSurface(check);

    gchar *data = nullptr;
    gsize size = 0;
    if (!g_file_get_contents(path.c_str(), &data, &size, nullptr))
      return false;

    // Named by what's in it, so each profile's stays when another chooses
    gchar *sum = g_compute_checksum_for_data(G_CHECKSUM_SHA1, reinterpret_cast<const guchar *>(data), size);
    const string folder = string(g_get_user_data_dir()) + "/linthesia/backgrounds";
    g_mkdir_with_parents(folder.c_str(), 0700);
    const string kept = folder + "/" + sum;
    const bool ok = g_file_set_contents(kept.c_str(), data, size, nullptr);
    g_free(sum);
    g_free(data);
    if (!ok)
      return false;

    Appearance::SetBackdropPicture(kept);
    Appearance::SetBackdrop(Picture);
    return true;
  }
}
