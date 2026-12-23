// Other Linthesias on the network: what they announce, who's listed, and
// the Network panel of the header. Over the loopback instead of broadcasts.

#include "harness.h"
#include "Invite.h"
#include "ProfilePanel.h"
#include "Network.h"
#include "Session.h"
#include "SongLibState.h"
#include "TrackSelectionState.h"

#include <glib.h>

static void TestPackets() {
  Net::Peer peer, read;
  peer.id = "0123456789abcdef";
  peer.name = "Piano\nroom";
  peer.platform = "linux";
  peer.port = 5000;
  bool bye = true;

  const string packet = Net::Encode(peer, false);
  CHECK(Net::Decode(packet, read, bye));
  CHECK(!bye);
  CHECK_SAME(read.id, peer.id);
  // A line break would end the name early
  CHECK_SAME(read.name, "Piano room");
  CHECK_SAME(read.platform, "linux");
  CHECK(read.port == 5000);

  CHECK(Net::Decode(Net::Encode(peer, true), read, bye) && bye);

  // Later versions may add keys
  Net::Peer later;
  CHECK(Net::Decode(packet + "tracks=3\n", later, bye) && later.id == peer.id);

  // Not Linthesia's, or without who it is
  Net::Peer other;
  CHECK(!Net::Decode("HELLO\nid=1\n", other, bye));
  CHECK(!Net::Decode("LINTHESIA 1\nname=x\n", other, bye));
  CHECK(!Net::Decode("", other, bye));
}

// Updates both until a has heard something, or a second went by
static bool Exchange(Net::Discovery &a, Net::Discovery &b) {
  for (int i = 0; i < 100; ++i) {
    b.Update();
    if (a.Update())
      return true;
    g_usleep(10000);
  }
  return false;
}

static void TestTwo() {
  Net::Discovery a, b;
  a.id = "aaaaaaaaaaaaaaaa";
  a.name = "A";
  a.listen_port = 47831;
  a.targets = { "127.0.0.1:47832" };
  b.id = "bbbbbbbbbbbbbbbb";
  b.name = "B";
  b.listen_port = 47832;
  b.targets = { "127.0.0.1:47831" };

  if (!a.Start(6000))
    Skip("no UDP on the loopback");
  REQUIRE(b.Start(7000));

  CHECK(Exchange(a, b));
  REQUIRE(a.Peers().size() == 1);
  CHECK_SAME(a.Peers()[0].id, "bbbbbbbbbbbbbbbb");
  CHECK_SAME(a.Peers()[0].name, "B");
  CHECK_SAME(a.Peers()[0].address, "127.0.0.1");
  CHECK(a.Peers()[0].port == 7000);
  // a announced before b listened: b hears it the next time, in 2 s
  for (int i = 0; i < 300 && b.Peers().empty(); ++i) {
    a.Update();
    b.Update();
    g_usleep(10000);
  }
  CHECK(b.Peers().size() == 1 && b.Peers()[0].port == 6000);

  // Heard again, nothing new
  b.Update();
  a.Update();
  CHECK(a.Peers().size() == 1);

  // Goodbye drops it at once
  b.Stop();
  CHECK(Exchange(a, b));
  CHECK(a.Peers().empty());

  // Not heard for a while, dropped too
  REQUIRE(b.Start(7000));
  CHECK(Exchange(a, b));
  REQUIRE(a.Peers().size() == 1);
  a.peers[0].heard -= 10 * G_USEC_PER_SEC;
  CHECK(a.Update());
  CHECK(a.Peers().empty());
}

// Its own announcements come back with broadcasts: never listed
static void TestSelf() {
  Net::Discovery a;
  a.id = "cccccccccccccccc";
  a.listen_port = 47833;
  a.targets = { "127.0.0.1:47833" };
  REQUIRE(a.Start());
  for (int i = 0; i < 20; ++i) {
    a.Update();
    g_usleep(5000);
  }
  CHECK(a.Peers().empty());
}

static Net::Peer Fake(const string &id, const string &name, const string &platform, const string &address) {
  Net::Peer peer;
  peer.id = id;
  peer.name = name;
  peer.platform = platform;
  peer.address = address;
  peer.heard = g_get_monotonic_time();
  return peer;
}

