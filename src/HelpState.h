// -*- mode: c++; coding: utf-8 -*-

// Linthesia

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
  SharedState m_state;
  FullscreenButton m_fullscreen;
  HomeButton m_home_button;
  std::vector<ButtonState> m_tabs;
  ButtonState m_back;
  int m_topic = 0;
};

#endif // __HELP_STATE_H
