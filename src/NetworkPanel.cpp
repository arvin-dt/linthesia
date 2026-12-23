// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "NetworkPanel.h"
#include "Appearance.h"
#include "FullscreenButton.h"
#include "Network.h"
#include "Session.h"
#include "Ensemble.h"
#include "ProfilePanel.h"
#include "UserSettings.h"
#include "Renderer.h"
#include "TextWriter.h"

#include <algorithm>

using namespace std;

const static int PanelWidth = 380;
const static int PanelPadding = 14;
const static int SwitchWidth = 70;
const static int LineHeight = 20;
const static int RowHeight = 46;
const static int OptionHeight = 32, OptionsHeight = 4*OptionHeight + 8;
const static int AddressHeight = LineHeight + 4 + 28 + 4;
const static int JoinWidth = 70;
const static size_t MaxAddressLength = 21;
const static char *AddressKey = "network_address";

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

// Joined, or hosting: a line on how it goes
static bool HasStatus() {
  return Net::Enabled() && Net::LocalSession().Active();
}

// Those found, and those in the session even while they aren't heard: the
// ones that joined, and the host, whose Leave stays there
static vector<Net::Peer> Rows() {
  vector<Net::Peer> rows = Net::Local().Peers();
  const Net::Session &session = Net::LocalSession();
  for (const Net::Session::Member &member : session.Members())
    if (none_of(rows.begin(), rows.end(), [&](const Net::Peer &p) { return p.id == member.id; })) {
      Net::Peer joined;
      joined.id = member.id;
      joined.name = member.name;
      joined.address = member.address;
      rows.insert(rows.begin(), joined);
    }
  if (session.GetRole() == Net::Session::Joined &&
      none_of(rows.begin(), rows.end(), [&](const Net::Peer &p) { return p.id == session.HostId(); })) {
    Net::Peer host;
    host.id = session.HostId();
    host.name = session.HostName();
    host.address = session.HostAddress();
    rows.insert(rows.begin(), host);
  }
  return rows;
}

// Who plays on that one, if it's in the session and said
static string ProfileOf(const Net::Peer &peer) {
  const Net::Session &session = Net::LocalSession();
  string profile;
  if (session.GetRole() == Net::Session::Joined && peer.id == session.HostId())
    profile = session.HostProfile();
  for (const Net::Session::Member &member : session.Members())
    if (member.id == peer.id)
      profile = member.profile;
  // Unnamed, it's the device's name: once is enough
  return profile == peer.name ? "" : profile;
}

int NetworkPanel::RowsTop() const {
  return m_panel.y + PanelPadding + TopHeight + (HasStatus() ? LineHeight + 4 + OptionsHeight : 0) +
         (AsksAddress() ? AddressHeight : 0);
}

// Below the line on how it goes
int NetworkPanel::OptionsTop() const {
  return m_on.y + m_on.h + 10 + 2*LineHeight + 4 + LineHeight + 6;
}

// Fewer, to leave room for the options
int NetworkPanel::ShownRows() { return HasStatus() ? MaxRows - 3 : MaxRows - 1; }

bool NetworkPanel::AsksAddress() { return Net::Enabled() && !HasStatus(); }

void NetworkPanel::StopTyping() {
  if (m_typing)
    TextInput::End();
  m_typing = false;
}

int NetworkPanel::PanelHeight() const {
  const size_t peers = Rows().size();
  const int rows = !Net::Enabled() ? 0 :
    max(1, min(static_cast<int>(peers), ShownRows()) + (static_cast<int>(peers) > ShownRows() ? 1 : 0));
  return RowsTop() - m_panel.y + rows * RowHeight + PanelPadding - 4;
}

// What a device's row offers: joining it, leaving it, or only what it is
NetworkPanel::Action NetworkPanel::ActionFor(const Net::Peer &peer, string &label) {
  const Net::Session &session = Net::LocalSession();
  label.clear();
  switch (session.GetRole()) {
  case Net::Session::Alone:
    return peer.port > 0 ? Join : None;
  case Net::Session::Joined:
    return peer.id == session.HostId() ? Leave : None;
  case Net::Session::Hosting:
    for (const Net::Session::Member &member : session.Members())
      if (member.id == peer.id)
        label = member.away ? "Away" : "Joined";
    return None;
  }
  return None;
}

