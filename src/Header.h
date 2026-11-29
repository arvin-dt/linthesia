// -*- mode: c++; coding: utf-8 -*-

// Linthesia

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

  // Where the buttons beside the logo go
  const static int HomeX = LogoX + LogoWidth + 10;
  const static int ButtonY = 8;
  const static int ButtonHeight = 34;
  const static int TextX = HomeX + 40 + 6;

  // Buttons at the top right: theme, progress and profile
  const static int ControlWidth = 126;
  const static int ControlGap = 6;
  const static int ControlsWidth = 3*ControlWidth + 2*ControlGap;

  // Left edge of one of them, counted from the right
  inline int ControlX(int index, int state_width) {
    return state_width - LogoX - ControlWidth - index * (ControlWidth + ControlGap);
  }

  void DrawLogo(Renderer &renderer, const Tga *logo);

  // Logo and credits
  void Draw(Renderer &renderer, const Tga *logo, int state_width);
};

#endif // __HEADER_H
