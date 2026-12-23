// Devices together: joining a host, its clock, leaving, and coming back
// after a dropped connection. Two in this process, over the loopback.

#include "harness.h"
#include "Session.h"

#include <glib.h>

// Updates both until it's so, or seconds went by
template <typename Condition>
static bool Until(Net::Session &a, Net::Session &b, Condition done, double seconds = 2) {
  const int64_t end = g_get_monotonic_time() + static_cast<int64_t>(seconds * G_USEC_PER_SEC);
  while (g_get_monotonic_time() < end) {
    a.Update();
    b.Update();
    if (done())
      return true;
    g_usleep(5000);
  }
  return false;
}

static Net::Peer HostAt(const Net::Session &host) {
  Net::Peer peer;
  peer.id = "host";
  peer.name = "The host";
  peer.address = "127.0.0.1";
  peer.port = host.Port();
  return peer;
}

static void TestLines() {
  string verb;
  map<string, string> fields;
  CHECK(Net::ParseLine("hello\tid=1\tname=A\tb c", verb, fields));
  CHECK_SAME(verb, "hello");
  CHECK_SAME(fields["id"], "1");
  CHECK_SAME(fields["name"], "A");
  CHECK(fields.size() == 2);

  // A tab or line break in a value would split it
  const string line = Net::Line("hello", { { "name", "Piano\troom\n" } });
  CHECK(line.back() == '\n' && line.find('\n') == line.size() - 1);
  CHECK(Net::ParseLine(line.substr(0, line.size() - 1), verb, fields));
  CHECK_SAME(fields["name"], "Piano room ");
}

static void TestJoin() {
  Net::Session host, guest;
  if (!host.Listen())
    Skip("no TCP on the loopback");
  REQUIRE(host.Port() > 0);
  CHECK(host.GetRole() == Net::Session::Alone);

  REQUIRE(guest.Join(HostAt(host)));
  CHECK(guest.GetRole() == Net::Session::Joined);
  CHECK_SAME(guest.HostName(), "The host");
  CHECK(Until(host, guest, [&] { return guest.Connected() && guest.Synced(); }));
  CHECK(host.GetRole() == Net::Session::Hosting);
  REQUIRE(host.Members().size() == 1);
  CHECK(!host.Members()[0].away);
  CHECK_SAME(host.Members()[0].address, "127.0.0.1");

  // One clock, so the host's time is ours, within what it may be off by
  CHECK(guest.Uncertainty() < 50000);
  const int64_t difference = guest.HostNow() - host.HostNow();
  CHECK(difference < guest.Uncertainty() + 2000 && difference > -guest.Uncertainty() - 2000);

  // A host doesn't join others, nor does one that joined take joins
  CHECK(!host.Join(HostAt(guest)));
  Net::Session other;
  REQUIRE(guest.Listen());
  REQUIRE(other.Join(HostAt(guest)));
  CHECK(Until(guest, other, [&] { return !other.Active(); }));
  CHECK(guest.GetRole() == Net::Session::Joined);

  // Leaving says so: not waited for
  guest.Leave();
  CHECK(!guest.Active());
  CHECK(Until(host, guest, [&] { return host.Members().empty(); }));
  CHECK(!host.Active());
}

static void TestComingBack() {
  Net::Session host, guest;
  REQUIRE(host.Listen());
  REQUIRE(guest.Join(HostAt(host)));
  REQUIRE(Until(host, guest, [&] { return guest.Connected() && !host.Members().empty(); }));

  // As if it slept: the connection goes without a word
  guest.Drop(guest.host);
  CHECK(Until(host, guest, [&] { return !host.Members().empty() && host.Members()[0].away; }));
  CHECK(guest.GetRole() == Net::Session::Joined);
  CHECK(!guest.Connected());

  // It tries again, and gets its place back
  CHECK(Until(host, guest, [&] { return guest.Connected(); }, 4));
  CHECK(Until(host, guest, [&] { return host.Members().size() == 1 && !host.Members()[0].away; }));

  // Gone for too long, it's let go
  guest.Drop(guest.host);
  guest.joined = false;
  CHECK(Until(host, guest, [&] { return !host.Members().empty() && host.Members()[0].away; }));
  host.left_at.begin()->second -= Net::Session::Patience + 1;
  host.Update();
  CHECK(host.Members().empty());
}

