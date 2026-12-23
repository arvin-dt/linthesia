// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __NETWORK_PANEL_H
#define __NETWORK_PANEL_H

#include <string>
#include <vector>

#include "GameState.h"
#include "MenuLayout.h"
#include "Network.h"

class Renderer;

// A small button in the header, left of Exit, and the panel it opens: the
// network switched on or off, and the other Linthesias it finds (Net::Local)
class NetworkPanel {
public:
  void Resize(int width, int height);
  // Elsewhere than left of Exit: the button there, the panel below it
  void Place(int x, int y, int width);
  // enter joins the address that's being typed
  void Update(const MouseInfo &mouse, bool enter = false);
  ~NetworkPanel() { StopTyping(); }

  // Only the button. The panel goes on top of everything else.
  void Draw(Renderer &renderer) const;
  void DrawPanel(Renderer &renderer) const;

  // While it's open, nothing else should react to input
  bool IsOpen() const { return m_open; }
  void Close() { m_open = false; m_pressed_outside = false; m_asking = Nothing; StopTyping(); }

  const std::string &Tooltip() const { return m_tooltip; }

  // Where the button starts: what's beside it in the header ends before
  int Left() const { return m_button.x; }

  // Rows of the list: more are counted, not shown
  const static int MaxRows = 6;

private:
  enum Action { None, Join, Leave };
  static Action ActionFor(const Net::Peer &peer, std::string &label);

  // In a session: whether the others are seen and heard here. Before
  // either is turned on, what comes of it is said.
  enum Asking { Nothing, ToSee, ToHear };
  void UpdateOptions(const MouseInfo &mouse);
  void DrawOptions(Renderer &renderer) const;
  int OptionsTop() const;
  static int ShownRows();
  Asking m_asking = Nothing;
  ButtonState m_see_off, m_see_on, m_hear_off, m_hear_on, m_wrong_off, m_wrong_on, m_late_off, m_late_on, m_turn_on, m_cancel;

  // Alone: a host that isn't found, as over a VPN, joined by its address
  static bool AsksAddress();
  void UpdateAddress(const MouseInfo &mouse, bool enter);
  void DrawAddress(Renderer &renderer, int y) const;
  void StopTyping();
  ButtonState m_address, m_join;
  bool m_typing = false;
  bool m_bad_address = false;

  int RowsTop() const;
  int PanelHeight() const;

  // Of the rows shown, in order
  std::vector<ButtonState> m_actions;

  ButtonState m_button;
  ButtonState m_panel;
  ButtonState m_off;
  ButtonState m_on;

  bool m_open = false;
  bool m_pressed_outside = false;
  int m_width = 0;
  std::string m_tooltip;
};

#endif // __NETWORK_PANEL_H
