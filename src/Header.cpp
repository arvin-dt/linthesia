// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Header.h"
#include "Renderer.h"
#include "TextWriter.h"
#include "Tga.h"

using namespace std;

namespace Header {

  void DrawLogo(Renderer &renderer, const Tga *logo, const Tga *icon) {
    renderer.ForceTexture(0);
    renderer.SetColor(White);
    const int y = ButtonY + (ButtonHeight - LogoHeight) / 2;

    // The icon, square, then only the name of the logo: without its old
    // icon, the empty borders and the reflection
    const int IconGap = 5, NameLeft = 118, NameRight = 472, NameTop = 14, NameHeight = 62;
    renderer.DrawStretchedTga(icon, LogoX, y, LogoHeight, LogoHeight);
    renderer.SetColor(White);
    renderer.DrawStretchedTga(logo, LogoX + LogoHeight + IconGap, y, LogoWidth - LogoHeight - IconGap, LogoHeight,
                              NameLeft, NameTop, NameRight - NameLeft, NameHeight);
  }

  // Where the music comes from is told in Help
  void Draw(Renderer &renderer, const Tga *logo, const Tga *icon, int) {
    DrawLogo(renderer, logo, icon);
  }
};
