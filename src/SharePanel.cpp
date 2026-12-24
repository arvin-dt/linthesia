// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "SharePanel.h"
#include "Appearance.h"
#include "Ensemble.h"
#include "Renderer.h"
#include "TextWriter.h"

using namespace std;

const static int Width = 440, Padding = 16, Row = 40, ButtonHeight = 30;

static string Quoted(const string &title) { return "“" + title + "”"; }

bool SharePanel::CanShare() {
  return Net::Enabled() && !Net::Local().Peers().empty();
}

bool SharePanel::IsOpen() const { return m_showing != Nothing; }

void SharePanel::Open(const string &path, const string &title) {
  m_path = path;
  m_title = title;
  m_message.clear();
  m_showing = Choosing;
}

bool SharePanel::TakeOpened(string &path) {
  if (m_opened.empty())
    return false;
  path = m_opened;
  m_opened.clear();
  return true;
}

void SharePanel::Place(int width, int height, size_t rows) {
  const int h = Padding + 30 + static_cast<int>(rows) * Row + 10 + ButtonHeight + Padding;
  m_box = ButtonState((width - Width) / 2, max(60, (height - h) / 2), Width, h);
  const int bottom = m_box.y + m_box.h - Padding - ButtonHeight;
  m_close = ButtonState(m_box.x + m_box.w - Padding - 100, bottom, 100, ButtonHeight);
  m_no = ButtonState(m_box.x + Padding, bottom, 110, ButtonHeight);
  m_keep_open = ButtonState(m_box.x + m_box.w - Padding - 140, bottom, 140, ButtonHeight);
  m_keep = ButtonState(m_keep_open.x - 8 - 100, bottom, 100, ButtonHeight);
  m_send.clear();
  for (size_t i = 0; i < rows; ++i)
    m_send.push_back(ButtonState(m_box.x + m_box.w - Padding - 90, m_box.y + Padding + 30 + static_cast<int>(i) * Row + 4,
                                 90, ButtonHeight));
}

void SharePanel::Update(const MouseInfo &mouse, int width, int height) {
  // One that came, when nothing else is shown
  Ensemble::Gift gift;
  if (m_showing == Nothing && Ensemble::PeekGift(gift))
    m_showing = Offered;

  if (m_showing == Choosing || m_showing == Sending) {
    m_peers = Net::Local().Peers();
    Place(width, height, m_showing == Choosing ? max<size_t>(1, m_peers.size()) : 1);
    m_close.Update(mouse);
    if (m_close.hit) {
      m_showing = Nothing;
      return;
    }
    if (m_showing == Sending)
      return;
    for (size_t i = 0; i < m_peers.size() && i < m_send.size(); ++i) {
      m_send[i].Update(mouse);
      if (m_send[i].hit) {
        Ensemble::SendSong(m_peers[i], m_path);
        m_showing = Sending;
      }
    }
    return;
  }

  if (m_showing == Offered) {
    if (!Ensemble::PeekGift(gift)) {
      m_showing = Nothing;
      return;
    }
    Place(width, height, 1);
    for (ButtonState *b : { &m_keep, &m_keep_open, &m_no })
      b->Update(mouse);
    if (m_no.hit)
      Ensemble::DropGift();
    if (m_keep.hit || m_keep_open.hit) {
      const string kept = Ensemble::KeepGift();
      if (m_keep_open.hit)
        m_opened = kept;
    }
    if (m_no.hit || m_keep.hit || m_keep_open.hit)
      m_showing = Nothing;
  }
}

void SharePanel::Draw(Renderer &renderer, int width, int height) const {
  if (m_showing == Nothing)
    return;
  renderer.ForceTexture(0);
  // The rest, darker behind it
  renderer.SetColor(Renderer::ToColor(0, 0, 0, 0x90));
  renderer.DrawQuad(0, 0, width, height);
  renderer.SetColor(Appearance::Map(Renderer::ToColor(0xA0, 0xA0, 0xA0)));
  renderer.DrawQuad(m_box.x, m_box.y, m_box.w, m_box.h);
  renderer.SetColor(Appearance::Map(Renderer::ToColor(0x40, 0x40, 0x40)));
  renderer.DrawQuad(m_box.x + 2, m_box.y + 2, m_box.w - 4, m_box.h - 4);
  renderer.SetColor(White);

  const int x = m_box.x + Padding, inner = m_box.w - 2 * Padding;
  const auto line = [&](const string &text, int y, int size, SDL_Color color) {
    int fitted = size;
    const string shown = Layout::Fit(text, inner, fitted, 10);
    TextWriter writer(x, y, renderer, false, fitted);
    writer << Text(shown, color);
  };

  if (m_showing == Offered) {
    Ensemble::Gift gift;
    if (!Ensemble::PeekGift(gift))
      return;
    const string name = gift.name.size() > 4 ? gift.name.substr(0, gift.name.size() - 4) : gift.name;
    // Who, from which device: only one, if they're the same
    const string who = gift.from.empty() ? gift.device : gift.from;
    const string where = gift.device.empty() || gift.device == who ? "" : " from " + gift.device;
    line((who.empty() ? "Somebody" : who) + " sends you a song" + where, m_box.y + Padding, 16, White);
    line(Quoted(name), m_box.y + Padding + 30, 15, White);
    line(gift.sheet ? "With its sheet music. Keep it in My Music?" : "Keep it in My Music?", m_box.y + Padding + 54, 13, Gray);
    Layout::DrawTextButton(renderer, m_no, "No thanks");
    Layout::DrawTextButton(renderer, m_keep, "Keep");
    Layout::DrawTextButton(renderer, m_keep_open, "Keep and open", true);
    return;
  }

  line("Send " + Quoted(m_title) + " to", m_box.y + Padding, 16, White);
  if (m_showing == Sending) {
    const string status = Ensemble::Sending();
    line(status.empty() ? "Sending it..." : status, m_box.y + Padding + 38, 14, White);
  }
  else if (m_peers.empty())
    line("Nobody else is on the network now.", m_box.y + Padding + 38, 14, Gray);
  else
    for (size_t i = 0; i < m_peers.size() && i < m_send.size(); ++i) {
      const int y = m_box.y + Padding + 30 + static_cast<int>(i) * Row;
      line(m_peers[i].name, y + 10, 15, White);
      Layout::DrawIconButton(renderer, m_send[i], Layout::IconShare, "Send");
    }
  Layout::DrawTextButton(renderer, m_close, m_showing == Sending ? "Close" : "Cancel");
}
