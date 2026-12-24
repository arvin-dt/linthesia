// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __HEADER_H
#define __HEADER_H

class Renderer;
class Tga;

// The logo and music credits, at the top left of every screen but the playing one
namespace Header {
  const static int LogoX = 16;
  const static int LogoWidth = 160;
  const static int LogoHeight = 23;

  // The logo leads home, like the button at the bottom left
  const static int ButtonY = 8;
  const static int ButtonHeight = 34;

  // Where text beside the logo goes
  const static int TextX = LogoX + LogoWidth + 16;

  // Buttons at the top right: theme, progress and profile
  const static int ControlWidth = 126;
  const static int ControlGap = 6;
  const static int ControlsWidth = 3*ControlWidth + 2*ControlGap;

  // Left edge of one of them, counted from the right
  inline int ControlX(int index, int state_width) {
    return state_width - LogoX - ControlWidth - index * (ControlWidth + ControlGap);
  }

  // The icon, and the name from the logo
  void DrawLogo(Renderer &renderer, const Tga *logo, const Tga *icon);

  // Logo and credits
  void Draw(Renderer &renderer, const Tga *logo, const Tga *icon, int state_width);
};

#endif // __HEADER_H
