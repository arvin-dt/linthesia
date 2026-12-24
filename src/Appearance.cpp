// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Appearance.h"
#include "CompatibleSystem.h"
#include "ProfileSettings.h"
#include "SystemTheme.h"
#include "Tga.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>

#include <glib/gstdio.h>
#include <SDL_ttf.h>

using namespace std;

namespace Appearance {

  const static char *Group = "appearance";

  static const Font BundledFont = { "Roboto", "" };

  static Theme theme = Dark;
  static bool light = false;

  // Dark, light
  const static int DefaultLevels[2] = { 64, 232 };
  const static int LowestLevels[2] = { 0, 168 };
  const static int HighestLevels[2] = { 96, 255 };
  static int levels[2] = { DefaultLevels[0], DefaultLevels[1] };
  const static char *LevelKeys[2] = { "dark_level", "light_level" };

  static void ResetLevels() {
    for (int i = 0; i < 2; ++i)
      levels[i] = DefaultLevels[i];
  }

  static int hue = NoHue;
  static Font font = BundledFont;

  static string backdrop, backdrop_picture;
  static int backdrop_dim = 1;
  static string note_style = "classic", hit_effect = "sparks";

  static void ResetBackdrop() {
    backdrop.clear();
    backdrop_picture.clear();
    backdrop_dim = 1;
    note_style = "classic";
    hit_effect = "sparks";
  }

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

  static bool ResolveLight() {
    if (theme != System)
      return theme == Light;

    // Without an answer, it stays dark
    return SystemTheme::Get() == SystemTheme::Light;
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
    theme = Dark;
    light = false;
    ResetLevels();
    hue = NoHue;
    font = BundledFont;
    ResetBackdrop();
    Tga::RecolorAll();
  }

  void Reload() {
    theme = Dark;
    light = false;
    ResetLevels();
    hue = NoHue;
    font = BundledFont;
    Load();
    Tga::RecolorAll();
  }

  void Load() {

    font = BundledFont;
    ResetBackdrop();
    GKeyFile *file = g_key_file_new();
    if (g_key_file_load_from_file(file, ProfileSettings::ReadPath(FileName).c_str(), G_KEY_FILE_NONE, nullptr)) {

      // Older versions only had light or not
      theme = g_key_file_get_boolean(file, Group, "light", nullptr) ? Light : Dark;
      char *name = g_key_file_get_string(file, Group, "theme", nullptr);
      const string saved_theme = name ? name : "";
      g_free(name);
      if (saved_theme == "dark") theme = Dark;
      if (saved_theme == "light") theme = Light;
      if (saved_theme == "system") theme = System;
      light = ResolveLight();

      GError *error = nullptr;
      for (int i = 0; i < 2; ++i) {
        const int level = g_key_file_get_integer(file, Group, LevelKeys[i], &error);
        if (!error && level >= LowestLevels[i] && level <= HighestLevels[i])
          levels[i] = level;
        g_clear_error(&error);
      }

      const int saved_hue = g_key_file_get_integer(file, Group, "hue", &error);
      if (!error && saved_hue >= 0 && saved_hue < 360)
        hue = saved_hue;
      g_clear_error(&error);

      // The font may have been uninstalled since, or the setting may be
      // from another machine or platform: always a path of our own, here
      char *path = g_key_file_get_string(file, Group, "font", nullptr);
      Font saved;
      string style;
      if (path && *path == '/' && ReadFont(path, saved, style))
        font = saved;
      g_free(path);

      const auto text = [&](const char *key) {
        char *value = g_key_file_get_string(file, Group, key, nullptr);
        const string result = value ? value : "";
        g_free(value);
        return result;
      };
      backdrop = text("backdrop");
      backdrop_picture = text("backdrop_picture");
      const string notes = text("note_style"), effect = text("hit_effect");
      if (!notes.empty())
        note_style = notes;
      if (!effect.empty())
        hit_effect = effect;
      const int dim = g_key_file_get_integer(file, Group, "backdrop_dim", &error);
      if (!error && dim >= 0 && dim <= 2)
        backdrop_dim = dim;
      g_clear_error(&error);
    }
    g_key_file_free(file);
  }

  void Save() {

    GKeyFile *file = g_key_file_new();
    g_key_file_set_string(file, Group, "theme", theme == System ? "system" : theme == Light ? "light" : "dark");
    g_key_file_set_boolean(file, Group, "light", light);
    for (int i = 0; i < 2; ++i)
      g_key_file_set_integer(file, Group, LevelKeys[i], levels[i]);
    g_key_file_set_integer(file, Group, "hue", hue);
    g_key_file_set_string(file, Group, "font", font.path.c_str());
    g_key_file_set_integer(file, Group, "scale", static_cast<int>(lround(Compatible::GetUIScaleOverride() * 100)));

    g_key_file_set_string(file, Group, "backdrop", backdrop.c_str());
    g_key_file_set_string(file, Group, "backdrop_picture", backdrop_picture.c_str());
    g_key_file_set_integer(file, Group, "backdrop_dim", backdrop_dim);
    g_key_file_set_string(file, Group, "note_style", note_style.c_str());
    g_key_file_set_string(file, Group, "hit_effect", hit_effect.c_str());

    GError *error = nullptr;
    if (!g_key_file_save_to_file(file, ProfileSettings::WritePath(FileName).c_str(), &error))
      cerr << "Could not save appearance: " << error->message << endl;

    g_clear_error(&error);
    g_key_file_free(file);
  }

