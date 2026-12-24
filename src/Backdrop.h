// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __BACKDROP_H
#define __BACKDROP_H

#include <string>
#include <vector>

class Renderer;

// What is behind the falling notes: the plain gray, a color, a pattern made
// here, or a picture of the user's. Which one is kept with the appearance.
namespace Backdrop {

  struct Choice {
    std::string key;  // empty for the plain gray
    std::string name;
  };

  // The last is the user's picture
  const std::vector<Choice> &Choices();
  extern const char *const Picture;

  // The chosen one, dimmed as chosen. False for the plain gray, or a picture
  // that can't be read: nothing is drawn then.
  bool Draw(Renderer &renderer, int x, int y, int w, int h);

  // A small one of any of them, undimmed
  void DrawThumbnail(Renderer &renderer, const std::string &key, int x, int y, int w, int h);

  // Copies a picture to the game's own folder and chooses it. False if it
  // isn't a picture that can be read.
  bool UsePicture(const std::string &path);
}

#endif // __BACKDROP_H
