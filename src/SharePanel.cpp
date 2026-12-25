// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "SharePanel.h"
#include "Appearance.h"
#include "Ensemble.h"
#include "Renderer.h"
#include "TextWriter.h"
#include "ProfilePanel.h"

using namespace std;

const static int Width = 440, Padding = 16, Row = 40, ButtonHeight = 30, AddressHeight = 56, MostRows = 6;
const static size_t MaxAddressLength = 21;

static string s_last_address;

static string Quoted(const string &title) { return "“" + title + "”"; }

bool SharePanel::CanShare() {
  return Net::Enabled();
}

bool SharePanel::IsOpen() const { return m_showing != Nothing; }

void SharePanel::Open(const string &path, const string &title) {
  m_paths.assign(1, path);
  m_list.clear();
  m_title = title;
  m_message.clear();
  m_bad_address = false;
  m_showing = Choosing;
}

void SharePanel::OpenPlaylist(const string &name, const vector<string> &songs) {
  m_paths = songs;
  m_list = name;
  m_title = name;
  m_message.clear();
  m_bad_address = false;
  m_showing = Choosing;
}

bool SharePanel::TakeOpened(string &path) {
  if (m_opened.empty())
    return false;
  path = m_opened;
  m_opened.clear();
  return true;
}

void SharePanel::StopTyping() {
  if (m_typing)
    TextInput::End();
  m_typing = false;
}

void SharePanel::Place(int width, int height, size_t rows, bool address) {
  const int h = Padding + 30 + static_cast<int>(rows) * Row + 10 + (address ? AddressHeight + 10 : 0) + ButtonHeight + Padding;
  m_box = ButtonState((width - Width) / 2, max(60, (height - h) / 2), Width, h);
  const int bottom = m_box.y + m_box.h - Padding - ButtonHeight;
  m_close = ButtonState(m_box.x + m_box.w - Padding - 100, bottom, 100, ButtonHeight);
  m_no = ButtonState(m_box.x + Padding, bottom, 110, ButtonHeight);
  m_keep_open = ButtonState(m_box.x + m_box.w - Padding - 140, bottom, 140, ButtonHeight);
  m_keep = ButtonState(m_keep_open.x - 8 - 100, bottom, 100, ButtonHeight);
  m_send.clear();
  const int top = m_box.y + Padding + 30;
  m_everyone = ButtonState();
  size_t first = 0;
  // All of them, as the first row, when there's more than one
  if (m_recipients.size() > 1) {
    m_everyone = ButtonState(m_box.x + m_box.w - Padding - 90, top + 4, 90, ButtonHeight);
    first = 1;
  }
  for (size_t i = 0; i < min<size_t>(rows, MostRows); ++i)
    m_send.push_back(ButtonState(m_box.x + m_box.w - Padding - 90, top + static_cast<int>(i + first) * Row + 4, 90, ButtonHeight));
  m_address_top = top + static_cast<int>(rows + first) * Row + 10;
  m_address = ButtonState(m_box.x + Padding, m_address_top + 20, m_box.w - 2 * Padding - 90 - 8, 30);
  m_address_send = ButtonState(m_box.x + m_box.w - Padding - 90, m_address_top + 20, 90, 30);
}

void SharePanel::Send(const vector<Ensemble::Recipient> &to) {
  Ensemble::SendTo(to, m_paths, m_list);
  StopTyping();
  m_showing = Sending;
}

