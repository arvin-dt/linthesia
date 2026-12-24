// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Fireworks.h"
#include "Renderer.h"
#include "TrackProperties.h"

#include <algorithm>
#include <cmath>

using namespace std;

const static size_t MaxSparks = 400;
const static double Gravity = 90;

void Fireworks::Launch(int level, bool full, int width, int height) {
  const auto between = [&](double low, double high) {
    return uniform_real_distribution<double>(low, high)(m_random);
  };

  level = max(1, min(6, level));
  const int bursts = full ? 1 + level / 2 : 1;
  const int sparks = full ? 18 + 6 * level : 10;
  const double speed = full ? 70 + 14 * level : 45;

  const bool right_first = (m_random() % 2 == 0);
  for (int b = 0; b < bursts; ++b) {
    const bool right = ((b % 2 == 0) == right_first);
    const double x = width * (right ? between(0.74, 0.92) : between(0.08, 0.26));
    const double y = height * between(0.22, 0.42);
    const SDL_Color color = Track::ColorNoteHit[m_random() % Track::UserSelectableColorCount];

    for (int i = 0; i < sparks && m_sparks.size() < MaxSparks; ++i) {
      const double angle = 2 * M_PI * i / sparks + between(-0.1, 0.1);
      const double v = speed * between(0.55, 1.0);
      m_sparks.push_back({ x, y, v * cos(angle), v * sin(angle), b * -0.18, between(0.7, 1.2),
                           full ? 4 : 3, color });
    }
  }
}

void Fireworks::Advance(microseconds_t delta) {
  // A long frame shouldn't throw them off the screen
  const double time = min(0.1, delta / 1000000.0);
  for (Spark &s : m_sparks) {
    s.age += time;
    if (s.age < 0)
      continue;

    const double slower = exp(-1.4 * time);
    s.vx *= slower;
    s.vy = s.vy * slower + Gravity * time;
    s.x += s.vx * time;
    s.y += s.vy * time;
  }

  m_sparks.erase(remove_if(m_sparks.begin(), m_sparks.end(), [](const Spark &s) { return s.age >= s.life; }),
                 m_sparks.end());
}

void Fireworks::Draw(Renderer &renderer, int bottom) const {
  renderer.ForceTexture(0);
  for (const Spark &s : m_sparks) {
    if (s.age < 0 || s.y + s.size > bottom)
      continue;

    const int alpha = static_cast<int>(200 * (1 - s.age / s.life));
    renderer.SetColor(s.color.r, s.color.g, s.color.b, alpha);
    renderer.DrawQuad(static_cast<int>(s.x), static_cast<int>(s.y), s.size, s.size);
  }
  renderer.SetColor(255, 255, 255);
}
