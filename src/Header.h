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
  const static int BackX = HomeX + 40 + 6;
  const static int BackWidth = 60;

  void DrawLogo(Renderer &renderer, const Tga *logo);

  // Logo and credits
  void Draw(Renderer &renderer, const Tga *logo, int state_width);
};

#endif // __HEADER_H
