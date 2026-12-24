// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Invite.h"
#include "Session.h"

#include <gio/gio.h>
#include <sstream>

#ifdef HAVE_DATACHANNEL
#include <rtc/rtc.h>
#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#endif

using namespace std;

namespace Invite {

  static const char *DefaultPrefix = "LIN";
  static const size_t MaxPrefix = 4;
  // Far more than any is
  static const size_t MaxCode = 4 * 1024, MaxCandidates = 32;

  // Of a connection's description (SDP) only this differs from one to the
  // next, so only this is in a code:
  //
  //   flags, ufrag, password, fingerprint, addresses, check
  //
  // ufrag and password after a byte with their length, the 32 bytes of the
  // fingerprint, then each address as a byte with its type (and whether
  // it's IPv6), its 4 or 16 bytes and the port. The check is the start of
  // a SHA-256 of all before it, against a code that was only partly copied.
  static const size_t FingerprintSize = 32, CheckSize = 2;
  static const uint8_t Passive = 1;   // flags: the answerer's side of DTLS
  static const uint8_t IPv6 = 0x80;   // type

  // The note after the prefix says which kind of code it is
  static string Note(const string &type) { return type == "offer" ? "-C" : "-D"; }

  string CleanPrefix(const string &prefix) {
    string clean;
    for (const char c : prefix)
      if (clean.size() < MaxPrefix && g_ascii_isalnum(c))
        clean += c;
    return clean.empty() ? DefaultPrefix : clean;
  }

  // Of a code that has been decoded. Only called with HAVE_DATACHANNEL.
  __attribute__((unused)) static string PrefixOf(const string &code) {
    string clean;
    for (const char c : code)
      if (!g_ascii_isspace(c))
        clean += c;
    return clean.substr(0, clean.find(':') - 2);
  }

  // By type, with how much each is preferred (RFC 8445)
  struct Type { const char *name; uint32_t preference; };
  static const Type Types[] = { { "host", 126 }, { "srflx", 100 }, { "prflx", 110 }, { "relay", 0 } };
  static const size_t TypeCount = sizeof Types / sizeof Types[0];

  static string Check(const string &bytes) {
    guint8 digest[32];
    gsize size = sizeof digest;
    GChecksum *sum = g_checksum_new(G_CHECKSUM_SHA256);
    g_checksum_update(sum, reinterpret_cast<const guchar *>(bytes.data()), bytes.size());
    g_checksum_get_digest(sum, digest, &size);
    g_checksum_free(sum);
    return string(reinterpret_cast<const char *>(digest), CheckSize);
  }

  // What follows the start of the first line that starts so
  static string Attribute(const string &sdp, const string &start) {
    for (size_t from = 0; from < sdp.size();) {
      size_t end = sdp.find('\n', from);
      if (end == string::npos)
        end = sdp.size();
      if (sdp.compare(from, start.size(), start) == 0) {
        string value = sdp.substr(from + start.size(), end - from - start.size());
        if (!value.empty() && value.back() == '\r')
          value.pop_back();
        return value;
      }
      from = end + 1;
    }
    return "";
  }

  // The addresses of the SDP, packed
  static string Candidates(const string &sdp) {
    string out;
    size_t count = 0;
    istringstream lines(sdp);
    string line;
    while (getline(lines, line) && count < MaxCandidates) {
      if (line.compare(0, 12, "a=candidate:") != 0)
        continue;
      // foundation component transport priority address port "typ" type
      istringstream words(line.substr(12));
      string foundation, transport, address, typ, type;
      int component = 0, port = 0;
      uint32_t priority = 0;
      words >> foundation >> component >> transport >> priority >> address >> port >> typ >> type;
      if (!words || component != 1 || g_ascii_strcasecmp(transport.c_str(), "UDP") != 0 ||
          port <= 0 || port > 65535)
        continue;
      size_t kind = 0;
      while (kind < TypeCount && type != Types[kind].name)
        ++kind;
      GInetAddress *parsed = g_inet_address_new_from_string(address.c_str());
      if (parsed && kind < TypeCount) {
        const bool six = g_inet_address_get_family(parsed) == G_SOCKET_FAMILY_IPV6;
        out += static_cast<char>(kind | (six ? IPv6 : 0));
        out.append(reinterpret_cast<const char *>(g_inet_address_to_bytes(parsed)),
                   g_inet_address_get_native_size(parsed));
        out += static_cast<char>(port >> 8);
        out += static_cast<char>(port & 0xFF);
        ++count;
      }
      if (parsed)
        g_object_unref(parsed);
    }
    return out;
  }

