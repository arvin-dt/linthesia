// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __HIT_EFFECTS_H
#define __HIT_EFFECTS_H

#include <random>
#include <string>
#include <vector>

#include <SDL.h>
#include "libmidi/MidiTypes.h"

class Renderer;

// A burst where a note is hit right on time: sparks, fire or drops
class HitEffects {
public:
  // At the middle of the key's top, for a key that wide. The kind is that of
  // Appearance::GetHitEffect; "off" adds nothing.
  void Launch(const std::string &kind, double x, double y, double key_width, SDL_Color color);
  // One mote that drifts up and away, for a key that's held
  void Rise(const std::string &kind, double x, double y, double key_width, SDL_Color color);
  void Advance(microseconds_t delta);
  void Draw(Renderer &renderer) const;

  size_t Count() const { return m_particles.size(); }

private:
  enum Kind { Spark, Flame, Drop, Flash };

  struct Particle {
    Kind kind;
    double x, y, vx, vy;
    double age, life;  // seconds
    double size;
    SDL_Color color;
    double pull;  // down, or up if below 0
  };

  std::vector<Particle> m_particles;
  std::mt19937 m_random;
};

#endif // __HIT_EFFECTS_H
