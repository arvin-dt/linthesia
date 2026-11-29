// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "Appearance.h"
#include "CompatibleSystem.h"
#include "ProfileSettings.h"
#include "Tga.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>

#include <glibmm.h>
#include <glib/gstdio.h>
#include <SDL_ttf.h>

using namespace std;

namespace Appearance {

  const static char *Group = "appearance";

  static const Font BundledFont = { "FreeSans", "" };

  static bool light = false;
  static int hue = NoHue;
  static Font font = BundledFont;

  const static char *FileName = "appearance.ini";

  // Opens a font to check we can draw ordinary text with it
  static bool ReadFont(const string &path, Font &out, string &style) {

    TTF_Font *f = TTF_OpenFont(path.c_str(), 16);
    if (!f)
      return false;

    bool usable = true;
    for (char c : string("AZaz09%"))
      usable = usable && TTF_GlyphIsProvided(f, c);

    const char *family = TTF_FontFaceFamilyName(f);
    const char *face = TTF_FontFaceStyleName(f);
    usable = usable && family && *family;

    // Some symbol fonts claim to have letters, but draw pictures for them
    const string name = family ? family : "";
    for (const char *symbols : { "D050000L", "Symbol", "Dingbats", "Emoji" })
      usable = usable && name.find(symbols) == string::npos;

    if (usable) {
      out.name = family;
      out.path = path;
      style = face ? face : "";
    }

    TTF_CloseFont(f);
    return usable;
  }

  void LoadScale() {
    Compatible::SetUIScaleOverride(0);

    GKeyFile *file = g_key_file_new();
    if (g_key_file_load_from_file(file, ProfileSettings::ReadPath(FileName).c_str(), G_KEY_FILE_NONE, nullptr)) {
      GError *error = nullptr;
      const int percent = g_key_file_get_integer(file, Group, "scale", &error);
      if (!error && percent >= 100 && percent <= 400)
        Compatible::SetUIScaleOverride(percent / 100.0);
      g_clear_error(&error);
    }
    g_key_file_free(file);
  }

  void Reset() {
    Compatible::SetUIScaleOverride(0);
    light = false;
    hue = NoHue;
    font = BundledFont;
    Tga::RecolorAll();
  }

  void Reload() {
    light = false;
    hue = NoHue;
    font = BundledFont;
    Load();
    Tga::RecolorAll();
  }

  void Load() {

    GKeyFile *file = g_key_file_new();
    if (g_key_file_load_from_file(file, ProfileSettings::ReadPath(FileName).c_str(), G_KEY_FILE_NONE, nullptr)) {

      light = g_key_file_get_boolean(file, Group, "light", nullptr);

      GError *error = nullptr;
      const int saved_hue = g_key_file_get_integer(file, Group, "hue", &error);
      if (!error && saved_hue >= 0 && saved_hue < 360)
        hue = saved_hue;
      g_clear_error(&error);

      // The font may have been uninstalled since
      char *path = g_key_file_get_string(file, Group, "font", nullptr);
      Font saved;
      string style;
      if (path && *path && ReadFont(path, saved, style))
        font = saved;
      g_free(path);
    }
    g_key_file_free(file);
  }

  void Save() {

    GKeyFile *file = g_key_file_new();
    g_key_file_set_boolean(file, Group, "light", light);
    g_key_file_set_integer(file, Group, "hue", hue);
    g_key_file_set_string(file, Group, "font", font.path.c_str());
    g_key_file_set_integer(file, Group, "scale", static_cast<int>(lround(Compatible::GetUIScaleOverride() * 100)));

    GError *error = nullptr;
    if (!g_key_file_save_to_file(file, ProfileSettings::WritePath(FileName).c_str(), &error))
      cerr << "Could not save appearance: " << error->message << endl;

    g_clear_error(&error);
    g_key_file_free(file);
  }

  bool IsLight() { return light; }

  void SetLight(bool value) {
    if (light == value)
      return;
    light = value;
    Tga::RecolorAll();
  }

  int GetHue() { return hue; }

  void SetHue(int value) {
    if (hue == value)
      return;
    hue = value;
    Tga::RecolorAll();
  }

  const Font &GetFont() { return font; }
  void SetFont(const Font &value) { font = value; }

  static void ScanFonts(const string &dir, set<string> &seen, vector<Font> &out, int depth) {

    GDir *d = g_dir_open(dir.c_str(), 0, nullptr);
    if (!d)
      return;

    while (const char *entry = g_dir_read_name(d)) {
      const string path = Glib::build_filename(dir, entry);

      if (g_file_test(path.c_str(), G_FILE_TEST_IS_DIR)) {
        if (depth < 6)
          ScanFonts(path, seen, out, depth + 1);
        continue;
      }

      if (!g_str_has_suffix(entry, ".ttf") && !g_str_has_suffix(entry, ".otf"))
        continue;

      Font f;
      string style;
      if (!ReadFont(path, f, style))
        continue;

      if (style != "Regular" && style != "Book" && style != "Roman")
        continue;

      if (seen.insert(f.name).second)
        out.push_back(f);
    }
    g_dir_close(d);
  }

  const vector<Font> &AvailableFonts() {

    static vector<Font> fonts;
    if (!fonts.empty())
      return fonts;

    set<string> seen;
    seen.insert(BundledFont.name);
    ScanFonts("/usr/share/fonts", seen, fonts, 0);
    ScanFonts("/usr/local/share/fonts", seen, fonts, 0);
    ScanFonts(Glib::build_filename(Glib::get_user_data_dir(), "fonts"), seen, fonts, 0);

    sort(fonts.begin(), fonts.end(),
         [](const Font &a, const Font &b) { return a.name < b.name; });
    fonts.insert(fonts.begin(), BundledFont);
    return fonts;
  }

  SDL_Color HueColor(int h) {

    auto channel = [h](int offset) {
      const double k = fmod(offset + h / 60.0, 6.0);
      const double v = 1.0 - max(0.0, min(min(k, 4.0 - k), 1.0));
      return static_cast<Uint8>(lround(v * 255));
    };
    SDL_Color c = { channel(5), channel(3), channel(1), 0xFF };
    return c;
  }

  static double Luma(double r, double g, double b) {
    return 0.299 * r + 0.587 * g + 0.114 * b;
  }

  SDL_Color Map(SDL_Color c) {

    if (!light && hue == NoHue)
      return c;

    const double in[3] = { double(c.r), double(c.g), double(c.b) };
    const double luma = Luma(in[0], in[1], in[2]);

    // The dark look is drawn on gray 64. For the light one, shadows below that
    // stay shadows, and everything brighter than it becomes darker instead.
    double level = luma;
    if (light)
      level = (luma <= 64.0) ? luma * 232.0 / 64.0
                             : 232.0 - (luma - 64.0) * 212.0 / 191.0;

    double tint[3] = { 1.0, 1.0, 1.0 };
    if (hue != NoHue) {
      const SDL_Color h = HueColor(hue);
      const double rgb[3] = { h.r / 255.0, h.g / 255.0, h.b / 255.0 };
      const double l = Luma(rgb[0], rgb[1], rgb[2]);
      for (int i = 0; i < 3; ++i)
        tint[i] = 1.0 + 0.55 * (rgb[i] - l);
    }

    Uint8 out[3];
    for (int i = 0; i < 3; ++i) {
      const double v = level * tint[i] + (in[i] - luma);
      out[i] = static_cast<Uint8>(max(0.0, min(255.0, v)));
    }

    SDL_Color result = { out[0], out[1], out[2], c.a };
    return result;
  }

}; // End namespace
