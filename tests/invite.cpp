// Joining by invite: the codes, and two in this process connected through
// them, without asking anything outside.

#include "harness.h"
#include "Invite.h"
#include "Session.h"

#include <glib.h>

static void TestCodes() {
  const string print = "36:E5:DC:D4:DB:61:F1:22:C6:73:0D:3F:CF:03:FD:F1:"
                       "E4:37:CA:9D:FA:24:88:A2:C9:A3:8E:12:3F:64:75:68";
  const string sdp = "v=0\r\n"
                     "a=fingerprint:sha-256 " + print + "\r\n"
                     "a=setup:active\r\n"
                     "a=ice-ufrag:Dp6Y\r\n"
                     "a=ice-pwd:cBreiFlAZf4nd+k6+Yn5jO\r\n"
                     "a=candidate:3 1 UDP 2116025855 fd14:6af3::3c2a 34277 typ host\r\n"
                     "a=candidate:1 1 UDP 2114977791 192.168.1.34 34277 typ host\r\n"
                     "a=candidate:2 1 UDP 1677721855 203.0.113.7 51000 typ srflx raddr 0.0.0.0 rport 0\r\n";
  const string code = Invite::Encode("answer", sdp);
  CHECK(!code.empty() && code.size() < 200);
  string back;
  CHECK(Invite::Decode(code, "answer", back));
  for (const string &kept : { print, string("a=setup:active"), string("a=ice-ufrag:Dp6Y\r\n"),
                              string("a=ice-pwd:cBreiFlAZf4nd+k6+Yn5jO\r\n"),
                              string(" fd14:6af3::3c2a 34277 typ host"), string(" 192.168.1.34 34277 typ host"),
                              string(" 203.0.113.7 51000 typ srflx") })
    CHECK(back.find(kept) != string::npos);
  // Nothing more is lost in going round again
  CHECK_SAME(Invite::Encode("answer", back), code);
  // As a chat may wrap it
  CHECK(Invite::Decode("  " + code.substr(0, 20) + "\r\n " + code.substr(20) + "\n", "answer", back));

  CHECK(!Invite::Decode(code, "offer", back));
  CHECK_SAME(code.substr(0, 6), "LIN-D:");
  // The host's own start, of what can be in one
  CHECK_SAME(Invite::CleanPrefix("J-4 am: night!"), "J4am");
  CHECK_SAME(Invite::CleanPrefix("  "), "LIN");
  const string named = Invite::Encode("offer", sdp, "Jazz");
  CHECK_SAME(named.substr(0, 7), "Jazz-C:");
  CHECK(Invite::Decode(named, "offer", back));
  for (const char *wrong : { "", "hello", "LIN-D:", "LIN-D:!!!!", "LIN-D:aGVsbG8=", "LIN-C:eJw=" })
    CHECK(!Invite::Decode(wrong, "answer", back));
  // Only partly copied, wherever it was cut
  for (size_t length = 0; length < code.size() - 1; ++length)
    CHECK(!Invite::Decode(code.substr(0, length), "answer", back));
  // Without what's needed, there's no code
  CHECK(Invite::Encode("offer", "v=0\r\n").empty());
}

template <typename Condition>
static bool Until(Net::Session &a, Net::Session &b, Condition done, double seconds = 10) {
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

static void TestInvite() {
  if (!Invite::Available())
    return;
  Invite::Exchange hosting, guest;
  hosting.servers.clear();
  guest.servers.clear();
  Net::Session a, b;

  hosting.prefix = "Jam";
  hosting.Offer();
  REQUIRE(Until(a, b, [&] { return hosting.GetState() == Invite::Exchange::Offered; }));
  CHECK(!guest.Answer("not a code"));
  CHECK(!hosting.Accept(hosting.Code()));
  REQUIRE(guest.Answer(hosting.Code()));
  REQUIRE(Until(a, b, [&] { return guest.GetState() == Invite::Exchange::Answered; }));
  CHECK_SAME(hosting.Code().substr(0, 6), "Jam-C:");
  CHECK_SAME(guest.Code().substr(0, 6), "Jam-D:");
  REQUIRE(hosting.Accept(guest.Code()));
  REQUIRE(Until(a, b, [&] { return hosting.GetState() == Invite::Exchange::Ready &&
                                   guest.GetState() == Invite::Exchange::Ready; }));

  a.profile = "Ada";
  REQUIRE(a.Adopt(hosting.Take()));
  REQUIRE(b.JoinPipe(guest.Take()));
  CHECK(hosting.GetState() == Invite::Exchange::Idle);
  CHECK(Until(a, b, [&] { return b.Connected() && b.Synced() && a.Members().size() == 1; }));
  CHECK(a.GetRole() == Net::Session::Hosting);
  CHECK_SAME(b.HostProfile(), "Ada");

  // As large as a song, in pieces
  string large;
  for (int i = 0; large.size() < 1000000; ++i)
    large += to_string(i) + " ";
  a.TellAll("song", { { "midi", large } });
  Net::Session::Message message;
  CHECK(Until(a, b, [&] {
    while (b.Take(message))
      if (message.verb == "song")
        return true;
    return false;
  }));
  CHECK(message.fields["midi"] == large);

  // Leaving says so, and it isn't waited for
  b.Leave();
  CHECK(Until(a, b, [&] { return a.Members().empty(); }));
  CHECK(!a.Active());
}

int main() {
  TestDir();
  UserSetting::Initialize();
  TestCodes();
  TestInvite();
  Finish();
}
