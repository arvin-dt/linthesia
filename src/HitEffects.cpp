// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "HitEffects.h"
#include "Appearance.h"
#include "Renderer.h"
#include "Tga.h"

#include <algorithm>
#include <cmath>

using namespace std;

namespace {

  const size_t MaxParticles = 700;
  const int DotSize = 64;

  // A soft round dot, white, for any color to be given
  const Tga *Dot() {
    static Tga *dot = nullptr;
    if (!dot) {
      vector<unsigned char> pixels(DotSize * DotSize * 4, 0xFF);
      for (int y = 0; y < DotSize; ++y)
        for (int x = 0; x < DotSize; ++x) {
          const double away = hypot(x + 0.5 - DotSize / 2.0, y + 0.5 - DotSize / 2.0) / (DotSize / 2.0);
          const double a = max(0.0, 1.0 - away);
          pixels[(y * DotSize + x) * 4 + 3] = static_cast<unsigned char>(255 * min(1.0, a * a * 2.2));
        }
      dot = Tga::FromPixels(pixels.data(), DotSize, DotSize);
      dot->SetSmooth(true);
    }
    return dot;
  }

  SDL_Color Mix(SDL_Color a, SDL_Color b, double t) {
    t = max(0.0, min(1.0, t));
    return Renderer::ToColor(static_cast<int>(a.r + (b.r - a.r) * t), static_cast<int>(a.g + (b.g - a.g) * t),
                             static_cast<int>(a.b + (b.b - a.b) * t));
  }
}

void HitEffects::Launch(const string &kind, double x, double y, double key_width, SDL_Color color) {
  if (kind == "off")
    return;
  const auto between = [&](double low, double high) {
    return uniform_real_distribution<double>(low, high)(m_random);
  };
  // Not so small on narrow keys that they are missed
  const double s = max(1.3, min(2.8, key_width / 14.0));
  const auto add = [&](Kind k, double px, double py, double vx, double vy, double life, double size, SDL_Color c) {
    if (m_particles.size() < MaxParticles)
      m_particles.push_back({ k, px, py, vx, vy, 0, life, size, c,
                              k == Flame ? -90.0 : k == Flash ? 0.0 : 620.0 });
  };
  const SDL_Color white = Renderer::ToColor(255, 255, 255);

  add(Flash, x, y, 0, 0, 0.22, max(key_width * 2.8, 64.0), Mix(color, white, 0.35));

  if (kind == "fire") {
    for (int i = 0; i < 22; ++i)
      add(Flame, x + between(-0.45, 0.45) * key_width, y - between(0, 8), between(-18, 18) * s,
          between(-190, -50) * s, between(0.30, 0.70), between(12, 22) * s, color);
  }
  else if (kind == "drops") {
    const SDL_Color water = Mix(color, Renderer::ToColor(150, 215, 255), 0.55);
    for (int i = 0; i < 16; ++i) {
      const double angle = between(-1.0, 1.0), speed = between(110, 270) * s;
      add(Drop, x, y, speed * sin(angle), -speed * cos(angle), between(0.40, 0.70), between(5, 9) * s,
          Mix(water, white, between(0, 0.4)));
    }
  }
  else {
    for (int i = 0; i < 20; ++i) {
      const double angle = between(-1.35, 1.35), speed = between(100, 330) * s;
      add(Spark, x, y, speed * sin(angle), -speed * cos(angle), between(0.25, 0.55), between(5, 9) * s,
          Mix(Renderer::ToColor(255, 215, 120), i % 2 ? white : color, between(0.2, 0.8)));
    }
  }
}

