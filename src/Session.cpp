// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Session.h"

#include <algorithm>
#include <cstdio>
#include <iostream>

#include <gio/gio.h>
#ifndef _WIN32
#include <netinet/in.h>
#include <netinet/tcp.h>
#endif

using namespace std;

namespace Net {

  const int64_t Session::Patience = 60 * G_USEC_PER_SEC;

  // Pings keep a connection busy, so silence means trouble: the other
  // device slept, or left the network without a word
  const int64_t Session::Heed = 2 * G_USEC_PER_SEC;
  const int64_t Session::Quiet = 10 * G_USEC_PER_SEC;
  // (under the 30 s after which the invite's library gives up itself)
  const int64_t Session::QuietInvited = 25 * G_USEC_PER_SEC;

  const int64_t Session::QuietResting = 5 * 60 * G_USEC_PER_SEC;

  static const int64_t NoticeShown = 8 * G_USEC_PER_SEC;

  // Pings, all the time: a phone on mobile data lets its radio doze between
  // packets that are far apart, and what's played then waits for it
  static const int FastPings = 10;
  static const int64_t FastEvery = G_USEC_PER_SEC / 10;
  static const int64_t SlowEvery = G_USEC_PER_SEC / 10;

  // The clock goes by the quickest round trips of the last ones: those
  // waited least in queues on the way, so they're the most even
  static const size_t KeptSamples = 320;   // half a minute of them
  static const size_t NeededSamples = 4;

  static const int64_t RetryEvery = 2 * G_USEC_PER_SEC;

  // More than any line should be: someone sending junk. The longest is a song.
  static const size_t MaxLine = 8 * 1024 * 1024;

  // Messages nobody took: the oldest go
  static const size_t MaxInbox = 256;

  Session &LocalSession() {
    static Session session;
    return session;
  }

  // Sent at once, not kept back to be sent with more: notes that are played
  static void Promptly(GSocket *socket) {
    g_socket_set_option(socket, IPPROTO_TCP, TCP_NODELAY, 1, nullptr);
  }

  // Tabs and line breaks separate: values can't hold them
  static string Clean(string s) {
    replace(s.begin(), s.end(), '\t', ' ');
    replace(s.begin(), s.end(), '\n', ' ');
    replace(s.begin(), s.end(), '\r', ' ');
    return s;
  }

  string Line(const string &verb, const map<string, string> &fields) {
    string line = verb;
    for (const auto &field : fields)
      line += "\t" + Clean(field.first) + "=" + Clean(field.second);
    return line + "\n";
  }

  bool ParseLine(const string &line, string &verb, map<string, string> &fields) {
    fields.clear();
    size_t start = 0;
    size_t tab = line.find('\t');
    verb = line.substr(0, tab);
    while (tab != string::npos) {
      start = tab + 1;
      tab = line.find('\t', start);
      const string field = line.substr(start, tab == string::npos ? string::npos : tab - start);
      const size_t equal = field.find('=');
      if (equal != string::npos)
        fields[field.substr(0, equal)] = field.substr(equal + 1);
    }
    return !verb.empty();
  }

  static int64_t Number(const map<string, string> &fields, const string &key) {
    auto i = fields.find(key);
    return i == fields.end() ? 0 : g_ascii_strtoll(i->second.c_str(), nullptr, 10);
  }

  static string Field(const map<string, string> &fields, const string &key) {
    auto i = fields.find(key);
    return i == fields.end() ? "" : i->second;
  }

  static void Warn(const char *what, GError *error) {
    cout << "WARNING :: " << what << ": " << (error ? error->message : "?") << endl;
    if (error)
      g_error_free(error);
  }

  bool Session::Listen(int wanted) {
    if (listener)
      return true;
    GError *error = nullptr;
    listener = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_TCP, &error);
    if (!listener) {
      Warn("can't take joins", error);
      return false;
    }
    g_socket_set_blocking(listener, FALSE);

