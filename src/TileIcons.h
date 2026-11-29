// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __TILE_ICONS_H
#define __TILE_ICONS_H

#include <string>
#include "TrackProperties.h"

class Renderer;

// Icon, name and corner text shared by the song and folder tiles.
// Drawn relative to the renderer's offset, over an empty box.
namespace TileIcons {
  void DrawFolder(Renderer &renderer, int x, int y);
  void DrawNote(Renderer &renderer, int x, int y);

  // A page of it, 14 x 18
  void DrawSheet(Renderer &renderer, int x, int y);

  // What a track is set to do
  const static int ModeWidth = 24;
  const static int ModeHeight = 20;
  void DrawMode(Renderer &renderer, int x, int y, Track::Mode mode);

  // As large as fits in the width, shortened if it still doesn't
  void DrawName(Renderer &renderer, int x, int middle_y, int width, const std::string &name);

  void DrawTextRight(Renderer &renderer, int right_x, int middle_y, const std::string &text);
};

#endif // __TILE_ICONS_H