static ButtonState ActionButton(int x, int width, int y) {
  return ButtonState(x + width - 10 - 70, y + (RowHeight - 4 - 26) / 2, 70, 26);
}

void NetworkPanel::Resize(int width, int) {
  // Left of Exit, and as small
  const ButtonState exit = FullscreenButton::ExitInHeader(width);
  Place(exit.x - FullscreenButton::Width - 6, exit.y, width);
}

void NetworkPanel::Place(int x, int y, int width) {
  m_width = width;
  m_button = ButtonState(x, y, FullscreenButton::Width, FullscreenButton::Height);

  m_panel = ButtonState(width - Layout::ScreenMarginX - PanelWidth, m_button.y + m_button.h + 6,
                        PanelWidth, PanelHeight());
  const int right = m_panel.x + m_panel.w - PanelPadding;
  const int top = m_panel.y + PanelPadding;
  m_on = ButtonState(right - SwitchWidth, top, SwitchWidth, 28);
  m_off = ButtonState(m_on.x - 6 - SwitchWidth, top, SwitchWidth, 28);
}

void NetworkPanel::Update(const MouseInfo &mouse, bool enter) {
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

  UpdateOptions(mouse);
  UpdateAddress(mouse, enter);

  // Join or Leave, on the rows
  m_actions.clear();
  if (!Net::Enabled())
    return;
  const vector<Net::Peer> peers = Rows();
  const int x = m_panel.x + PanelPadding, width = m_panel.w - 2*PanelPadding;
  int y = RowsTop();
  for (size_t i = 0; i < peers.size() && static_cast<int>(i) < ShownRows(); ++i, y += RowHeight) {
    string label;
    const Action action = ActionFor(peers[i], label);
    m_actions.push_back(ActionButton(x, width, y));
    ButtonState &button = m_actions.back();
    if (action == None)
      continue;
    button.Update(mouse);
    if (button.hovering)
      m_tooltip = action == Join ? "Join it: play together, with its clock." : "Leave it.";
    if (button.hit && action == Join)
      Net::LocalSession().Join(peers[i]);
    if (button.hit && action == Leave)
      Net::LocalSession().Leave();
  }
}

void NetworkPanel::UpdateAddress(const MouseInfo &mouse, bool enter) {
  if (!AsksAddress()) {
    StopTyping();
    m_bad_address = false;
    return;
  }
  const int x = m_panel.x + PanelPadding, width = m_panel.w - 2*PanelPadding;
  const int y = RowsTop() - AddressHeight - LineHeight - 6 - 12 + LineHeight + 4;
  m_address = ButtonState(x, y, width - JoinWidth - 6, 28);
  m_join = ButtonState(x + width - JoinWidth, y, JoinWidth, 28);
  m_address.Update(mouse);
  m_join.Update(mouse);
  if (m_address.hovering || m_join.hovering)
    m_tooltip = "The address of a host that isn't listed, such as its VPN address.";

  if (m_address.hit && !m_typing) {
    TextInput::Begin(UserSetting::Get(AddressKey, ""), MaxAddressLength, true);
    m_typing = true;
  }
  if (!m_join.hit && !(enter && m_typing))
    return;
  const string text = m_typing ? TextInput::Text() : UserSetting::Get(AddressKey, "");
  Net::Peer host;
  m_bad_address = !Net::ParseAddress(text, host);
  if (m_bad_address)
    return;
  UserSetting::Set(AddressKey, text);
  StopTyping();
  Net::LocalSession().Join(host);
}

void NetworkPanel::DrawAddress(Renderer &renderer, int y) const {
  const int x = m_panel.x + PanelPadding, width = m_panel.w - 2*PanelPadding;
  {
    TextWriter label(x, y, renderer, false, 13);
    label << Text(m_bad_address ? "That isn't an address, such as 100.64.0.5" : "Or join by address, as over a VPN:",
                  m_bad_address ? White : Gray);
  }
  const ButtonState box(x, y + LineHeight + 4, width - JoinWidth - 6, 28);
  Layout::DrawButtonBox(renderer, box, m_typing && TextInput::IsSelected());
  const string address = m_typing ? TextInput::Text() + (TextInput::IsSelected() ? "" : "_")
                                  : UserSetting::Get(AddressKey, "");
  {
    TextWriter writer(box.x + 8, box.y + 5, renderer, false, 14);
    writer << Shorten(address, box.w - 16, 14);
  }
  Layout::DrawTextButton(renderer, ButtonState(x + width - JoinWidth, box.y, JoinWidth, 28), "Join");
  renderer.ForceTexture(0);
}