  string Encode(const string &type, const string &sdp, const string &prefix) {
    const string ufrag = Attribute(sdp, "a=ice-ufrag:"), password = Attribute(sdp, "a=ice-pwd:");
    const string print = Attribute(sdp, "a=fingerprint:sha-256 ");
    const string addresses = Candidates(sdp);

    string fingerprint;
    for (size_t i = 0; i + 1 < print.size(); i += 3) {
      const int high = g_ascii_xdigit_value(print[i]), low = g_ascii_xdigit_value(print[i + 1]);
      if (high < 0 || low < 0)
        return "";
      fingerprint += static_cast<char>(high * 16 + low);
    }
    if (ufrag.empty() || ufrag.size() > 255 || password.empty() || password.size() > 255 ||
        fingerprint.size() != FingerprintSize || addresses.empty())
      return "";

    string bytes;
    bytes += static_cast<char>(Attribute(sdp, "a=setup:") == "passive" ? Passive : 0);
    bytes += static_cast<char>(ufrag.size()) + ufrag;
    bytes += static_cast<char>(password.size()) + password;
    bytes += fingerprint + addresses;
    bytes += Check(bytes);

    gchar *text = g_base64_encode(reinterpret_cast<const guchar *>(bytes.data()), bytes.size());
    string code = CleanPrefix(prefix) + Note(type) + ":" + text;
    g_free(text);
    while (code.back() == '=')
      code.pop_back();
    return code;
  }

