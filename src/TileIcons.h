// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __TILE_ICONS_H
#define __TILE_ICONS_H

#include <string>
#include <vector>
#include "TrackProperties.h"

class Renderer;

// Icon, name and corner text shared by the song and folder tiles.
// Drawn relative to the renderer's offset, over an empty box.
namespace TileIcons {
  // Gray, or one of the colors
  const static int NoColor = -1;
  const static int ColorCount = 12;
  const static int MyMusicColor = ColorCount;  // only that has it
  void DrawFolder(Renderer &renderer, int x, int y, int color = NoColor);

  // A different one for each folder beside others, as far as there are. Those
  // that come with the game always have the same, and others keep theirs
  // unless a folder comes that's before them.
  std::vector<int> FolderColors(const std::vector<std::string> &names);

  // My Music: a folder of its own color, with a note on it
  void DrawMyMusic(Renderer &renderer, int x, int y);

  // A folder that's opened elsewhere, 18 x 16
  void DrawOpenOutside(Renderer &renderer, int x, int y);

  void DrawNote(Renderer &renderer, int x, int y, int color = NoColor);

  // A magnifying glass, the size of the note
  void DrawSearch(Renderer &renderer, int x, int y);

  // Lines of a list, with a note beside them
  void DrawPlaylist(Renderer &renderer, int x, int y);

  // A page of it, 14 x 18
  void DrawSheet(Renderer &renderer, int x, int y);

  // What a track is set to do
  const static int ModeWidth = 24;
  const static int ModeHeight = 20;
  void DrawMode(Renderer &renderer, int x, int y, Track::Mode mode);

  // As large as fits in the width, shortened if it still doesn't
  // Dimmed, in gray, for what can't be used here
  void DrawName(Renderer &renderer, int x, int middle_y, int width, const std::string &name, bool dimmed = false);

  void DrawTextRight(Renderer &renderer, int right_x, int middle_y, const std::string &text);
};

#endif // __TILE_ICONS_H