void NetworkPanel::UpdateOptions(const MouseInfo &mouse) {
  if (!HasStatus()) {
    m_asking = Nothing;
    return;
  }
  const int right = m_panel.x + m_panel.w - PanelPadding, y = OptionsTop();
  if (m_asking != Nothing) {
    m_turn_on = ButtonState(right - 100, y + 38, 100, 26);
    m_cancel = ButtonState(m_turn_on.x - 6 - 100, y + 38, 100, 26);
    m_turn_on.Update(mouse);
    m_cancel.Update(mouse);
    if (m_turn_on.hit)
      m_asking == ToSee ? Ensemble::SetSees(true) : Ensemble::SetHears(true);
    if (m_turn_on.hit || m_cancel.hit)
      m_asking = Nothing;
    return;
  }

  const auto place = [&](ButtonState &off, ButtonState &on, int row_y) {
    on = ButtonState(right - SwitchWidth, row_y, SwitchWidth, 26);
    off = ButtonState(on.x - 6 - SwitchWidth, row_y, SwitchWidth, 26);
    off.Update(mouse);
    on.Update(mouse);
  };
  place(m_see_off, m_see_on, y);
  place(m_hear_off, m_hear_on, y + OptionHeight);
  place(m_wrong_off, m_wrong_on, y + 2*OptionHeight);
  if (m_wrong_off.hovering || m_wrong_on.hovering)
    m_tooltip = "Hearing the others, also the keys they press that aren't in the song.";
  if (m_wrong_off.hit)
    Ensemble::SetHearsWrong(false);
  if (m_wrong_on.hit && Ensemble::Hears())
    Ensemble::SetHearsWrong(true);
  place(m_late_off, m_late_on, y + 3*OptionHeight);
  if (m_late_off.hovering || m_late_on.hovering)
    m_tooltip = "In Free Play, the others a bar after they play: in time with the metronome.";
  if (m_late_off.hit)
    Ensemble::SetBarLate(false);
  if (m_late_on.hit)
    Ensemble::SetBarLate(true);
  if (m_see_off.hovering || m_see_on.hovering)
    m_tooltip = "The keys the others press, lit above yours in their colors.";
  if (m_hear_off.hovering || m_hear_on.hovering)
    m_tooltip = "What the others play, from the output of this device.";
  if (m_see_off.hit)
    Ensemble::SetSees(false);
  if (m_hear_off.hit)
    Ensemble::SetHears(false);
  if (m_see_on.hit && !Ensemble::Sees())
    m_asking = ToSee;
  if (m_hear_on.hit && !Ensemble::Hears())
    m_asking = ToHear;
}

void NetworkPanel::DrawOptions(Renderer &renderer) const {
  const int x = m_panel.x + PanelPadding, y = OptionsTop(), width = m_panel.w - 2*PanelPadding;
  const auto text = [&](const string &words, int line_y, int size, SDL_Color color) {
    TextWriter writer(x, line_y, renderer, false, size);
    writer << Text(Shorten(words, width, size), color);
  };

  if (m_asking != Nothing) {
    text(m_asking == ToSee ? "Everyone's keys light up at once, beside your notes." :
                             "The others sound here too, a little late. In the same", y - 2, 13, White);
    text(m_asking == ToSee ? "That can be confusing. Turn it on?" :
                             "room you'd hear them twice. Turn it on?", y + 16, 13, White);
    Layout::DrawTextButton(renderer, m_cancel, "Cancel");
    Layout::DrawTextButton(renderer, m_turn_on, "Turn on", true);
    return;
  }
  text("See Ensemble", y + 4, 14, White);
  Layout::DrawTextButton(renderer, m_see_off, "Off", !Ensemble::Sees());
  Layout::DrawTextButton(renderer, m_see_on, "On", Ensemble::Sees());
  text("Hear Ensemble", y + OptionHeight + 4, 14, White);
  Layout::DrawTextButton(renderer, m_hear_off, "Off", !Ensemble::Hears());
  Layout::DrawTextButton(renderer, m_hear_on, "On", Ensemble::Hears());
  // Only of what's heard
  const bool hears = Ensemble::Hears();
  text("   Wrong notes too", y + 2*OptionHeight + 4, 14, hears ? White : Renderer::ToColor(0x88, 0x88, 0x88));
  Layout::DrawTextButton(renderer, m_wrong_off, "Off", hears && !Ensemble::HearsWrong(), hears);
  Layout::DrawTextButton(renderer, m_wrong_on, "On", hears && Ensemble::HearsWrong(), hears);
  text("Others one bar late", y + 3*OptionHeight + 4, 14, White);
  Layout::DrawTextButton(renderer, m_late_off, "Off", !Ensemble::BarLate());
  Layout::DrawTextButton(renderer, m_late_on, "On", Ensemble::BarLate());
}

