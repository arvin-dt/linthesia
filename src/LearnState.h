// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __LEARN_STATE_H
#define __LEARN_STATE_H

#include "SharedState.h"
#include "GameState.h"
#include "HomeButton.h"
#include "FullscreenButton.h"
#include "Learn.h"
#include "MenuLayout.h"

#include <string>
#include <vector>

// The parts of a song to practice, each a click away
class LearnState : public GameState {
public:
  LearnState(const SharedState &state) : m_state(state) { }

protected:
  virtual void Init();
  virtual void Update();
  virtual void Resize();
  virtual void Draw(Renderer &renderer) const;

private:
  struct Row {
    Learn::Part part;
    std::string heading;   // above it, if it's the first one of its kind
    ButtonState practice;
    int y = 0;
  };

  void PlaceRows();
  void Practice(const Learn::Part &part);

  SharedState m_state;
  FullscreenButton m_fullscreen;
  HomeButton m_home_button;
  ButtonState m_back, m_prev, m_next;

  Learn::Plan m_plan;
  std::string m_warning;        // what is known to be wrong with the song
  std::vector<Row> m_rows;      // of all pages
  std::vector<size_t> m_pages;  // the first row of each
  size_t m_page = 0;
};

#endif // __LEARN_STATE_H
