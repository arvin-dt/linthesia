// Other Linthesias on the network: what they announce, and who's listed.
// Two in this process, over the loopback instead of broadcasts. Needs no window.

#include "harness.h"
#include "Network.h"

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

int main() {
  TestDir();
  UserSetting::Initialize();
  TestPackets();
  TestTwo();
  TestSelf();

  // A device keeps its id
  const string id = Net::DeviceId();
  CHECK(id.size() == 16);
  CHECK_SAME(Net::DeviceId(), id);
  Finish();
}
