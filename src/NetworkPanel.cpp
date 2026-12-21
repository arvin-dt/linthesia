// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "NetworkPanel.h"
#include "Appearance.h"
#include "FullscreenButton.h"
#include "Network.h"
#include "Renderer.h"
#include "TextWriter.h"

#include <algorithm>

using namespace std;

const static int PanelWidth = 380;
const static int PanelPadding = 14;
const static int SwitchWidth = 70;
const static int LineHeight = 20;
const static int RowHeight = 46;

// Switch, two lines about it, the heading of the list
const static int TopHeight = 28 + 10 + 2*LineHeight + 12 + LineHeight + 6;

static SDL_Color Gray8(int v) {
  return Renderer::ToColor(v, v, v);
}

static void DrawBox(Renderer &renderer, const ButtonState &b, SDL_Color fill, SDL_Color border) {
  renderer.SetColor(border);
  renderer.DrawQuad(b.x, b.y, b.w, b.h);
  renderer.SetColor(fill);
  renderer.DrawQuad(b.x + 2, b.y + 2, b.w - 4, b.h - 4);
  renderer.SetColor(White);
}

static string Shorten(const string &s, int width, int size) {
  string out = s;
  while (out.size() > 3 && TextWriter::Width(out + "..", size) > width)
    out.pop_back();
  return out == s ? s : out + "..";
}

static const char *PlatformName(const string &platform) {
  if (platform == "linux") return "Linux";
  if (platform == "macos") return "macOS";
  if (platform == "android") return "Android";
  if (platform == "ios") return "iOS";
  if (platform == "windows") return "Windows";
  return "";
}

int NetworkPanel::PanelHeight() const {
  const size_t peers = Net::Local().Peers().size();
  const int rows = !Net::Enabled() ? 0 :
    max(1, static_cast<int>(min<size_t>(peers, MaxRows)) + (peers > MaxRows ? 1 : 0));
  return TopHeight + rows * RowHeight + PanelPadding;
}

void NetworkPanel::Resize(int width, int) {
  m_width = width;

  // Left of Exit, and as small
  const ButtonState exit = FullscreenButton::ExitInHeader(width);
  m_button = ButtonState(exit.x - FullscreenButton::Width - 6, exit.y,
                         FullscreenButton::Width, FullscreenButton::Height);

  m_panel = ButtonState(width - Layout::ScreenMarginX - PanelWidth, m_button.y + m_button.h + 6,
                        PanelWidth, PanelHeight());
  const int right = m_panel.x + m_panel.w - PanelPadding;
  const int y = m_panel.y + PanelPadding;
  m_on = ButtonState(right - SwitchWidth, y, SwitchWidth, 28);
  m_off = ButtonState(m_on.x - 6 - SwitchWidth, y, SwitchWidth, 28);
}

void NetworkPanel::Update(const MouseInfo &mouse) {
  m_tooltip = "";

  // Its height follows the list
  m_panel.h = PanelHeight();

  m_button.Update(mouse);
  if (m_button.hovering)
    m_tooltip = "Other Linthesias on this network.";

  if (!m_open) {
    if (m_button.hit) {
      m_open = true;
      m_tooltip = "";
      m_off.Update(mouse);
      m_on.Update(mouse);
    }
    return;
  }

  // The whole click goes to closing it, so nothing below gets any of it
  m_panel.Update(mouse);
  if (mouse.newPress.left)
    m_pressed_outside = !m_panel.hovering && !m_button.hovering;
  if (m_button.hit || (m_pressed_outside && mouse.released.left)) {
    Close();
    return;
  }

  m_off.Update(mouse);
  m_on.Update(mouse);
  if (m_on.hovering)
    m_tooltip = "Find Linthesia on other devices, and be found by them.";
  if (m_off.hovering)
    m_tooltip = "Don't look for others, and stay hidden from them.";

  if (m_on.hit && !Net::Enabled())
    Net::SetEnabled(true);
  if (m_off.hit && Net::Enabled())
    Net::SetEnabled(false);
}

void NetworkPanel::Draw(Renderer &renderer) const {
  renderer.ForceTexture(0);
  Layout::DrawIconButton(renderer, m_button, Layout::IconNetwork, "", m_open);
}

void NetworkPanel::DrawPanel(Renderer &renderer) const {
  if (!m_open)
    return;

  renderer.ForceTexture(0);
  DrawBox(renderer, m_panel, Appearance::Map(Gray8(0x40)), Appearance::Map(Gray8(0xA0)));

  const bool on = Net::Enabled();
  const Net::Discovery &local = Net::Local();
  const int x = m_panel.x + PanelPadding;
  const int width = m_panel.w - 2*PanelPadding;
  // Mapped to the theme by TextWriter, as on the tiles
  const SDL_Color dim = Gray;

  {
    TextWriter title(x, m_on.y + m_on.h/2 - 10, renderer, false, 16);
    title << "Network";
  }
  Layout::DrawTextButton(renderer, m_off, "Off", !on);
  Layout::DrawTextButton(renderer, m_on, "On", on);

  // What it does, and what others see
  int y = m_on.y + m_on.h + 10;
  const auto line = [&](const string &text, SDL_Color color, int size = 13) {
    TextWriter writer(x, y, renderer, false, size);
    writer << Text(Shorten(text, width, size), color);
    y += LineHeight;
  };
  if (on && !local.Running()) {
    line("It couldn't start: is there a network?", dim);
    line("Turn it off and on to try again.", dim);
  } else if (on) {
    line("Others on this network see this device as", dim);
    line("\"" + local.Name() + "\".", dim);
  } else {
    line("Find Linthesia on your other devices, to share", dim);
    line("and play together. They'll see this device's name.", dim);
  }

  if (!on)
    return;

  y += 12;
  {
    TextWriter heading(x, y, renderer, false, 14);
    heading << "On this network";
  }
  y += LineHeight + 6;

  const vector<Net::Peer> &peers = local.Peers();
  if (peers.empty()) {
    TextWriter writer(x, y + 8, renderer, false, 13);
    writer << Text("Nothing yet: open Linthesia on another device.", dim);
    return;
  }

  for (size_t i = 0; i < peers.size() && i < MaxRows; ++i, y += RowHeight) {
    const Net::Peer &peer = peers[i];
    DrawBox(renderer, ButtonState(x, y, width, RowHeight - 4),
            Appearance::Map(Gray8(0x50)), Appearance::Map(Gray8(0x38)));

    // Its name, and below it what it is and where
    const string platform = PlatformName(peer.platform);
    const string details = platform.empty() ? peer.address : platform + " \u00B7 " + peer.address;
    {
      TextWriter name(x + 10, y + 4, renderer, false, 14);
      name << Shorten(peer.name, width - 20, 14);
    }
    {
      TextWriter what(x + 10, y + 23, renderer, false, 12);
      what << Text(Shorten(details, width - 20, 12), dim);
    }
  }
  if (peers.size() > MaxRows) {
    TextWriter more(x, y + 8, renderer, false, 13);
    more << Text("and " + to_string(peers.size() - MaxRows) + " more", dim);
  }
}
