// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Avatar.h"
#include "DataPaths.h"
#include "MenuLayout.h"
#include "ProfileSettings.h"
#include "Renderer.h"
#include "TextWriter.h"
#include "Tga.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <vector>

#include <glib.h>
#include <glib/gstdio.h>
#include <SDL_image.h>

using namespace std;

namespace {

  const int Cell = 128, Columns = 4;
  const char *const File = "avatar.ini", *const Group = "avatar";

  // Read once, and kept
  const Tga *Built() {
    static Tga *art = nullptr;
    if (!art) {
      // Not as the interface's pictures are loaded, which the theme recolors
      art = Tga::LoadPicture(DataPaths::Graphics() + "/avatars.png");
      if (art)
        art->SetSmooth(true);
    }
    return art;
  }

  const Tga *Own(const string &path) {
    static map<string, Tga *> read;
    const auto known = read.find(path);
    if (known != read.end())
      return known->second;

    Tga *art = Tga::LoadPicture(path);
    if (art)
      art->SetSmooth(true);
    read[path] = art;
    return art;
  }
}

namespace Avatar {

  string Get(long long profile) {
    GKeyFile *file = g_key_file_new();
    string picture;
    if (g_key_file_load_from_file(file, ProfileSettings::PathOf(profile, File).c_str(), G_KEY_FILE_NONE, nullptr)) {
      char *value = g_key_file_get_string(file, Group, "picture", nullptr);
      picture = value ? value : "";
      g_free(value);
    }
    g_key_file_free(file);
    return picture;
  }

  void Set(long long profile, const string &picture) {
    const string path = ProfileSettings::PathOf(profile, File);
    gchar *folder = g_path_get_dirname(path.c_str());
    g_mkdir_with_parents(folder, 0700);
    g_free(folder);

    GKeyFile *file = g_key_file_new();
    g_key_file_set_string(file, Group, "picture", picture.c_str());
    g_key_file_save_to_file(file, path.c_str(), nullptr);
    g_key_file_free(file);
  }

  void Draw(Renderer &renderer, const string &picture, const string &name, int x, int y, int size) {
    const int number = atoi(picture.c_str());
    const Tga *own = (!picture.empty() && picture[0] == '/') ? Own(picture) : nullptr;

    renderer.SetColor(Renderer::ToColor(255, 255, 255));
    if (own) {
      renderer.DrawStretchedTga(own, x, y, size, size);
      return;
    }
    if (number >= 1 && number <= Count && Built()) {
      const int i = number - 1;
      renderer.DrawStretchedTga(Built(), x, y, size, size, i % Columns * Cell, i / Columns * Cell, Cell, Cell);
      return;
    }

    vector<pair<float, float> > circle;
    for (int i = 0; i < 32; ++i) {
      const double a = 2 * M_PI * i / 32;
      circle.push_back(make_pair(static_cast<float>(x + size / 2.0 + cos(a) * size / 2.0),
                                 static_cast<float>(y + size / 2.0 + sin(a) * size / 2.0)));
    }
    renderer.ForceTexture(0);
    renderer.SetColor(Renderer::ToColor(0x60, 0x70, 0x90));
    renderer.DrawPolygon(circle);
    renderer.SetColor(Renderer::ToColor(255, 255, 255));

    if (name.empty())
      return;
    // The first letter, which may be several bytes
    size_t length = 1;
    while (length < name.size() && (static_cast<unsigned char>(name[length]) & 0xC0) == 0x80)
      ++length;
    string initial = name.substr(0, length);
    if (length == 1)
      initial[0] = static_cast<char>(toupper(static_cast<unsigned char>(initial[0])));
    const int letter = size * 3 / 5;
    TextWriter writer(x + size / 2, y + size / 2 - letter * 2 / 3, renderer, true, letter);
    writer.keep_colors() << Text(initial, Renderer::ToColor(255, 255, 255));
  }

  string FromFile(const string &path) {
    SDL_Surface *file = IMG_Load(path.c_str());
    if (!file)
      return "";
    SDL_Surface *source = SDL_ConvertSurfaceFormat(file, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_Surface *round = SDL_CreateRGBSurfaceWithFormat(0, Cell, Cell, 32, SDL_PIXELFORMAT_RGBA32);
    SDL_FreeSurface(file);
    if (!source || !round) {
      SDL_FreeSurface(source);
      SDL_FreeSurface(round);
      return "";
    }

    // The middle square, each pixel the average of those it covers
    const int side = min(source->w, source->h);
    const int left = (source->w - side) / 2, top = (source->h - side) / 2;
    for (int y = 0; y < Cell; ++y) {
      Uint8 *out = static_cast<Uint8 *>(round->pixels) + y * round->pitch;
      for (int x = 0; x < Cell; ++x, out += 4) {
        const int x0 = left + x * side / Cell, x1 = max(x0 + 1, left + (x + 1) * side / Cell);
        const int y0 = top + y * side / Cell, y1 = max(y0 + 1, top + (y + 1) * side / Cell);
        unsigned long long sum[3] = { 0, 0, 0 };
        for (int sy = y0; sy < y1; ++sy) {
          const Uint8 *in = static_cast<const Uint8 *>(source->pixels) + sy * source->pitch + x0 * 4;
          for (int sx = x0; sx < x1; ++sx, in += 4)
            for (int c = 0; c < 3; ++c)
              sum[c] += in[c];
        }
        const unsigned long long count = static_cast<unsigned long long>(x1 - x0) * (y1 - y0);
        for (int c = 0; c < 3; ++c)
          out[c] = static_cast<Uint8>(sum[c] / count);
        const double away = hypot(x + 0.5 - Cell / 2.0, y + 0.5 - Cell / 2.0);
        out[3] = static_cast<Uint8>(255 * max(0.0, min(1.0, Cell / 2.0 - away)));
      }
    }
    SDL_FreeSurface(source);

    // Named by what's in it: another picture is another file
    gchar *sum = g_compute_checksum_for_data(G_CHECKSUM_SHA1, static_cast<const guchar *>(round->pixels),
                                             static_cast<gsize>(round->pitch) * Cell);
    const string folder = string(g_get_user_data_dir()) + "/linthesia/avatars";
    g_mkdir_with_parents(folder.c_str(), 0700);
    const string kept = folder + "/" + sum + ".png";
    g_free(sum);
    const bool ok = IMG_SavePNG(round, kept.c_str()) == 0;
    SDL_FreeSurface(round);
    return ok ? kept : "";
  }
}
