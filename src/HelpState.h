// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __HELP_STATE_H
#define __HELP_STATE_H

#include "SharedState.h"
#include "GameState.h"
#include "HomeButton.h"
#include "FullscreenButton.h"
#include "MenuLayout.h"

#include <vector>

// Describes the major features, one topic at a time
class HelpState : public GameState {
public:
  HelpState(const SharedState &state) : m_state(state) { }
  // Opened on a tab, such as "Keys"
  HelpState(const SharedState &state, const std::string &topic);

protected:
  virtual void Init();
  virtual void Update();
  virtual void Resize();
  virtual void Draw(Renderer &renderer) const;

private:
  // A topic, as large as all of it fits, or else at the smallest size that
  // reads well, from its first entry shown on
  struct Arranged {
    int size = 18, line = 0, gap = 0, text_x = 0;
    std::vector<std::vector<std::string> > texts;
    size_t shown = 0;       // how many from m_first fit
    size_t last_first = 0;  // the furthest it scrolls
  };
  Arranged Arrange() const;
  int TextTop() const;

  SharedState m_state;
  FullscreenButton m_fullscreen;
  HomeButton m_home_button;
  std::vector<ButtonState> m_tabs;
  ButtonState m_back, m_earlier, m_more;
  int m_topic = 0;
  size_t m_first = 0;
};

#endif // __HELP_STATE_H
