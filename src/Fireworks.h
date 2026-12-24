// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __FIREWORKS_H
#define __FIREWORKS_H

#include <random>
#include <vector>

#include <SDL.h>
#include "libmidi/MidiTypes.h"

class Renderer;

// A short reward above the keys. Pale, and off to the
// sides, to not hide the notes that come next.
class Fireworks {
public:
  // Full ones grow with the level. The others are only a few sparks.
  void Launch(int level, bool full, int width, int height);
  void Advance(microseconds_t delta);

  // Stays above bottom
  void Draw(Renderer &renderer, int bottom) const;

  bool Active() const { return !m_sparks.empty(); }
  size_t Count() const { return m_sparks.size(); }

private:
  struct Spark {
    double x, y, vx, vy;
    double age, life;  // seconds. A negative age is a delay.
    int size;
    SDL_Color color;
  };

  std::vector<Spark> m_sparks;
  std::mt19937 m_random;
};

#endif // __FIREWORKS_H
