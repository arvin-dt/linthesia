// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __APPEARANCE_H
#define __APPEARANCE_H

#include <string>
#include <vector>
#include <SDL.h>

// User selectable look: light or dark, a color tint, and a text font
namespace Appearance {

  // Hue used for "no tint"
  const static int NoHue = -1;

  struct Font {
    std::string name;
    std::string path;  // empty for the bundled font
  };

  // The interface scale is needed before there's a window, so it's loaded apart
  void LoadScale();
  void Load();

  // Load, when something else is already in use
  void Reload();

  // Back to the defaults
  void Reset();
  void Save();

  bool IsLight();
  void SetLight(bool light);

  // NoHue, or 0-359
  int GetHue();
  void SetHue(int hue);

  const Font &GetFont();
  void SetFont(const Font &font);

  // Usable regular-weight fonts, bundled one first. Scanned on first call.
  const std::vector<Font> &AvailableFonts();

  // Converts a color from the original dark gray look to the current one
  SDL_Color Map(SDL_Color c);

  // Pure, saturated color for a hue
  SDL_Color HueColor(int hue);
};

#endif // __APPEARANCE_H
