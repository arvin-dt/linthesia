// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __AVATAR_H
#define __AVATAR_H

#include <string>

class Renderer;

// The picture of a profile: one of those in graphics/avatars.png (made by
// extra/make-avatars.py), or one of the user's, cut round. It's kept as its
// number from 1, or the path of its file; nothing, until one is chosen.
namespace Avatar {

  // Of those that come with the game
  const static int Count = 16;

  std::string Get(long long profile);
  void Set(long long profile, const std::string &picture);

  // Without one, or if it can't be read, a circle with the name's initial
  void Draw(Renderer &renderer, const std::string &picture, const std::string &name, int x, int y, int size);

  // Makes a round copy of a picture, to be given to Set. Nothing if it
  // isn't a picture that can be read.
  std::string FromFile(const std::string &path);
}

#endif // __AVATAR_H
