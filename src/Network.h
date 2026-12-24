// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __NETWORK_H
#define __NETWORK_H

#include <cstdint>
#include <string>
#include <vector>

typedef struct _GSocket GSocket;
typedef struct _GSocketAddress GSocketAddress;

// Linthesia on other devices of the local network: each tells it's there
// with a small UDP packet, sent to the whole network (broadcast) every
// few seconds, and lists the others it hears. What they do together
// (share songs, play a song's tracks, change settings from a phone) goes
// over connections of its own, to the address and port found here.
//
// GIO's sockets, which work the same on Linux, macOS, Android and Windows.
// iOS can't broadcast without an entitlement from Apple: it'll find
// devices with Bonjour instead, behind the same Discovery.
namespace Net {

  // Where they listen and announce. The same on every device.
  const int DiscoveryPort = 47820;

  // Where a host takes connections (TCP), if it's free: to join it by
  // its address, where it isn't heard, as over a VPN
  const int JoinPort = 47820;

  struct Peer {
    std::string id;        // Made once per install, kept in the settings
    std::string name;      // The device's, to show
    std::string platform;  // linux, macos, android, ios, windows
    std::string address;   // Where it was heard from
    int port = 0;          // Where it takes connections, 0 for none yet
    int64_t heard = 0;     // When it was last heard, g_get_monotonic_time
  };

  class Discovery {
  public:
    ~Discovery() { Stop(); }

    // Opens the socket and announces at once. False if it can't (no
    // network, or the port is in use without reuse). port is where this
    // one takes connections, told to the others.
    bool Start(int port = 0);

    // Says goodbye, so the others drop it at once, and closes
    void Stop();

    bool Running() const { return socket != nullptr; }

    // Often (each frame): reads what came, announces when it's time,
    // drops who wasn't heard for a while. True when Peers changed.
    bool Update();

    const std::vector<Peer> &Peers() const { return peers; }

    // This device, as the others see it
    const std::string &Id() const { return id; }
    const std::string &Name() const { return name; }

    // For tests: listen on another port, and announce to these
    // addresses ("127.0.0.1:47821") instead of the network
    int listen_port = DiscoveryPort;
    std::vector<std::string> targets;

  private:
    void Announce(bool bye = false);
    bool Read();
    bool Expire();

    GSocket *socket = nullptr;
    std::vector<GSocketAddress *> to;
    std::string id, name, platform;
    int port = 0;
    int64_t announced = 0;
    std::vector<Peer> peers;
  };

  // The game's own, updated by main(). Started when it's on.
  Discovery &Local();

  // Whether this device looks for others and shows itself to them: off
  // until the user turns it on, since it tells the device's name. Kept in
  // the settings; turning it on or off starts or stops Local().
  bool Enabled();
  void SetEnabled(bool on);

  // Local() and LocalSession() going, as when it's turned on
  void StartLocal();

  // This device's id: random, made the first time, kept in the settings
  std::string DeviceId();

  // The device's name: the host name, the model on Android
  std::string DeviceName();

  // "100.64.0.5", or "100.64.0.5:47820": the address and port of a Peer
  // known by nothing else. False if it isn't an IPv4 address.
  bool ParseAddress(const std::string &text, Peer &peer);

  // What the announcements carry, as text: "LINTHESIA 1" then key=value
  // lines. Unknown keys are skipped, so later versions can add some.
  std::string Encode(const Peer &peer, bool bye);
  bool Decode(const std::string &text, Peer &peer, bool &bye);
}

#endif // __NETWORK_H