// Gone quiet: warned about first, and given up on only later
static void TestSilence() {
  Net::Session host, guest;
  REQUIRE(host.Listen());
  REQUIRE(guest.Join(HostAt(host)));
  REQUIRE(Until(host, guest, [&] { return guest.Connected() && !host.Members().empty(); }));
  CHECK(host.Warning().empty() && guest.Warning().empty());

  host.members[0].heard -= Net::Session::Heed + 1;
  guest.host.heard -= Net::Session::Heed + 1;
  CHECK(host.Warning().find("No word from") == 0);
  CHECK(guest.Warning().find("No word from") == 0);
  // Heard again, all is well
  CHECK(Until(host, guest, [&] { return host.Warning().empty() && guest.Warning().empty(); }));

  // Gone to another app: said at once, and waited for longer
  guest.Aside();
  CHECK(Until(host, host, [&] { return host.Warning().find("switched to another app") != std::string::npos; }));
  host.members[0].heard -= Net::Session::Quiet + 1;
  CHECK(host.Warning().find("switched to another app") != std::string::npos);
  CHECK(Until(host, guest, [&] { return host.Warning().empty(); }));
  CHECK(host.Members().size() == 1 && !host.Members()[0].away);

  // On a break: told, and waited for much longer
  guest.TakeBreak(true);
  CHECK(Until(host, guest, [&] { return host.Warning().find("is taking a break.") != std::string::npos; }));
  host.members[0].heard -= Net::Session::Patience + 1;
  CHECK(host.Warning().find("Giving up in") != std::string::npos);
  CHECK(Until(host, guest, [&] { return host.Members().size() == 1 && !host.Members()[0].away; }));
  CHECK(host.AnyoneOnBreak() && guest.AnyoneOnBreak());
  guest.TakeBreak(false);
  CHECK(Until(host, guest, [&] { return host.Warning().empty(); }));
  CHECK(!host.AnyoneOnBreak() && !guest.AnyoneOnBreak());

  // This app was stopped: the others' silence until then doesn't count
  host.members[0].heard -= Net::Session::Quiet + 1;
  host.updated -= Net::Session::Heed + 1;
  host.Update();
  CHECK(!host.Members().empty() && !host.Members()[0].away);

  // Silent for good, as far as the host can tell
  host.members[0].heard -= Net::Session::Quiet + 1;
  host.Update();
  CHECK(!host.Members().empty() && host.Members()[0].away);
  CHECK(host.Warning().find("dropped off") != std::string::npos);
}

static void TestHostEnds() {
  Net::Session host, guest;
  REQUIRE(host.Listen());
  REQUIRE(guest.Join(HostAt(host)));
  REQUIRE(Until(host, guest, [&] { return guest.Connected(); }));

  // Its bye ends the session there too, without trying again
  host.Leave();
  CHECK(Until(host, guest, [&] { return !guest.Active(); }));
}

static void TestNoHost() {
  // Nothing listens there: it keeps trying, as for a host that slept
  Net::Session host, guest;
  REQUIRE(host.Listen());
  Net::Peer gone = HostAt(host);
  host.Close();
  REQUIRE(guest.Join(gone));
  CHECK(!Until(host, guest, [&] { return guest.Connected(); }, 0.5));
  CHECK(guest.GetRole() == Net::Session::Joined);
  guest.dropped -= Net::Session::Patience + 1;
  guest.Update();
  CHECK(!guest.Active());
}

// By its address alone: who the host is, it says itself
static void TestByAddress() {
  Net::Peer peer;
  CHECK(Net::ParseAddress(" 100.64.0.5 ", peer));
  CHECK_SAME(peer.address, "100.64.0.5");
  CHECK(peer.port == Net::JoinPort);
  CHECK(Net::ParseAddress("192.168.1.2:5000", peer) && peer.port == 5000);
  for (const char *wrong : { "", "host", "10.1", "1.2.3.400", "1.2.3.4:", "1.2.3.4:0", "1.2.3.4:70000", "::1" })
    CHECK(!Net::ParseAddress(wrong, peer));

  Net::Session host, guest;
  REQUIRE(host.Listen());
  host.profile = "Ada";
  guest.profile = "Kim";
  REQUIRE(Net::ParseAddress("127.0.0.1:" + to_string(host.Port()), peer));
  REQUIRE(guest.Join(peer));
  CHECK_SAME(guest.HostName(), "127.0.0.1");
  CHECK(Until(host, guest, [&] { return guest.Connected() && guest.Synced(); }));
  CHECK(!guest.HostId().empty());
  CHECK_SAME(guest.HostName(), Net::DeviceName());
  CHECK_SAME(guest.HostProfile(), "Ada");
  CHECK(Until(host, guest, [&] { return host.Members().size() == 1; }));
  CHECK_SAME(host.Members()[0].profile, "Kim");
  CHECK_SAME(host.Members()[0].address, "127.0.0.1");
}

int main() {
  TestDir();
  UserSetting::Initialize();
  TestLines();
  TestJoin();
  TestByAddress();
  TestComingBack();
  TestSilence();
  TestHostEnds();
  TestNoHost();
  Finish();
}