void NetworkPanel::Draw(Renderer &renderer) const {
  renderer.ForceTexture(0);
  // Lit while it's together with others
  if (Net::LocalSession().Active())
    Layout::DrawLitButton(renderer, m_button, Layout::IconNetwork);
  else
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
    const int port = Net::LocalSession().Port();
    line("\"" + local.Name() + "\"" + (port != Net::JoinPort ? ", on port " + to_string(port) : "") + ".", dim);
  } else {
    line("Find Linthesia on your other devices, to share", dim);
    line("and play together. They'll see this device's name.", dim);
  }

  if (!on)
    return;

  // How the session goes
  const Net::Session &session = Net::LocalSession();
  if (HasStatus()) {
    y += 4;
    string status;
    if (session.GetRole() == Net::Session::Hosting) {
      size_t here = 0, away = 0;
      for (const Net::Session::Member &member : session.Members())
        ++(member.away ? away : here);
      status = to_string(here) + (here == 1 ? " device" : " devices") + " joined this one";
      if (away)
        status += ", " + to_string(away) + " away";
      status += ".";
    } else if (!session.Connected())
      status = "Connecting to " + session.HostName() + "...";
    else if (!session.Synced())
      status = "Joined " + session.HostName() + ", setting the clocks...";
    else
      status = "Joined " + session.HostName() + ": clocks agree within " +
               to_string(max<int64_t>(1, (session.Uncertainty() + 999) / 1000)) + " ms.";
    line(status, White, 14);
    DrawOptions(renderer);
    renderer.ForceTexture(0);
    y += OptionsHeight;
  }
  if (AsksAddress()) {
    y += 4;
    DrawAddress(renderer, y);
    y += AddressHeight - 4;
  }

  y += 12;
  {
    TextWriter heading(x, y, renderer, false, 14);
    heading << "On this network";
  }
  y += LineHeight + 6;

  const vector<Net::Peer> peers = Rows();
  if (peers.empty()) {
    TextWriter writer(x, y + 8, renderer, false, 13);
    writer << Text("Nothing yet: open Linthesia on another device.", dim);
    return;
  }

  for (size_t i = 0; i < peers.size() && static_cast<int>(i) < ShownRows(); ++i, y += RowHeight) {
    const Net::Peer &peer = peers[i];
    DrawBox(renderer, ButtonState(x, y, width, RowHeight - 4),
            Appearance::Map(Gray8(0x50)), Appearance::Map(Gray8(0x38)));

    // Its name, and below it what it is and where
    const string platform = PlatformName(peer.platform);
    string details = peer.address.empty() ? "Not heard on the network now" :
                     platform.empty() ? peer.address : platform + " \u00B7 " + peer.address;
    const string profile = ProfileOf(peer);
    if (!profile.empty())
      details = profile + " \u00B7 " + details;
    {
      TextWriter name(x + 10, y + 4, renderer, false, 14);
      name << Shorten(peer.name, width - 20 - 80, 14);
    }
    {
      TextWriter what(x + 10, y + 23, renderer, false, 12);
      what << Text(Shorten(details, width - 20 - 80, 12), dim);
    }

    string label;
    const Action action = ActionFor(peer, label);
    const ButtonState button = i < m_actions.size() ? m_actions[i] : ActionButton(x, width, y);
    if (action != None)
      Layout::DrawTextButton(renderer, button, action == Join ? "Join" : "Leave");
    else if (!label.empty()) {
      TextWriter tag(button.x + button.w - TextWriter::Width(label, 13), button.y + 5, renderer, false, 13);
      tag << Text(label, dim);
    }
  }
  if (static_cast<int>(peers.size()) > ShownRows()) {
    TextWriter more(x, y + 8, renderer, false, 13);
    more << Text("and " + to_string(peers.size() - ShownRows()) + " more", dim);
  }
}
