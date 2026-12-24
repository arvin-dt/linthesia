// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __APPEARANCE_H
#define __APPEARANCE_H

#include <string>
#include <vector>
#include <SDL.h>

// User selectable look: light, dark or like the desktop, a color tint, and a text font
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

  // System is whichever of them the desktop uses
  enum Theme { Dark, Light, System };

  Theme GetTheme();
  void SetTheme(Theme theme);

  // Follows the desktop, if that's the theme. To be called regularly.
  void Update();

  // What the theme comes to
  bool IsLight();

  // How light the background is, up to 255. Light and dark have their own,
  // and only go as far as text can still be read.
  int DefaultLevel(bool light);
  int LowestLevel(bool light);
  int HighestLevel(bool light);

  // Of the current look
  int GetLevel();
  void SetLevel(int level);

  // A level of either look, which is switched to if needed
  void SetShade(int level);

  // NoHue, or 0-359
  int GetHue();
  void SetHue(int hue);

  // Behind the falling notes, see Backdrop: which, the file of the user's
  // picture, and how much it's dimmed (0 to 2)
  const std::string &GetBackdrop();
  void SetBackdrop(const std::string &key);
  const std::string &GetBackdropPicture();
  void SetBackdropPicture(const std::string &path);
  int GetBackdropDim();
  void SetBackdropDim(int dim);

  // "classic", "ice", "rock" or "lava"
  const std::string &GetNoteStyle();
  void SetNoteStyle(const std::string &style);
  // What a note hit on time bursts into: "sparks", "fire", "drops" or "off"
  const std::string &GetHitEffect();
  void SetHitEffect(const std::string &effect);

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
