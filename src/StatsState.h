// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __STATS_STATE_H
#define __STATS_STATE_H

#include "SharedState.h"
#include "GameState.h"
#include "Ensemble.h"

#include <string>
#include <vector>
#include "HomeButton.h"
#include "FullscreenButton.h"
#include "HitEffects.h"
#include "MenuLayout.h"

class StatsState : public GameState {
public:

  StatsState(const SharedState &state) :
    m_state(state) {
  }

protected:
  virtual void Init();
  virtual void Update();
  virtual void Resize();
  virtual void Draw(Renderer &renderer) const;

private:
  ButtonState m_continue_button;

  // The piano's keys as during play: holding the lowest one, the second
  // white key above it plays the song again, the third goes back. 0 if none.
  int PianoCommand();
  bool m_lowest_held = false;
  ButtonState m_back_button;

  // Played with others: how all of them did, or only this one in detail
  void DrawEveryone(Renderer &renderer) const;
  bool m_everyone = false;
  ButtonState m_everyone_button, m_yours_button;
  std::vector<Ensemble::Score> m_scores;

  std::string m_tooltip;

  // For good timing, the bursts of play go off again: from 1 to 3 by the
  // share of the song's notes hit on time, 0 below half of them
  void Celebrate();
  int m_timing_tier = 0;
  int m_volleys_left = 0;
  long long m_next_volley = 0;  // microseconds from now
  HitEffects m_celebration;

  SharedState m_state;
  FullscreenButton m_fullscreen;
  HomeButton m_home_button;
};

#endif // __STATS_STATE_H