    GInetAddress *any = g_inet_address_new_any(G_SOCKET_FAMILY_IPV4);
    GSocketAddress *here = g_inet_socket_address_new(any, wanted);
    const bool bound = g_socket_bind(listener, here, TRUE, &error) && g_socket_listen(listener, &error);
    g_object_unref(here);
    g_object_unref(any);
    if (!bound) {
      Warn("can't take joins", error);
      g_object_unref(listener);
      listener = nullptr;
      return false;
    }

    GSocketAddress *local = g_socket_get_local_address(listener, nullptr);
    port = local ? g_inet_socket_address_get_port(G_INET_SOCKET_ADDRESS(local)) : 0;
    if (local)
      g_object_unref(local);
    return true;
  }

  void Session::Close() {
    Leave();
    // Quitting: a moment for the byes to go
    const int64_t end = g_get_monotonic_time() + G_USEC_PER_SEC / 4;
    while (!closing.empty() && g_get_monotonic_time() < end) {
      Drain(false);
      g_usleep(5000);
    }
    Drain(true);
    if (listener) {
      g_socket_close(listener, nullptr);
      g_object_unref(listener);
      listener = nullptr;
    }
    port = 0;
  }

  void Session::Drop(Link &link) {
    link.pipe.reset();
    if (link.socket) {
      g_socket_close(link.socket, nullptr);
      g_object_unref(link.socket);
      link.socket = nullptr;
    }
    link.connecting = false;
    link.aside = link.resting = false;
    link.in.clear();
    link.out.clear();
  }

  void Session::Retire(Link &link) {
    if (link.pipe) {
      // Kept a moment, for the last words to go
      Flush(link);
      Link last;
      last.pipe = link.pipe;
      last.heard = g_get_monotonic_time();
      closing.push_back(last);
      Drop(link);
      return;
    }
    if (!link.socket)
      return;
    if (link.connecting) {
      Drop(link);
      return;
    }
    Flush(link);
    g_socket_shutdown(link.socket, FALSE, TRUE, nullptr);
    Link last;
    last.socket = link.socket;
    last.heard = g_get_monotonic_time();
    closing.push_back(last);
    link.socket = nullptr;
    Drop(link);
  }

  void Session::Drain(bool all) {
    const int64_t now = g_get_monotonic_time();
    for (size_t i = 0; i < closing.size();) {
      Link &link = closing[i];
      char buffer[1024];
      bool done = all || now - link.heard > Quiet / 3;
      while (!done && link.socket) {
        GError *error = nullptr;
        const gssize size = g_socket_receive(link.socket, buffer, sizeof buffer, nullptr, &error);
        if (size < 0) {
          done = !g_error_matches(error, G_IO_ERROR, G_IO_ERROR_WOULD_BLOCK);
          g_error_free(error);
          break;
        }
        done = size == 0;
      }
      if (done) {
        Drop(link);
        closing.erase(closing.begin() + i);
      } else
        ++i;
    }
  }

  void Session::Leave() {
    if (joined && host.Up() && !host.connecting)
      Send(host, Line("bye", {}));
    Retire(host);
    host = Link();
    target = Peer();
    joined = false;
    host_busy = false;
    dropped = 0;
    samples.clear();
    pings = 0;
    offset = 0;
    clock_known = false;
    inbox.clear();
    resting = false;

    for (Link &member : members) {
      Send(member, Line("bye", {}));
      Retire(member);
    }
    members.clear();
    away.clear();
    left_at.clear();
  }

  Session::Role Session::GetRole() const {
    if (joined)
      return Joined;
    for (const Link &link : members)
      if (!link.visit && !link.id.empty())
        return Hosting;
    return away.empty() ? Alone : Hosting;
  }

  bool Session::Connected() const {
    return joined && host.Up() && !host.connecting && !host.id.empty();
  }

  vector<Session::Member> Session::Members() const {
    vector<Member> list;
    for (const Link &link : members)
      if (!link.id.empty() && !link.visit)
        list.push_back({ link.id, link.name, link.address, false, link.profile });
    for (const auto &gone : away)
      list.push_back(gone.second);
    return list;
  }

  void Session::Notice(const string &what) {
    notice = what;
    notice_until = g_get_monotonic_time() + NoticeShown;
  }

  void Session::Aside() {
    const string line = Line("aside", {});
    if (joined && Connected()) {
      Send(host, line);
      Flush(host);
    }
    for (Link &link : members)
      if (!link.id.empty() && !link.visit) {
        Send(link, line);
        Flush(link);
      }
  }

  void Session::TakeBreak(bool on) {
    resting = on;
    const string line = Line("break", { { "on", on ? "1" : "0" } });
    if (joined && Connected()) {
      Send(host, line);
      Flush(host);
    }
    for (Link &link : members)
      if (!link.id.empty() && !link.visit) {
        Send(link, line);
        Flush(link);
      }
  }

  bool Session::AnyoneOnBreak() const {
    if (resting || (joined && host.resting))
      return true;
    for (const Link &link : members)
      if (link.resting)
        return true;
    return false;
  }

  // How long this one may be silent. One that said it went to another app
  // is likely to be back, if not at once.
  int64_t Session::Limit(const Link &link, bool way_back) const {
    return link.resting ? QuietResting : link.aside ? Patience : way_back ? Quiet : QuietInvited;
  }

  string Session::Warning() const {
    const int64_t now = g_get_monotonic_time();
    const auto silent = [&](const Link &link, const string &name) {
      const int64_t limit = Limit(link, !link.pipe);
      const int64_t left = max<int64_t>(1, (limit - (now - link.heard) + G_USEC_PER_SEC - 1) / G_USEC_PER_SEC);
      const bool here = now - link.heard <= Heed && !link.aside;
      const string what = link.resting ? name + " is taking a break." :
                          link.aside ? name + " switched to another app." : "No word from " + name + ".";
      // A break with the game open: nothing is running out
      return link.resting && here ? what : what + " Giving up in " + to_string(left) + " s.";
    };
    if (joined) {
      if (dropped)
        return "Lost " + target.name + ". Trying to connect again...";
      if (Connected() && (host.resting || host.aside || now - host.heard > Heed))
        return silent(host, target.name);
    } else {
      for (const Link &link : members)
        if (!link.id.empty() && !link.visit && (link.resting || link.aside || now - link.heard > Heed))
          return silent(link, link.name);
      if (!away.empty())
        return away.begin()->second.name + " dropped off, and may come back.";
    }
    return now < notice_until ? notice : "";
  }

  int64_t Session::HostNow() const {
    return g_get_monotonic_time() + (joined ? offset : 0);
  }

  bool Session::Synced() const {
    return !joined || samples.size() >= NeededSamples;
  }

  int64_t Session::Uncertainty() const {
    if (!joined)
      return 0;
    int64_t best = INT64_MAX;
    for (const Sample &s : samples)
      best = min(best, s.round_trip);
    return samples.empty() ? INT64_MAX : best / 2;
  }

  void Session::Send(Link &link, const string &line) {
    link.out += line;
  }

  void Session::Flush(Link &link) {
    if (link.pipe) {
      if (!link.out.empty())
        link.pipe->Send(link.out);
      link.out.clear();
      return;
    }
    while (link.socket && !link.connecting && !link.out.empty()) {
      GError *error = nullptr;
      const gssize sent = g_socket_send(link.socket, link.out.data(), link.out.size(), nullptr, &error);
      if (sent < 0) {
        const bool later = g_error_matches(error, G_IO_ERROR, G_IO_ERROR_WOULD_BLOCK);
        g_error_free(error);
        if (!later)
          Drop(link);
        return;
      }
      link.out.erase(0, sent);
    }
  }

  // False when the connection ended
  bool Session::Read(Link &link) {
    char buffer[4096];
    bool open = true;
    if (link.pipe) {
      const size_t before = link.in.size();
      open = link.pipe->Receive(link.in);
      if (link.in.size() != before)
        link.heard = g_get_monotonic_time();
      if (link.in.size() > MaxLine && link.in.find('\n') == string::npos)
        return false;
    }
    while (link.socket) {
      GError *error = nullptr;
      const gssize size = g_socket_receive(link.socket, buffer, sizeof buffer, nullptr, &error);
      if (size < 0) {
        open = g_error_matches(error, G_IO_ERROR, G_IO_ERROR_WOULD_BLOCK);
        g_error_free(error);
        break;
      }
      // Ended, though what came before is still to be read: a bye
      if (size == 0) {
        open = false;
        break;
      }
      link.in.append(buffer, size);
      link.heard = g_get_monotonic_time();
      if (link.in.size() > MaxLine && link.in.find('\n') == string::npos)
        return false;
    }

    size_t end;
    while (link.Up() && (end = link.in.find('\n')) != string::npos) {
      const string line = link.in.substr(0, end);
      link.in.erase(0, end + 1);
      if (!Handle(link, line))
        return false;
    }
    return open;
  }

  void Session::Hello(Link &link) { Hello(link, false); }

  void Session::Hello(Link &link, bool visit) {
    Discovery &local = Local();
    Fields fields = { { "id", local.Id().empty() ? DeviceId() : local.Id() },
                      { "name", local.Name().empty() ? DeviceName() : local.Name() } };
    if (!profile.empty())
      fields["profile"] = profile;
    if (visit)
      fields["visit"] = "1";
    Send(link, Line("hello", fields));
    if (resting && !visit)
      Send(link, Line("break", { { "on", "1" } }));
  }

  void Session::VisitWith(const Peer &peer, const string &verb, const Fields &fields) {
    VisitWithAll(peer, Says(1, make_pair(verb, fields)));
  }

  void Session::VisitWithAll(const Peer &peer, const Says &says) {
    Outgoing out;
    out.id = peer.id;
    out.started = g_get_monotonic_time();
    visited[peer.id] = Visiting;
    GError *error = nullptr;
    out.link.socket = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_TCP, &error);
    GSocketAddress *address = out.link.socket && peer.port > 0 ?
      g_inet_socket_address_new_from_string(peer.address.c_str(), peer.port) : nullptr;
    if (!address) {
      if (error)
        g_error_free(error);
      Drop(out.link);
      visited[peer.id] = Failed;
      return;
    }
    g_socket_set_blocking(out.link.socket, FALSE);
    Promptly(out.link.socket);
    const bool now = g_socket_connect(out.link.socket, address, nullptr, &error);
    g_object_unref(address);
    out.link.connecting = !now;
    if (!now && !g_error_matches(error, G_IO_ERROR, G_IO_ERROR_PENDING)) {
      g_error_free(error);
      Drop(out.link);
      visited[peer.id] = Failed;
      return;
    }
    if (error)
      g_error_free(error);
    Hello(out.link, true);
    for (const auto &say : says)
      Send(out.link, Line(say.first, say.second));
    Send(out.link, Line("bye", {}));
    visiting.push_back(out);
  }

  // Connected, they send what they bring, and go. Slowly, they fail.
  void Session::UpdateVisits() {
    const static int64_t Longest = 60 * G_USEC_PER_SEC;
    const int64_t now = g_get_monotonic_time();
    for (size_t i = 0; i < visiting.size();) {
      Outgoing &out = visiting[i];
      Link &link = out.link;
      if (link.socket && link.connecting && g_socket_condition_check(link.socket, G_IO_OUT)) {
        GError *error = nullptr;
        if (g_socket_check_connect_result(link.socket, &error))
          link.connecting = false;
        else {
          g_error_free(error);
          Drop(link);
        }
      }
      if (link.socket && !link.connecting)
        Flush(link);
      if (link.socket && !link.connecting && link.out.empty()) {
        Retire(link);
        visited[out.id] = Delivered;
      } else if (!link.socket || now - out.started > Longest) {
        Drop(link);
        visited[out.id] = Failed;
      } else {
        ++i;
        continue;
      }
      visiting.erase(visiting.begin() + i);
    }
  }

  // False to end the connection
  bool Session::Handle(Link &link, const string &line) {
    string verb;
    map<string, string> fields;
    if (!ParseLine(line, verb, fields))
      return true;
    // Anything after it: back again
    link.aside = verb == "aside";
    if (link.aside)
      return true;
    if (verb == "break") {
      link.resting = Field(fields, "on") == "1";
      return true;
    }

    if (verb == "hello") {
      const bool first = link.id.empty();
      link.id = Field(fields, "id");
      link.name = Field(fields, "name");
      link.profile = Field(fields, "profile");
      link.visit = Field(fields, "visit") == "1";
      if (link.id.empty())
        return false;
      // Joined by its address, this is where it's learned who it is
      if (&link == &host && target.id.empty()) {
        target.id = link.id;
        target.name = link.name;
      }
      if (!first || &link == &host || link.visit)
        return true;
      // One session at a time: joined to another, it can't host
      if (joined) {
        Send(link, Line("busy", {}));
        link.ended = true;
        return false;
      }
      inbox.push_back({ link.id, "joined", {} });
      return true;
    }
    if (verb == "bye") {
      link.ended = true;
      return false;
    }

    // The host answers pings with its time
    if (verb == "ping") {
      Send(link, Line("pong", { { "t", Field(fields, "t") },
                                { "h", to_string(g_get_monotonic_time()) } }));
      return true;
    }

    // Its time was taken halfway through, as far as we can tell
    if (verb == "pong" && &link == &host) {
      const int64_t now = g_get_monotonic_time(), sent = Number(fields, "t");
      if (sent <= 0 || sent > now)
        return true;
      const int64_t round_trip = now - sent;
      samples.push_back({ round_trip, Number(fields, "h") - (sent + now) / 2 });
      if (samples.size() > KeptSamples)
        samples.erase(samples.begin());
      const Sample &best = *min_element(samples.begin(), samples.end(),
                                        [](const Sample &a, const Sample &b) { return a.round_trip < b.round_trip; });
      offset = best.offset;
      clock_known = true;
      return true;
    }

    // Hosting someone else, or not taking joins
    if (verb == "busy") {
      if (&link == &host)
        host_busy = true;
      link.ended = true;
      return false;
    }

    // For whoever knows the verb. Not before it said who it is.
    if (!link.id.empty()) {
      inbox.push_back({ link.id, verb, fields });
      if (inbox.size() > MaxInbox)
        inbox.pop_front();
    }
    return true;
  }

  bool Session::Take(Message &message) {
    if (inbox.empty())
      return false;
    message = inbox.front();
    inbox.pop_front();
    return true;
  }

  void Session::TellAll(const string &verb, const Fields &fields) {
    for (Link &member : members)
      if (!member.id.empty() && !member.visit)
        TellMember(member.id, verb, fields);
  }

  void Session::TellMember(const string &id, const string &verb, const Fields &fields) {
    for (Link &member : members)
      if (member.id == id && member.Up()) {
        Send(member, Line(verb, fields));
        Flush(member);
      }
  }

  void Session::TellHost(const string &verb, const Fields &fields) {
    if (!Connected())
      return;
    Send(host, Line(verb, fields));
    Flush(host);
  }

  void Session::Accept() {
    for (;;) {
      GError *error = nullptr;
      GSocket *socket = g_socket_accept(listener, nullptr, &error);
      if (!socket) {
        g_error_free(error);
        return;
      }
      g_socket_set_blocking(socket, FALSE);
      Promptly(socket);
      Link link;
      link.socket = socket;
      link.heard = g_get_monotonic_time();
      GSocketAddress *remote = g_socket_get_remote_address(socket, nullptr);
      if (remote && G_IS_INET_SOCKET_ADDRESS(remote)) {
        gchar *text = g_inet_address_to_string(g_inet_socket_address_get_address(G_INET_SOCKET_ADDRESS(remote)));
        link.address = text;
        g_free(text);
      }
      if (remote)
        g_object_unref(remote);

      // Joined to another, it can't host. That's known once it says why it
      // came: visits are always welcome.
      Hello(link);
      members.push_back(link);
    }
  }

  bool Session::Adopt(unique_ptr<Pipe> guest) {
    if (joined || !guest)
      return false;
    Link link;
    link.pipe = std::move(guest);
    link.address = "by invite";
    link.heard = g_get_monotonic_time();
    Hello(link);
    members.push_back(link);
    return true;
  }

  // A private or link-local IPv4 (the local network), not a VPN or the internet
  static bool IsPrivateLan(const string &address) {
    int a = 0, b = 0, c = 0, d = 0;
    if (sscanf(address.c_str(), "%d.%d.%d.%d", &a, &b, &c, &d) != 4)
      return false;  // not a plain IPv4 (e.g. "by invite"): not the local network
    return a == 10 || a == 127 || (a == 192 && b == 168) ||
           (a == 172 && b >= 16 && b <= 31) || (a == 169 && b == 254);
  }

  bool Session::Remote() const {
    if (!joined)
      return false;
    if (host.pipe)                         // Invite, over the internet
      return true;
    return !IsPrivateLan(target.address);  // a VPN or public address, not the LAN
  }

  bool Session::JoinPipe(unique_ptr<Pipe> way) {
    if (GetRole() == Hosting || !way)
      return false;
    Leave();
    joined = true;
    target.name = "the host";
    target.address = "by invite";
    host.pipe = std::move(way);
    host.address = target.address;
    host.heard = g_get_monotonic_time();
    pings = 0;
    Hello(host);
    return true;
  }

  bool Session::Join(const Peer &peer) {
    if (GetRole() == Hosting || peer.port <= 0 || peer.address.empty())
      return false;
    Leave();
    target = peer;
    joined = true;
    host.id = peer.id;
    host.name = peer.name;
    host.address = peer.address;
    Connect();
    return true;
  }

  void Session::Connect() {
    Drop(host);
    samples.clear();
    pings = 0;
    retry = g_get_monotonic_time() + RetryEvery;

    GError *error = nullptr;
    host.socket = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_TCP, &error);
    if (!host.socket) {
      Warn("can't join", error);
      return;
    }
    g_socket_set_blocking(host.socket, FALSE);
    Promptly(host.socket);
    GSocketAddress *address = g_inet_socket_address_new_from_string(target.address.c_str(), target.port);
    const bool now = address && g_socket_connect(host.socket, address, nullptr, &error);
    if (address)
      g_object_unref(address);
    if (now)
      host.connecting = false;
    else if (error && g_error_matches(error, G_IO_ERROR, G_IO_ERROR_PENDING)) {
      host.connecting = true;
      g_error_free(error);
    } else {
      if (error)
        g_error_free(error);
      Drop(host);
      return;
    }
    host.heard = g_get_monotonic_time();
    host.id.clear();   // known again from its hello
    host.ended = false;
    Hello(host);
  }

  bool Session::Update() {
    bool changed = false;
    const int64_t now = g_get_monotonic_time();
    // This app was stopped (in the background, say), so it wasn't
    // listening: the others' silence only counts from now
    if (updated && now - updated > Heed) {
      host.heard = now;
      for (Link &link : members)
        link.heard = now;
    }
    updated = now;
    Drain(false);
    UpdateVisits();

    if (listener) {
      const size_t before = members.size();
      Accept();
      changed |= members.size() != before;
    }

    // Hosting
    for (size_t i = 0; i < members.size();) {
      Link &link = members[i];
      const string known = link.id;
      const bool invited = link.pipe != nullptr;
      bool alive = Read(link) && link.Up();
      Flush(link);
      alive = alive && link.Up() && now - link.heard < Limit(link, !invited);
      if (!link.id.empty() && known.empty() && !link.visit) {
        // Back in time: its place is its own again
        away.erase(link.id);
        left_at.erase(link.id);
        // Joined twice (it came back before the old connection was
        // known to be gone): the new one counts
        for (size_t j = 0; j < members.size(); ++j)
          if (j != i && members[j].id == link.id && !members[j].visit) {
            Drop(members[j]);
            members[j].id.clear();
          }
        changed = true;
      }
      if (alive) {
        ++i;
        continue;
      }
      // Gone without a bye: kept for a while, in case it comes back
      if (!link.id.empty() && !link.ended && !link.visit && !invited) {
        away[link.id] = { link.id, link.name, link.address, true, link.profile };
        left_at[link.id] = now;
      } else if (invited && !link.id.empty() && !link.ended)
        Notice("The connection to " + link.name + " was lost. A new invite joins again.");
      changed |= !link.id.empty() && !link.visit;
      Drop(link);
      members.erase(members.begin() + i);
    }
    for (auto i = left_at.begin(); i != left_at.end();) {
      if (now - i->second > Patience) {
        away.erase(i->first);
        i = left_at.erase(i);
        changed = true;
      } else
        ++i;
    }

    // Joined
    if (!joined)
      return changed;

    if (host.socket && host.connecting) {
      if (g_socket_condition_check(host.socket, G_IO_OUT)) {
        GError *error = nullptr;
        if (g_socket_check_connect_result(host.socket, &error)) {
          host.connecting = false;
        } else {
          g_error_free(error);
          Drop(host);
        }
      } else if (now - host.heard > Quiet)
        Drop(host);
    }

    if (host.Up() && !host.connecting) {
      const bool had_id = !host.id.empty(), was_synced = Synced();
      bool alive = Read(host);
      if (alive && host.Up() && now - pinged >= (pings < FastPings ? FastEvery : SlowEvery)) {
        Send(host, Line("ping", { { "t", to_string(now) } }));
        pinged = now;
        ++pings;
      }
      Flush(host);
      alive = alive && host.Up() && now - host.heard < Limit(host, target.port > 0);
      changed |= had_id != !host.id.empty() || was_synced != Synced();
      if (!alive && host.ended) {
        // A bye, or a busy host: that's the end of it
        const bool busy = host_busy;
        const string name = target.name;
        Leave();
        if (busy)
          Notice((name.empty() ? "That device" : name) + " is already in a session with another host.");
        return true;
      }
      if (!alive) {
        Drop(host);
        changed = true;
      } else if (dropped) {
        dropped = 0;
        changed = true;
      }
    }

    if (!host.Up()) {
      // By invite: there's no way back to it
      if (target.port <= 0) {
        Leave();
        Notice("The connection to the host was lost. A new invite joins again.");
        return true;
      }
      if (!dropped) {
        dropped = now;
        changed = true;
      }
      if (now - dropped > Patience) {
        const string name = target.name;
        Leave();
        Notice("The connection to " + name + " was lost.");
        return true;
      }
      if (now >= retry) {
        // Started again, the host listens on another port, or got another
        // address: as it announces now
        for (const Peer &peer : Local().Peers())
          if (peer.id == target.id && peer.port > 0) {
            target.address = peer.address;
            target.port = peer.port;
          }
        Connect();
      }
    }
    return changed;
  }
}
