// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __SHARE_PANEL_H
#define __SHARE_PANEL_H

#include <string>
#include <vector>

#include "GameState.h"
#include "MenuLayout.h"
#include "Ensemble.h"
#include "Network.h"

class Renderer;

// Songs, or a playlist, sent to other devices, and ones that came from
// another: in the middle of the screen, over the rest. To one, to all of them,
// or to an address, such as over a VPN. See Ensemble::SendTo.
class SharePanel {
public:
  // Songs can be sent: the network is on, which also lets an address be typed
  static bool CanShare();

  // To choose who it goes to
  void Open(const std::string &path, const std::string &title);
  void OpenPlaylist(const std::string &name, const std::vector<std::string> &songs);

  // Whether it's open, choosing, sending, or showing a song that came
  bool IsOpen() const;

  // Takes the input while it's open. One that came opens it by itself.
  void Update(const MouseInfo &mouse, int width, int height, bool enter, bool escape);
  void Close() { StopTyping(); m_showing = Nothing; }
  void Draw(Renderer &renderer, int width, int height) const;

  // The song that came was kept to be opened now: its path, once
  bool TakeOpened(std::string &path);

private:
  enum Showing { Nothing, Choosing, Sending, Offered };
  void Place(int width, int height, size_t rows, bool address);
  void Send(const std::vector<Ensemble::Recipient> &to);
  void StopTyping();

  Showing m_showing = Nothing;
  std::vector<std::string> m_paths;
  std::string m_list, m_title, m_opened;
  std::vector<Ensemble::Recipient> m_recipients;
  std::vector<ButtonState> m_send;
  ButtonState m_box, m_close, m_keep, m_keep_open, m_no, m_everyone, m_address, m_address_send;
  int m_address_top = 0;
  bool m_typing = false, m_bad_address = false;
  std::string m_message;
};

#endif // __SHARE_PANEL_H