void SharePanel::Update(const MouseInfo &mouse, int width, int height, bool enter, bool escape) {
  // One that came, when nothing else is shown
  Ensemble::Gift gift;
  if (m_showing == Nothing && Ensemble::PeekGift(gift))
    m_showing = Offered;

  if (m_showing == Choosing || m_showing == Sending) {
    m_recipients = Ensemble::Recipients();
    const size_t shown = min<size_t>(MostRows, max<size_t>(1, m_recipients.size()));
    if (m_showing == Choosing)
      Place(width, height, shown, true);
    else
      Place(width, height, 1, false);
    m_close.Update(mouse);
    if (m_close.hit || (escape && !m_typing)) {
      StopTyping();
      m_showing = Nothing;
      return;
    }
    if (m_showing == Sending)
      return;

    if (escape)
      StopTyping();

    if (m_recipients.size() > 1) {
      m_everyone.Update(mouse);
      if (m_everyone.hit) {
        Send(m_recipients);
        return;
      }
    }
    for (size_t i = 0; i < m_recipients.size() && i < m_send.size(); ++i) {
      m_send[i].Update(mouse);
      if (m_send[i].hit) {
        Send(vector<Ensemble::Recipient>(1, m_recipients[i]));
        return;
      }
    }

    m_address.Update(mouse);
    m_address_send.Update(mouse);
    if (m_address.hit && !m_typing) {
      TextInput::Begin(s_last_address, MaxAddressLength, true);
      m_typing = true;
    }
    if (m_address_send.hit || (m_typing && enter)) {
      const string text = m_typing ? TextInput::Text() : s_last_address;
      Ensemble::Recipient there;
      m_bad_address = !Ensemble::AtAddress(text, there);
      if (!m_bad_address) {
        s_last_address = text;
        Send(vector<Ensemble::Recipient>(1, there));
      }
    }
    return;
  }

  if (m_showing == Offered) {
    if (!Ensemble::PeekGift(gift)) {
      m_showing = Nothing;
      return;
    }
    Place(width, height, 1, false);
    for (ButtonState *b : { &m_keep, &m_keep_open, &m_no })
      b->Update(mouse);
    // A playlist is kept as it is
    const bool keep_open = m_keep_open.hit && gift.list.empty();
    const bool keep = gift.list.empty() ? m_keep.hit : m_keep_open.hit;
    if (m_no.hit)
      Ensemble::DropGift();
    if (keep || keep_open) {
      const string kept = Ensemble::KeepGift();
      if (keep_open)
        m_opened = kept;
    }
    if (m_no.hit || keep || keep_open)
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
    if (!gift.list.empty()) {
      const string songs = to_string(gift.paths.size()) + (gift.paths.size() == 1 ? " song" : " songs");
      line((who.empty() ? "Somebody" : who) + " sends you a playlist" + where, m_box.y + Padding, 16, White);
      line(Quoted(gift.list) + ", " + songs, m_box.y + Padding + 30, 15, White);
      line(gift.sheet ? "With sheet music. Keep them in My Music, in a playlist?" : "Keep them in My Music, in a playlist?",
           m_box.y + Padding + 54, 13, Gray);
      Layout::DrawTextButton(renderer, m_no, "No thanks");
      Layout::DrawTextButton(renderer, m_keep_open, "Keep", true);
      return;
    }
    line((who.empty() ? "Somebody" : who) + " sends you a song" + where, m_box.y + Padding, 16, White);
    line(Quoted(name), m_box.y + Padding + 30, 15, White);
    line(gift.sheet ? "With its sheet music. Keep it in My Music?" : "Keep it in My Music?", m_box.y + Padding + 54, 13, Gray);
    Layout::DrawTextButton(renderer, m_no, "No thanks");
    Layout::DrawTextButton(renderer, m_keep, "Keep");
    Layout::DrawTextButton(renderer, m_keep_open, "Keep and open", true);
    return;
  }

  const string what = m_list.empty() ? Quoted(m_title)
                    : "the playlist " + Quoted(m_title) + " (" + to_string(m_paths.size()) + (m_paths.size() == 1 ? " song)" : " songs)");
  line("Send " + what + " to", m_box.y + Padding, 16, White);
  if (m_showing == Sending) {
    const string status = Ensemble::Sending();
    line(status.empty() ? "Sending it..." : status, m_box.y + Padding + 38, 14, White);
  }
  else {
    const int top = m_box.y + Padding + 30;
    const bool all = m_recipients.size() > 1;
    if (m_recipients.empty())
      line("Nobody else was found on the network.", top + 10, 14, Gray);
    if (all) {
      line("Everyone (" + to_string(m_recipients.size()) + " devices)", top + 10, 15, White);
      Layout::DrawIconButton(renderer, m_everyone, Layout::IconShare, "Send");
    }
    for (size_t i = 0; i < m_recipients.size() && i < m_send.size(); ++i) {
      const int y = top + static_cast<int>(i + (all ? 1 : 0)) * Row;
      line(m_recipients[i].name + (m_recipients[i].in_session ? "  (in the session)" : ""), y + 10, 15, White);
      Layout::DrawIconButton(renderer, m_send[i], Layout::IconShare, "Send");
    }
    line(m_bad_address ? "That isn't an address, such as 100.64.0.5" : "Or an address, such as over a VPN:",
         m_address_top, 13, m_bad_address ? White : Gray);
    Layout::DrawButtonBox(renderer, m_address, m_typing && TextInput::IsSelected());
    const string address = m_typing ? TextInput::Text() + (TextInput::IsSelected() ? "" : "_") : s_last_address;
    {
      int size = 14;
      TextWriter writer(m_address.x + 8, m_address.y + 6, renderer, false, size);
      writer << Layout::Fit(address, m_address.w - 16, size, 10);
    }
    Layout::DrawIconButton(renderer, m_address_send, Layout::IconShare, "Send");
  }
  Layout::DrawTextButton(renderer, m_close, m_showing == Sending ? "Close" : "Cancel");
}
