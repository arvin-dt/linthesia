// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "Header.h"
#include "Renderer.h"
#include "TextWriter.h"
#include "Tga.h"

using namespace std;

namespace Header {

  void DrawLogo(Renderer &renderer, const Tga *logo) {
    renderer.ForceTexture(0);
    renderer.SetColor(White);

    // Without the empty borders and the reflection
    renderer.DrawStretchedTga(logo, LogoX, ButtonY + (ButtonHeight - LogoHeight) / 2,
                              LogoWidth, LogoHeight, 40, 14, 432, 62);
  }

  void Draw(Renderer &renderer, const Tga *logo, int state_width) {
    DrawLogo(renderer, logo);

    // Clear of the controls at the top right
    const string credits = "Music: Mutopia Project (www.mutopiaproject.org) and G Major Music Theory (www.gmajormusictheory.org)";
    const int width = state_width - LogoX - (16 + ControlsWidth + 16);

    int size = 11;
    while (size > 8 && TextWriter::Width(credits, size) > width)
      --size;

    TextWriter writer(LogoX, 43, renderer, false, size);
    writer << Text(credits, Gray);
  }
};