  // The whole description again, around what the code has
  bool Decode(const string &code, const string &type, string &sdp) {
    sdp.clear();
    if (code.size() > MaxCode)
      return false;
    // Chats wrap long lines
    string clean;
    for (const char c : code)
      if (!g_ascii_isspace(c))
        clean += c;
    // Any prefix: it's the host's choice
    const size_t colon = clean.find(':');
    if (colon == string::npos || colon < 3 || clean.compare(colon - 2, 2, Note(type)) != 0 ||
        CleanPrefix(clean.substr(0, colon - 2)) != clean.substr(0, colon - 2))
      return false;
    string text = clean.substr(colon + 1);
    while (text.size() % 4)
      text += '=';
    gsize size = 0;
    guchar *decoded = g_base64_decode(text.c_str(), &size);
    string bytes(reinterpret_cast<const char *>(decoded), size);
    g_free(decoded);
    if (bytes.size() <= CheckSize || Check(bytes.substr(0, bytes.size() - CheckSize)) !=
                                       bytes.substr(bytes.size() - CheckSize))
      return false;
    bytes.resize(bytes.size() - CheckSize);

    size_t at = 0;
    bool complete = true;
    const auto take = [&](size_t count) {
      if (count > bytes.size() - at) {
        complete = false;
        return string();
      }
      at += count;
      return bytes.substr(at - count, count);
    };
    const auto byte = [&]() {
      const string one = take(1);
      return one.empty() ? 0 : static_cast<uint8_t>(one[0]);
    };
    // Letters, digits, + and /: nothing that would start a line of its own
    const auto plain = [](const string &value) {
      for (const char c : value)
        if (!g_ascii_isalnum(c) && c != '+' && c != '/')
          return false;
      return !value.empty();
    };

    const uint8_t flags = byte();
    const string ufrag = take(byte());
    const string password = take(byte());
    const string fingerprint = take(FingerprintSize);
    if (!complete || !plain(ufrag) || !plain(password))
      return false;

    string candidates, first_address, first_port;
    bool first_six = false;
    size_t count = 0;
    while (at < bytes.size() && count < MaxCandidates) {
      const uint8_t kind = byte();
      const bool six = kind & IPv6;
      const string raw = take(six ? 16 : 4);
      const uint32_t port_high = byte(), port = port_high << 8 | byte();
      if (!complete || (kind & ~IPv6) >= TypeCount || port == 0)
        return false;
      GInetAddress *address = g_inet_address_new_from_bytes(
          reinterpret_cast<const guint8 *>(raw.data()), six ? G_SOCKET_FAMILY_IPV6 : G_SOCKET_FAMILY_IPV4);
      gchar *shown = g_inet_address_to_string(address);
      g_object_unref(address);
      const Type &of = Types[kind & ~IPv6];
      // In the order they came in, which was by preference
      const uint32_t priority = of.preference << 24 | (65535 - count) << 8 | 255;
      ++count;
      candidates += "a=candidate:" + to_string(count) + " 1 UDP " + to_string(priority) + " " + shown + " " +
                    to_string(port) + " typ " + of.name + "\r\n";
      if (first_address.empty()) {
        first_address = shown;
        first_port = to_string(port);
        first_six = six;
      }
      g_free(shown);
    }
    if (count == 0 || at != bytes.size())
      return false;

    string print;
    for (const char c : fingerprint) {
      char hex[4];
      g_snprintf(hex, sizeof hex, "%02X", static_cast<uint8_t>(c));
      print += (print.empty() ? "" : ":") + string(hex);
    }
    const string setup = type == "offer" ? "actpass" : flags & Passive ? "passive" : "active";
    sdp = "v=0\r\n"
          "o=rtc 1 0 IN IP4 127.0.0.1\r\n"
          "s=-\r\n"
          "t=0 0\r\n"
          "a=group:BUNDLE 0\r\n"
          "a=msid-semantic:WMS *\r\n"
          "a=ice-options:ice2 trickle\r\n"
          "a=fingerprint:sha-256 " + print + "\r\n"
          "m=application " + first_port + " UDP/DTLS/SCTP webrtc-datachannel\r\n"
          "c=IN " + (first_six ? "IP6 " : "IP4 ") + first_address + "\r\n"
          "a=mid:0\r\n"
          "a=sendrecv\r\n"
          "a=sctp-port:5000\r\n"
          "a=max-message-size:262144\r\n"
          "a=setup:" + setup + "\r\n"
          "a=ice-ufrag:" + ufrag + "\r\n"
          "a=ice-pwd:" + password + "\r\n" +
          candidates +
          "a=end-of-candidates\r\n";
    return true;
  }

  Exchange &Local() {
    static Exchange exchange;
    return exchange;
  }

  void Update() {
    Exchange &exchange = Local();
    if (exchange.GetState() != Exchange::Ready)
      return;
    const bool host = exchange.Hosts();
    unique_ptr<Net::Pipe> pipe = exchange.Take();
    if (host)
      Net::LocalSession().Adopt(std::move(pipe));
    else
      Net::LocalSession().JoinPipe(std::move(pipe));
  }

#ifndef HAVE_DATACHANNEL

  bool Available() { return false; }

  struct Exchange::Peer { };
  Exchange::Exchange() { }
  void Exchange::Offer() { Fail("Built without invites."); }
  bool Exchange::Answer(const string &) { return false; }
  bool Exchange::Accept(const string &) { return false; }
  void Exchange::Cancel() { state = Idle; }
  Exchange::State Exchange::GetState() { return state; }
  const string &Exchange::Code() { return code; }
  unique_ptr<Net::Pipe> Exchange::Take() { return nullptr; }
  bool Exchange::Start() { return false; }
  void Exchange::Fail(const string &what) { state = Failed; why = what; }

#else

