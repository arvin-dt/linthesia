// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __SESSION_H
#define __SESSION_H

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Network.h"
#include "Pipe.h"

typedef struct _GSocket GSocket;

// Devices doing something together: one hosts, the others join it. Over
// TCP, to the port each one announces (Net::Discovery). The host's clock
// is the session's: those that joined learn how far theirs is from it, so
// that a song can start at the same moment everywhere.
//
// While in one the device stays awake (main.cpp), and a dropped
// connection isn't the end: the one that joined tries again for a while,
// and the host keeps its place.
namespace Net {

  // A connection, and what's known of the device at the other end
  struct Link {
    GSocket *socket = nullptr;
    std::shared_ptr<Pipe> pipe;  // Or this: see Invite
    bool Up() const { return socket || pipe; }
    bool connecting = false;   // TCP not up yet
    std::string id, name, address;
    std::string in, out;       // Lines not read yet, and not sent yet
    int64_t heard = 0;         // Last time anything came
    bool ended = false;        // Said bye (or busy): not coming back
    bool visit = false;        // Only brings something, and goes: not in the session
    bool aside = false;        // Said it went to another app, and nothing since
    bool resting = false;      // On a break
    std::string profile;       // Who plays there
  };

  class Session {
  public:
    enum Role { Alone, Hosting, Joined };

    ~Session() { Close(); }

    // Takes joins on a port of its own (0: any free one). False if it can't.
    bool Listen(int port = 0);
    int Port() const { return port; }

    // Joins that one, which hosts. Not while hosting others.
    bool Join(const Peer &host);

    // A connection made otherwise (see Invite): one that joins this host,
    // or the way to the host. Lost, it can't be made again, so it isn't
    // waited for. False if it can't be, and then it's closed.
    bool Adopt(std::unique_ptr<Pipe> guest);
    bool JoinPipe(std::unique_ptr<Pipe> host);

    // Leaves the host, or lets go of all that joined
    void Leave();

    // Stops listening too
    void Close();

    // Often (each frame): takes joins, reads, keeps the clock. True when
    // who's in the session, or how it's going, changed.
    bool Update();

    Role GetRole() const;
    bool Active() const { return GetRole() != Alone; }

    // Joined: the host, connected or being connected again
    const std::string &HostId() const { return target.id; }
    const std::string &HostName() const { return target.name; }
    const std::string &HostAddress() const { return target.address; }
    const std::string &HostProfile() const { return host.profile; }

    // Joined over the internet (Invite) or a VPN, rather than the local
    // network: the host's own device can't be heard, so this one plays for itself
    bool Remote() const;

    // Who plays here, told to those connected from now on
    std::string profile;
    bool Connected() const;

    // Hosting: who joined. Away ones dropped off and may come back.
    struct Member {
      std::string id, name, address;
      bool away = false;
      std::string profile;
    };
    std::vector<Member> Members() const;

    // The session's time, in microseconds of the host's
    // g_get_monotonic_time. On the host it's its own.
    int64_t HostNow() const;

    // Joined: whether the clock is known yet, and how far off it may be
    bool Synced() const;
    // Known at least once: still good enough while connecting again
    bool ClockKnown() const { return !joined || clock_known; }
    int64_t Uncertainty() const;

    // What the devices tell each other, beyond being there: see Ensemble.
    // From the host to all that joined, or to one of them, or to the host.
    typedef std::map<std::string, std::string> Fields;
    void TellAll(const std::string &verb, const Fields &fields);
    void TellMember(const std::string &id, const std::string &verb, const Fields &fields);
    void TellHost(const std::string &verb, const Fields &fields);

    // To one that isn't in the session: connects, says it, and goes. Also
    // while this one is in a session, or that one is. How it went:
    // Visiting, Delivered or Failed, by the id given.
    enum Visit { Visiting, Delivered, Failed };
    void VisitWith(const Peer &peer, const std::string &verb, const Fields &fields);
    // Says several things, one after the other, in the same visit
    typedef std::vector<std::pair<std::string, Fields> > Says;
    void VisitWithAll(const Peer &peer, const Says &says);
    std::map<std::string, Visit> Visits() const { return visited; }

    // What came, in order. "joined" is told by the session itself, each
    // time one joins or comes back. Visitors' come too.
    struct Message {
      std::string from, verb;
      Fields fields;
    };
    bool Take(Message &message);

    // How long a dropped one is waited for
    static const int64_t Patience;

    // Silent this long, a connection is warned about, and then taken as
    // gone. By invite there's no way back, so it's given longer.
    static const int64_t Heed, Quiet, QuietInvited, QuietResting;

    // What's wrong with the connection, to show wherever one is: gone
    // quiet, being tried again, or just lost. Empty when all is well.
    std::string Warning() const;
    // Shown by Warning for a while, when nothing is wrong right now
    void Notice(const std::string &what);
    // This app is left for another: the others are told before it pauses
    void Aside();
    // On a break: the others are told, and wait much longer through
    // silence, until it's over
    void TakeBreak(bool on);
    bool OnBreak() const { return resting; }
    // This one, or one it's connected with
    bool AnyoneOnBreak() const;

  private:
    struct Sample { int64_t round_trip, offset; };

    void Accept();
    bool Read(Link &link);
    void Flush(Link &link);
    void Send(Link &link, const std::string &line);
    bool Handle(Link &link, const std::string &line);
    void Drop(Link &link);
    void Retire(Link &link);
    void Drain(bool all);
    void Connect();
    void Hello(Link &link);
    int64_t Limit(const Link &link, bool way_back) const;

    bool resting = false;
    int64_t updated = 0;    // the last Update

    std::string notice;
    int64_t notice_until = 0;

    GSocket *listener = nullptr;
    int port = 0;

    // Said their last: read until the other end closes too. Closed at
    // once, with what it sent still unread, the system would reset the
    // connection, and the last words could be lost on the way.
    std::vector<Link> closing;

    // Hosting
    std::vector<Link> members;
    std::map<std::string, Member> away;     // by id
    std::map<std::string, int64_t> left_at; // when each went away

    // Joined
    Peer target;            // where the host is
    Link host;
    bool joined = false;    // wants to be in the host's session
    bool host_busy = false; // the host turned us away: it's in another session
    int64_t dropped = 0;    // when the connection went, 0 while up
    int64_t retry = 0;      // next attempt at connecting again
    int64_t pinged = 0;
    int pings = 0;
    std::vector<Sample> samples;
    int64_t offset = 0;     // host's time minus ours
    bool clock_known = false;

    std::deque<Message> inbox;

    // Going to others, with what they bring
    struct Outgoing {
      std::string id;
      Link link;
      int64_t started = 0;
    };
    std::vector<Outgoing> visiting;
    std::map<std::string, Visit> visited;
    void UpdateVisits();
    void Hello(Link &link, bool visit);
  };

  // The game's own, beside Local(): listens while the network is on
  Session &LocalSession();

  // Lines of the session: a verb, then key=value, separated by tabs
  std::string Line(const std::string &verb, const std::map<std::string, std::string> &fields);
  bool ParseLine(const std::string &line, std::string &verb, std::map<std::string, std::string> &fields);
}

#endif // __SESSION_H