  bool IsLight() { return light; }

  Theme GetTheme() { return theme; }

  static void UpdateLight() {
    const bool value = ResolveLight();
    if (light == value)
      return;
    light = value;
    Tga::RecolorAll();
  }

  void SetTheme(Theme value) {
    theme = value;
    UpdateLight();
  }

  void Update() {
    if (theme != System)
      return;
    SystemTheme::Poll();
    UpdateLight();
  }

  int DefaultLevel(bool of_light) { return DefaultLevels[of_light]; }
  int LowestLevel(bool of_light) { return LowestLevels[of_light]; }
  int HighestLevel(bool of_light) { return HighestLevels[of_light]; }

  int GetLevel() { return levels[light]; }

  void SetLevel(int value) {
    value = max(LowestLevels[light], min(HighestLevels[light], value));
    if (levels[light] == value)
      return;
    levels[light] = value;
    Tga::RecolorAll();
  }

  void SetShade(int level) {
    const bool want_light = (level >= LowestLevels[1]);
    if (want_light != light)
      SetTheme(want_light ? Light : Dark);
    SetLevel(level);
  }

  int GetHue() { return hue; }

  void SetHue(int value) {
    if (hue == value)
      return;
    hue = value;
    Tga::RecolorAll();
  }

  const string &GetBackdrop() { return backdrop; }
  void SetBackdrop(const string &key) { backdrop = key; }
  const string &GetBackdropPicture() { return backdrop_picture; }
  void SetBackdropPicture(const string &path) { backdrop_picture = path; }
  int GetBackdropDim() { return backdrop_dim; }
  void SetBackdropDim(int dim) { backdrop_dim = max(0, min(2, dim)); }

  const string &GetNoteStyle() { return note_style; }
  void SetNoteStyle(const string &style) { note_style = style; }
  const string &GetHitEffect() { return hit_effect; }
  void SetHitEffect(const string &effect) { hit_effect = effect; }

  const Font &GetFont() { return font; }
  void SetFont(const Font &value) { font = value; }

  static void ScanFonts(const string &dir, set<string> &seen, vector<Font> &out, int depth) {

    GDir *d = g_dir_open(dir.c_str(), 0, nullptr);
    if (!d)
      return;

    while (const char *entry = g_dir_read_name(d)) {
      const string path = dir + "/" + entry;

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
#ifdef __ANDROID__
    ScanFonts("/system/fonts", seen, fonts, 0);
#endif
#ifdef __APPLE__
    ScanFonts("/System/Library/Fonts", seen, fonts, 0);
    ScanFonts("/Library/Fonts", seen, fonts, 0);
    ScanFonts(string(g_get_home_dir()) + "/Library/Fonts", seen, fonts, 0);
#endif
    ScanFonts(string(g_get_user_data_dir()) + "/fonts", seen, fonts, 0);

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

    if (!light && hue == NoHue && levels[0] == DefaultLevels[0])
      return c;

    const double in[3] = { double(c.r), double(c.g), double(c.b) };
    const double luma = Luma(in[0], in[1], in[2]);

    // The original is drawn on gray 64, which becomes the chosen level. Shadows
    // below that stay shadows. Everything brighter goes up to white, or in the
    // light look, down to almost black.
    const double base = levels[light];
    const double text = light ? 20.0 : 255.0;
    const double level = (luma <= 64.0) ? luma * base / 64.0
                                        : base + (luma - 64.0) * (text - base) / 191.0;

    // A pale background shows a tint far more than a dark one, and glares with
    // as much of it: there it's only a hint
    const double strength = light ? 0.13 : 0.55;
    double tint[3] = { 1.0, 1.0, 1.0 };
    if (hue != NoHue) {
      const SDL_Color h = HueColor(hue);
      const double rgb[3] = { h.r / 255.0, h.g / 255.0, h.b / 255.0 };
      const double l = Luma(rgb[0], rgb[1], rgb[2]);
      for (int i = 0; i < 3; ++i)
        tint[i] = 1.0 + strength * (rgb[i] - l);
    }

    // Near white, a channel would be cut off and the tint lost: all are a
    // little darker instead
    double over = 0.0;
    if (light && hue != NoHue)
      for (int i = 0; i < 3; ++i)
        over = max(over, level * tint[i] + (in[i] - luma) - 255.0);

    Uint8 out[3];
    for (int i = 0; i < 3; ++i) {
      const double v = level * tint[i] + (in[i] - luma) - over;
      out[i] = static_cast<Uint8>(max(0.0, min(255.0, v)));
    }

    SDL_Color result = { out[0], out[1], out[2], c.a };
    return result;
  }

}; // End namespace