  bool Available() { return true; }

  // What libdatachannel's own threads fill in
  struct Exchange::Peer {
    ~Peer() {
      // These wait for the callbacks under way
      if (channel >= 0)
        rtcDeleteDataChannel(channel);
      if (connection >= 0)
        rtcDeletePeerConnection(connection);
      Forget(number);
    }

    int number = 0, connection = -1;
    atomic<int> channel { -1 };
    atomic<bool> gathered { false }, open { false }, ended { false };
    mutex lock;
    string in;

    // Callbacks get a number, not a pointer: one that comes late finds nothing
    static mutex peers_lock;
    static map<int, Peer *> peers;
    static int last;
    static void Forget(int number) {
      lock_guard<mutex> hold(peers_lock);
      peers.erase(number);
    }
    template <typename Do>
    static void With(void *number, Do what) {
      lock_guard<mutex> hold(peers_lock);
      const auto found = peers.find(static_cast<int>(reinterpret_cast<intptr_t>(number)));
      if (found != peers.end())
        what(*found->second);
    }

    static void Gathering(int, rtcGatheringState gathering, void *ptr) {
      if (gathering == RTC_GATHERING_COMPLETE)
        With(ptr, [](Peer &p) { p.gathered = true; });
    }
    static void StateChanged(int, rtcState now, void *ptr) {
      if (now == RTC_FAILED || now == RTC_CLOSED || now == RTC_DISCONNECTED)
        With(ptr, [](Peer &p) { p.ended = true; });
    }
    static void Opened(int, void *ptr) { With(ptr, [](Peer &p) { p.open = true; }); }
    static void Closed(int, void *ptr) { With(ptr, [](Peer &p) { p.ended = true; }); }
    static void Message(int, const char *bytes, int size, void *ptr) {
      // Text (size < 0) isn't something the game sends
      if (size <= 0)
        return;
      With(ptr, [&](Peer &p) {
        lock_guard<mutex> hold(p.lock);
        // Nobody reading it, or junk
        if (p.in.size() + size > 16 * 1024 * 1024)
          p.ended = true;
        else
          p.in.append(bytes, size);
      });
    }
    static void Listen(int channel) {
      rtcSetOpenCallback(channel, Opened);
      rtcSetClosedCallback(channel, Closed);
      rtcSetMessageCallback(channel, Message);
    }
    static void Incoming(int, int channel, void *ptr) {
      bool wanted = false;
      With(ptr, [&](Peer &p) {
        if (p.channel < 0) {
          p.channel = channel;
          wanted = true;
        }
      });
      if (!wanted)
        return;
      Listen(channel);
      // It may be open already
      if (rtcIsOpen(channel))
        Opened(channel, ptr);
    }
  };

  mutex Exchange::Peer::peers_lock;
  map<int, Exchange::Peer *> Exchange::Peer::peers;
  int Exchange::Peer::last = 0;

  namespace {
    // The open channel of one, as the session uses it
    template <typename Peer>
    class ChannelPipe : public Net::Pipe {
    public:
      explicit ChannelPipe(shared_ptr<Peer> peer) : peer(peer) { }

      bool Receive(string &into) override {
        const bool ended = peer->ended;
        lock_guard<mutex> hold(peer->lock);
        into += peer->in;
        peer->in.clear();
        return !ended;
      }

      // In pieces: a message has a largest size, a song is larger
      void Send(const string &bytes) override {
        static const size_t Piece = 16 * 1024;
        for (size_t from = 0; from < bytes.size() && !peer->ended; from += Piece)
          if (rtcSendMessage(peer->channel, bytes.data() + from,
                             static_cast<int>(min(Piece, bytes.size() - from))) < 0)
            peer->ended = true;
      }

    private:
      shared_ptr<Peer> peer;
    };
  }