void HitEffects::Rise(const string &kind, double x, double y, double key_width, SDL_Color color) {
  if (kind == "off" || m_particles.size() >= MaxParticles)
    return;
  const auto between = [&](double low, double high) {
    return uniform_real_distribution<double>(low, high)(m_random);
  };
  const double s = max(1.0, min(2.2, key_width / 18.0));
  Particle p = { Spark, x + between(-0.4, 0.4) * key_width, y - between(0, 6), between(-35, 35) * s,
                 -between(100, 190) * s, 0, between(0.9, 1.6), between(5, 8) * s,
                 Mix(color, Renderer::ToColor(255, 255, 255), between(0, 0.5)), -30 };
  if (kind == "fire") {
    p.kind = Flame;
    p.life = between(0.6, 1.1);
    p.size = between(10, 17) * s;
    p.vx *= 0.5;
    p.pull = -70;
  }
  else if (kind == "drops") {
    // Bubbles, slowing as they go
    p.kind = Drop;
    p.color = Mix(p.color, Renderer::ToColor(150, 215, 255), 0.55);
    p.size = between(5, 9) * s;
    p.pull = 45;
  }
  m_particles.push_back(p);
}

void HitEffects::Advance(microseconds_t delta) {
  // A long frame shouldn't throw them off the screen
  const double time = min(0.1, delta / 1000000.0);
  for (Particle &p : m_particles) {
    p.age += time;
    p.vy += p.pull * time;
    p.x += p.vx * time;
    p.y += p.vy * time;
  }
  m_particles.erase(remove_if(m_particles.begin(), m_particles.end(),
                              [](const Particle &p) { return p.age >= p.life; }),
                    m_particles.end());
}

void HitEffects::Draw(Renderer &renderer) const {
  if (m_particles.empty())
    return;
  const Tga *dot = Dot();

  // Added light can't be seen on a light background: there they cover it too,
  // in deeper colors
  const bool light = Appearance::IsLight();
  const auto draw = [&](double x, double y, double w, double h, SDL_Color c, double alpha) {
    if (light)
      c = Renderer::ToColor(c.r * 85 / 100, c.g * 62 / 100, c.b * 50 / 100);
    renderer.SetColor(c.r, c.g, c.b, static_cast<int>(255 * max(0.0, min(1.0, alpha))));
    renderer.DrawStretchedTga(dot, static_cast<int>(x - w / 2), static_cast<int>(y - h / 2),
                              static_cast<int>(w), static_cast<int>(h));
  };

  // Light adds to what's behind it; water covers it
  for (int pass = 0; pass < 2; ++pass) {
    SDL_SetTextureBlendMode(dot->GetId(), pass || light ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_ADD);
    for (const Particle &p : m_particles) {
      if ((p.kind == Drop) != (pass == 1))
        continue;
      const double left = 1.0 - p.age / p.life;
      switch (p.kind) {
      case Flash:
        draw(p.x, p.y, p.size * (1.4 - 0.4 * left), p.size * 0.6, p.color, left);
        break;
      case Flame: {
        // Yellow, then orange, then red, and smaller
        const SDL_Color c = left > 0.55 ? Mix(Renderer::ToColor(255, 120, 20), Renderer::ToColor(255, 230, 120), (left - 0.55) * 2.2)
                                        : Mix(Renderer::ToColor(190, 30, 10), Renderer::ToColor(255, 120, 20), left * 1.8);
        draw(p.x, p.y, p.size * (0.4 + 0.6 * left), p.size * (0.6 + 0.9 * left), c, 0.25 + 0.75 * left);
        break;
      }
      case Drop:
        draw(p.x, p.y, p.size, p.size * 1.7, p.color, min(1.0, left * 2));
        break;
      default:
        // Bright in the middle, with a glow around
        draw(p.x, p.y, p.size * 2.2, p.size * 2.2, p.color, left * 0.5);
        draw(p.x, p.y, p.size, p.size, p.color, left * 1.5);
        break;
      }
    }
  }
  SDL_SetTextureBlendMode(dot->GetId(), SDL_BLENDMODE_BLEND);
  renderer.SetColor(Renderer::ToColor(255, 255, 255));
}
