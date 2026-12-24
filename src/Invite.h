// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __INVITE_H
#define __INVITE_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Pipe.h"

// Joining over the internet without a server: the host makes a code, the
// guest answers it with another, and each sends theirs by whatever they
// trust (a chat, a mail). They hold what's needed to find each other
// (ICE, with a public STUN server to learn one's own address) and to know
// that the encrypted connection (DTLS) is with who made the code.
//
// Only with libdatachannel (extra/datachannel.sh): see Available.
namespace Invite {

  // Whether it was built with it
  bool Available();

  class Exchange {
  public:
    enum State {
      Idle,
      Making,      // The code, which takes a moment
      Offered,     // Host: Code() is to be sent, and the reply given to Accept
      Answered,    // Guest: Code() is to be sent back. Then it connects.
      Connecting,  // Host: the reply is in
      Ready,       // Connected: Take() it
      Failed,      // See Why()
    };

    Exchange();
    ~Exchange() { Cancel(); }

    // What the host's codes start with (see CleanPrefix). The guest's
    // reply starts the same.
    std::string prefix;

    // Host: starts on a code to send
    void Offer();
    // Guest: a code that came, to answer. False if it isn't one.
    bool Answer(const std::string &offer);
    // Host: the guest's reply. False if it isn't one.
    bool Accept(const std::string &answer);
    void Cancel();

    State GetState();
    bool Hosts() const { return host; }
    const std::string &Code();
    const std::string &Why() const { return why; }

    // Once Ready: the connection, and Idle again
    std::unique_ptr<Net::Pipe> Take();

    // For tests: none, so that nothing outside is asked
    std::vector<std::string> servers;

  private:
    struct Peer;
    bool Start();
    void Fail(const std::string &what);

    std::shared_ptr<Peer> peer;
    State state = Idle;
    bool host = false;
    std::string code, why;
    // Only used with HAVE_DATACHANNEL
    int64_t since __attribute__((unused)) = 0;
  };

  // The game's own
  Exchange &Local();

  // Often (each frame): once connected, hands the connection to the session
  void Update();

  // Up to 4 letters and digits of what's given. LIN if there are none.
  std::string CleanPrefix(const std::string &prefix);

  // A code starts with the prefix and a note: "LIN-C:" for an offer,
  // "LIN-D:" for an answer.
  //
  // A code and back: what it says ("offer" or "answer"), in letters that
  // any chat keeps. Of the connection's description (SDP) only what differs
  // is in the code; Decode makes the rest again. Encode gives nothing for
  // a description without what's needed.
  std::string Encode(const std::string &type, const std::string &sdp, const std::string &prefix = "");
  bool Decode(const std::string &code, const std::string &type, std::string &sdp);
}

#endif // __INVITE_H