  Exchange::Exchange() : servers({ "stun:stun.l.google.com:19302" }) { }

  void Exchange::Fail(const string &what) {
    peer.reset();
    code.clear();
    state = Failed;
    why = what;
  }

  void Exchange::Cancel() {
    peer.reset();
    code.clear();
    why.clear();
    state = Idle;
  }

  bool Exchange::Start() {
    Cancel();
    peer = make_shared<Peer>();
    {
      lock_guard<mutex> hold(Peer::peers_lock);
      peer->number = ++Peer::last;
      Peer::peers[peer->number] = peer.get();
    }
    vector<const char *> urls;
    for (const string &server : servers)
      urls.push_back(server.c_str());
    rtcConfiguration config = {};
    config.iceServers = urls.data();
    config.iceServersCount = static_cast<int>(urls.size());
    // As the library has it, it gives up after some 13 s of a path that
    // says nothing, before the session does (and only on the side that has
    // something to send, the guest with its pings). Resent often enough for
    // that to be the session's call, and to be back soon when the path is.
    rtcSctpSettings transport = {};
    transport.maxRetransmitTimeoutMs = 2000;
    transport.maxRetransmitAttempts = 30;
    rtcSetSctpSettings(&transport);
    peer->connection = rtcCreatePeerConnection(&config);
    if (peer->connection < 0) {
      Fail("The connection can't be set up.");
      return false;
    }
    rtcSetUserPointer(peer->connection, reinterpret_cast<void *>(static_cast<intptr_t>(peer->number)));
    rtcSetGatheringStateChangeCallback(peer->connection, Peer::Gathering);
    rtcSetStateChangeCallback(peer->connection, Peer::StateChanged);
    state = Making;
    since = g_get_monotonic_time();
    return true;
  }

  void Exchange::Offer() {
    if (!Start())
      return;
    host = true;
    peer->channel = rtcCreateDataChannel(peer->connection, "linthesia");
    if (peer->channel < 0)
      Fail("The connection can't be set up.");
    else
      Peer::Listen(peer->channel);
  }

  bool Exchange::Answer(const string &offer) {
    string sdp;
    if (!Decode(offer, "offer", sdp) || !Start())
      return false;
    host = false;
    prefix = PrefixOf(offer);
    rtcSetDataChannelCallback(peer->connection, Peer::Incoming);
    if (rtcSetRemoteDescription(peer->connection, sdp.c_str(), "offer") < 0) {
      Cancel();
      return false;
    }
    return true;
  }

  bool Exchange::Accept(const string &answer) {
    string sdp;
    if (GetState() != Offered || !Decode(answer, "answer", sdp) ||
        rtcSetRemoteDescription(peer->connection, sdp.c_str(), "answer") < 0)
      return false;
    state = Connecting;
    return true;
  }

  Exchange::State Exchange::GetState() {
    if (!peer)
      return state;
    if (peer->ended)
      Fail("It couldn't connect. The networks may not let each other in.");
    else if (peer->open)
      state = Ready;
    // Without an answer from the STUN server, with what there is
    else if (state == Making && (peer->gathered || g_get_monotonic_time() - since > 8 * G_USEC_PER_SEC)) {
      static char sdp[16 * 1024];
      if (rtcGetLocalDescription(peer->connection, sdp, sizeof sdp) < 0)
        Fail("The connection can't be set up.");
      else if ((code = Encode(host ? "offer" : "answer", sdp, prefix)).empty())
        Fail("The connection can't be set up: is there a network?");
      else
        state = host ? Offered : Answered;
    }
    return state;
  }

  const string &Exchange::Code() { return code; }

  unique_ptr<Net::Pipe> Exchange::Take() {
    if (GetState() != Ready)
      return nullptr;
    unique_ptr<Net::Pipe> pipe(new ChannelPipe<Peer>(peer));
    peer.reset();
    Cancel();
    return pipe;
  }

#endif
}