static void TestPanel() {
  // Never the real network: other computers would be listed
  Net::Discovery &local = Net::Local();
  local.name = "This computer";
  local.listen_port = 47834;
  local.targets = { "127.0.0.1:47835" };

  Start(new SongLibState(NewState()));
  SongLibState *library = static_cast<SongLibState *>(state_manager->m_current_state);
  NetworkPanel &panel = library->m_network;

  // Off until it's turned on
  CHECK(!Net::Enabled());
  CHECK(!local.Running());
  Click(panel.m_button);
  REQUIRE(panel.IsOpen());
  LeaveMouse();
  Screenshot("network-off");

  Click(panel.m_on);
  CHECK(Net::Enabled());
  CHECK(local.Running());
  CHECK(panel.IsOpen());
  LeaveMouse();
  Screenshot("network-empty");

  local.peers = { Fake("1", "Amazon KFSNWI", "android", "192.168.1.117"),
                  Fake("2", "studio-mac", "macos", "192.168.1.20"),
                  Fake("3", "A computer whose name is much too long to fit in the row", "linux", "10.0.0.3") };
  Frame();
  Screenshot("network-on");

  // Kept, for the next start
  CHECK_SAME(UserSetting::Get(NETWORK_KEY, ""), "on");

  // Joining one: a host in this process, listed like the others
  Net::Session host;
  REQUIRE(host.Listen());
  CHECK(Net::LocalSession().Port() > 0);
  Net::Peer studio = Fake("2", "studio-mac", "macos", "127.0.0.1");
  studio.port = host.Port();
  local.peers[1] = studio;
  Frame();
  REQUIRE(panel.m_actions.size() == 3);
  Click(panel.m_actions[1]);
  Net::Session &session = Net::LocalSession();
  CHECK(session.GetRole() == Net::Session::Joined);
  for (int i = 0; i < 400 && !(session.Connected() && session.Synced()); ++i) {
    host.Update();
    session.Update();
    g_usleep(5000);
  }
  CHECK(session.Connected() && session.Synced());
  CHECK(host.Members().size() == 1);
  for (Net::Peer &peer : local.peers)
    peer.heard = g_get_monotonic_time();
  LeaveMouse();
  Screenshot("network-joined");

  // Joined, the others can't be joined; Leave is on the host's row
  Click(panel.m_actions[0]);
  CHECK(session.HostId() == "2");
  Click(panel.m_actions[1]);
  CHECK(!session.Active());
  for (int i = 0; i < 100 && !host.Members().empty(); ++i) {
    host.Update();
    g_usleep(5000);
  }
  CHECK(host.Members().empty());

  // One that isn't listed, by its address: typed, then Join
  Frame();
  // Folded away, until asked for
  CHECK(panel.m_address.w == 0);
  Screenshot("network-folded");
  Click(panel.m_advanced_button);
  Frame();
  Click(panel.m_address);
  REQUIRE(TextInput::IsActive());
  const string address = "127.0.0.1:" + to_string(host.Port());
  SDL_Event typed = {};
  typed.type = SDL_TEXTINPUT;
  SDL_strlcpy(typed.text.text, address.c_str(), sizeof typed.text.text);
  CHECK(TextInput::HandleEvent(typed));
  Frame();
  Screenshot("network-address");
  Click(panel.m_join);
  CHECK(!TextInput::IsActive());
  CHECK(session.GetRole() == Net::Session::Joined);
  for (int i = 0; i < 400 && !(session.Connected() && session.Synced()); ++i) {
    host.Update();
    session.Update();
    g_usleep(5000);
  }
  CHECK(session.Connected() && !session.HostId().empty());
  Frame();
  Screenshot("network-by-address");
  session.Leave();
  Frame();
  Click(panel.m_address);
  CHECK(TextInput::IsActive());

  // By invite, where it's built in: a code is made and put on the clipboard
  if (Invite::Available()) {
    Invite::Local().servers.clear();
    Click(30, library->GetStateHeight() / 2);
    Click(panel.m_button);
    REQUIRE(panel.m_invite.size() == 2);
    // What the codes start with, typed
    Click(panel.m_prefix);
    REQUIRE(TextInput::IsActive());
    SDL_Event named = {};
    named.type = SDL_TEXTINPUT;
    SDL_strlcpy(named.text.text, "Jam", sizeof named.text.text);
    CHECK(TextInput::HandleEvent(named));
    Frame();
    Screenshot("network-prefix");
    SDL_SetClipboardText("hello");
    Click(panel.m_invite[1].second);
    CHECK(!panel.s_not_that.empty());
    Click(panel.m_invite[0].second);
    for (int i = 0; i < 400 && Invite::Local().GetState() != Invite::Exchange::Offered; ++i) {
      Frame();
      g_usleep(5000);
    }
    Frame();
    CHECK(Invite::Local().GetState() == Invite::Exchange::Offered);
    CHECK(panel.m_invite.size() == 3);
    Screenshot("network-invite");
    string sdp;
    char *copied = SDL_GetClipboardText();
    CHECK(Invite::Decode(copied, "offer", sdp));
    CHECK_SAME(string(copied).substr(0, 6), "Jam-C:");
    CHECK(!TextInput::IsActive());
    SDL_free(copied);
    Click(panel.m_invite[2].second);
    CHECK(Invite::Local().GetState() == Invite::Exchange::Idle);
  }

  // Ctrl+N: opens with the network on; again, off while nobody's there
  const auto ctrl_n = [&] {
    state_manager->KeyPress(KeyNetwork);
    Frame();
    state_manager->m_key_presses = 0;
    Frame();
  };
  ctrl_n();
  CHECK(!panel.IsOpen() && !Net::Enabled());
  ctrl_n();
  CHECK(panel.IsOpen() && Net::Enabled());

  // On for too long with nobody, it turns itself off
  const int64_t start = g_get_monotonic_time();
  NetworkPanel::TurnOffIfIdle(start);
  NetworkPanel::TurnOffIfIdle(start + NetworkPanel::IdleOff - 1);
  CHECK(Net::Enabled());
  NetworkPanel::TurnOffIfIdle(start + NetworkPanel::IdleOff);
  CHECK(!Net::Enabled());
  CHECK(Net::LocalSession().Warning().find("Network turned off") == 0);
  Net::SetEnabled(true);
  Frame();

  // A click outside closes it, and does nothing else
  Click(20, library->GetStateHeight() / 2);
  CHECK(!panel.IsOpen());
  CHECK(!TextInput::IsActive());

  Click(panel.m_button);
  REQUIRE(panel.IsOpen());
  Click(panel.m_off);
  CHECK(!Net::Enabled());
  CHECK(!local.Running());
  CHECK(local.Peers().empty());

  // Escape closes it too
  Press(KeyEscape);
  CHECK(!panel.IsOpen());

  // The song screen has it too, and Escape closes it there without leaving
  const string path = Song("Classical/Clementi_Opus_36_no_1_First_Movement.mid");
  SharedState state = NewState();
  SongLibState::UseSong(state, new Midi(Midi::ReadFromFile(path)), path);
  Start(new TrackSelectionState(state));
  TrackSelectionState *tracks = dynamic_cast<TrackSelectionState *>(state_manager->m_current_state);
  REQUIRE(tracks);
  NetworkPanel &song = tracks->m_network;
  Click(song.m_button);
  REQUIRE(song.IsOpen());
  Click(song.m_on);
  CHECK(Net::Enabled());
  local.peers = { Fake("1", "Amazon KFSNWI", "android", "192.168.1.117") };
  LeaveMouse();
  Screenshot("network-song");
  Press(KeyEscape);
  CHECK(!song.IsOpen());
  CHECK(state_manager->m_current_state == tracks);
  Net::SetEnabled(false);
}

int main(int argc, char **argv) {
  StartGame(argc, argv);
  TestPackets();
  TestTwo();
  TestSelf();
  TestPanel();

  // A device keeps its id
  const string id = Net::DeviceId();
  CHECK(id.size() == 16);
  CHECK_SAME(Net::DeviceId(), id);
  Finish();
}
