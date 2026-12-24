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
#include "Network.h"

class Renderer;

// A song sent to another device on the network, and one that came from
// another: in the middle of the screen, over the rest. See Ensemble::SendSong.
class SharePanel {
public:
  // A song can be sent: the network is on, and others are on it
  static bool CanShare();

  // To choose who it goes to
  void Open(const std::string &path, const std::string &title);

  // Whether it's open, choosing, sending, or showing a song that came
  bool IsOpen() const;

  // Takes the input while it's open. One that came opens it by itself.
  void Update(const MouseInfo &mouse, int width, int height);
  void Draw(Renderer &renderer, int width, int height) const;

  // The song that came was kept to be opened now: its path, once
  bool TakeOpened(std::string &path);

private:
  enum Showing { Nothing, Choosing, Sending, Offered };
  void Place(int width, int height, size_t rows);

  Showing m_showing = Nothing;
  std::string m_path, m_title, m_opened;
  std::vector<Net::Peer> m_peers;
  std::vector<ButtonState> m_send;
  ButtonState m_box, m_close, m_keep, m_keep_open, m_no;
  std::string m_message;
};

#endif // __SHARE_PANEL_H
