// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __STAT_ICONS_H
#define __STAT_ICONS_H

class Renderer;

// Small pictures for the results, and the streak while playing. Drawn in
// their own colors, which read on light and dark.
namespace StatIcons {
  enum Icon {
    Grade,        // a medal
    Score,        // a star
    Speed,        // a gauge
    Good,         // a check
    Wrong,        // a cross
    Combo,        // a lightning bolt
    Streak,       // a flame
    Save,         // a shield, that forgives a slip
    Timing,       // a target
    TimingError,  // a stopwatch
    Waited,       // an hourglass
    Progress      // rising bars
  };

  // In a square of size, from its top left
  void Draw(Renderer &renderer, Icon icon, float x, float y, float size);
};

#endif // __STAT_ICONS_H
