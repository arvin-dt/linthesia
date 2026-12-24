// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __VOLUME_SLIDER_H
#define __VOLUME_SLIDER_H

#include "GameState.h"
#include "MenuLayout.h"

// From 0 to 2 (200%), in steps of 5%
class VolumeSlider {
public:
  const static int Width = 126;

  void Place(int x, int y);

  // Changes the volume, and saves it at the end of a drag
  void Update(const MouseInfo &mouse, double &volume);
  void Draw(Renderer &renderer, double volume) const;

  bool Dragging() const { return m_dragging; }
  bool Hovering() const { return m_bar.hovering || m_dragging; }

  static double Load();
  static void Save(double volume);

  // Louder or quieter by a step of 10%, and saves it
  static void Change(double &volume, int steps);

  // MIDI velocities only go up to 127
  static int Velocity(int velocity, double volume);

private:
  ButtonState m_bar;
  bool m_dragging = false;
};

#endif // __VOLUME_SLIDER_H
