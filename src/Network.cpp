// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Network.h"
#include "UserSettings.h"
#include "Session.h"

#include <algorithm>
#include <cstring>
#include <iostream>
#include <sstream>

#include <gio/gio.h>

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#ifdef __ANDROID__
#include <jni.h>
#include <sys/system_properties.h>
#include <SDL_system.h>
#endif

using namespace std;

namespace Net {

  static const char *Magic = "LINTHESIA 1";

  // Announced this often; dropped when not heard for three of them
  static const int64_t Every = 2 * G_USEC_PER_SEC;
  static const int64_t Gone = 3 * Every;

  // Bigger than any announcement
  static const size_t MaxPacket = 1024;

  static const char *Platform() {
#if defined(__ANDROID__)
    return "android";
#elif defined(__APPLE__)
#if TARGET_OS_IPHONE
    return "ios";
#else
    return "macos";
#endif
#elif defined(_WIN32)
    return "windows";
#else
    return "linux";
#endif
  }

  string DeviceId() {
    string id = UserSetting::Get(DEVICE_ID_KEY, "");
    if (id.size() != 16) {
      char made[17];
      g_snprintf(made, sizeof made, "%08x%08x", g_random_int(), g_random_int());
      id = made;
      UserSetting::Set(DEVICE_ID_KEY, id);
    }
    return id;
  }

  bool ParseAddress(const string &text, Peer &peer) {
    const size_t from = text.find_first_not_of(' '), to = text.find_last_not_of(' ');
    if (from == string::npos)
      return false;
    string address = text.substr(from, to - from + 1);
    int port = JoinPort;
    const size_t colon = address.find(':');
    if (colon != string::npos) {
      const string number = address.substr(colon + 1);
      if (number.empty() || number.size() > 5 || number.find_first_not_of("0123456789") != string::npos)
        return false;
      port = atoi(number.c_str());
      address.erase(colon);
    }
    // All four numbers: GIO would take less on some systems
    if (port <= 0 || port > 65535 || count(address.begin(), address.end(), '.') != 3)
      return false;
    GInetAddress *parsed = g_inet_address_new_from_string(address.c_str());
    if (!parsed)
      return false;
    const bool four = g_inet_address_get_family(parsed) == G_SOCKET_FAMILY_IPV4;
    g_object_unref(parsed);
    if (!four)
      return false;
    peer = Peer();
    peer.name = peer.address = address;
    peer.port = port;
    return true;
  }

  Discovery &Local() {
    static Discovery local;
    return local;
  }

  bool Enabled() {
    return UserSetting::Get(NETWORK_KEY, "off") == "on";
  }

  void SetEnabled(bool on) {
    UserSetting::Set(NETWORK_KEY, on ? "on" : "off");
    if (on)
      StartLocal();
    else {
      LocalSession().Close();
      Local().Stop();
    }
  }

  void StartLocal() {
    if (Local().Running())
      return;
    // Its port is announced, for the others to join
    if (!LocalSession().Listen(JoinPort))
      LocalSession().Listen();
    Local().Start(LocalSession().Port());
  }

#ifdef __ANDROID__
  static string GivenName() {
    JNIEnv *env = static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv());
    jobject activity = env ? static_cast<jobject>(SDL_AndroidGetActivity()) : 0;
    if (!activity)
      return "";
    string name;
    jclass c = env->GetObjectClass(activity);
    jmethodID get = env->GetStaticMethodID(c, "deviceName", "()Ljava/lang/String;");
    jstring given = get ? static_cast<jstring>(env->CallStaticObjectMethod(c, get)) : 0;
    if (env->ExceptionCheck()) {
      env->ExceptionDescribe();
      env->ExceptionClear();
    } else if (given) {
      const char *text = env->GetStringUTFChars(given, 0);
      if (text)
        name = text;
      env->ReleaseStringUTFChars(given, text);
      env->DeleteLocalRef(given);
    }
    env->DeleteLocalRef(c);
    env->DeleteLocalRef(activity);
    return name;
  }
#endif

  string DeviceName() {
#ifdef __ANDROID__
    // As it's named in Android's settings, or else "Amazon KFSNWI"
    const string given = GivenName();
    if (!given.empty())
      return given;
    char maker[PROP_VALUE_MAX] = "", model[PROP_VALUE_MAX] = "";
    __system_property_get("ro.product.manufacturer", maker);
    __system_property_get("ro.product.model", model);
    string name = model;
    if (*maker && name.compare(0, strlen(maker), maker) != 0) {
      string m = maker;
      m[0] = g_ascii_toupper(m[0]);
      name = m + " " + name;
    }
    return name.empty() ? "Android" : name;
#else
    return g_get_host_name();
#endif
  }

  // Names and values can't hold a line break: the packet is lines
  static string OneLine(string s) {
    replace(s.begin(), s.end(), '\n', ' ');
    replace(s.begin(), s.end(), '\r', ' ');
    return s.substr(0, 200);
  }

  string Encode(const Peer &peer, bool bye) {
    ostringstream out;
    out << Magic << "\n"
        << "id=" << OneLine(peer.id) << "\n"
        << "name=" << OneLine(peer.name) << "\n"
        << "platform=" << OneLine(peer.platform) << "\n"
        << "port=" << peer.port << "\n";
    if (bye)
      out << "bye=1\n";
    return out.str();
  }

  bool Decode(const string &text, Peer &peer, bool &bye) {
    istringstream in(text);
    string line;
    if (!getline(in, line) || line != Magic)
      return false;
    bye = false;
    while (getline(in, line)) {
      const size_t equal = line.find('=');
      if (equal == string::npos)
        continue;
      const string key = line.substr(0, equal), value = line.substr(equal + 1);
      if (key == "id")
        peer.id = value;
      else if (key == "name")
        peer.name = value;
      else if (key == "platform")
        peer.platform = value;
      else if (key == "port")
        peer.port = atoi(value.c_str());
      else if (key == "bye")
        bye = value == "1";
    }
    return !peer.id.empty() && peer.port >= 0 && peer.port < 65536;
  }

#ifdef __ANDROID__
  // Many Android devices drop broadcasts from the Wi-Fi unless an app
  // holds a multicast lock (LinthesiaActivity.netLock)
  static void Lock(bool on) {
    JNIEnv *env = static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv());
    jobject activity = env ? static_cast<jobject>(SDL_AndroidGetActivity()) : 0;
    if (!activity)
      return;
    jclass c = env->GetObjectClass(activity);
    jmethodID lock = env->GetStaticMethodID(c, "netLock", "(Z)V");
    if (lock)
      env->CallStaticVoidMethod(c, lock, static_cast<jboolean>(on));
    if (env->ExceptionCheck()) {
      env->ExceptionDescribe();
      env->ExceptionClear();
    }
    env->DeleteLocalRef(c);
    env->DeleteLocalRef(activity);
  }
#else
  static void Lock(bool) {}
#endif

  bool Discovery::Start(int connections) {
    Stop();
    GError *error = nullptr;
    socket = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_DATAGRAM,
                          G_SOCKET_PROTOCOL_UDP, &error);
    if (!socket) {
      cout << "WARNING :: no network: " << error->message << endl;
      g_error_free(error);
      return false;
    }
    g_socket_set_blocking(socket, FALSE);
    g_socket_set_broadcast(socket, TRUE);

    // Reused, so that two of them on one computer both hear the others
    GInetAddress *any = g_inet_address_new_any(G_SOCKET_FAMILY_IPV4);
    GSocketAddress *here = g_inet_socket_address_new(any, listen_port);
    const bool bound = g_socket_bind(socket, here, TRUE, &error);
    g_object_unref(here);
    g_object_unref(any);
    if (!bound) {
      cout << "WARNING :: can't listen on the network: " << error->message << endl;
      g_error_free(error);
      g_object_unref(socket);
      socket = nullptr;
      return false;
    }

    if (targets.empty())
      to.push_back(g_inet_socket_address_new_from_string("255.255.255.255", DiscoveryPort));
    for (const string &target : targets) {
      const size_t colon = target.rfind(':');
      GSocketAddress *address = colon == string::npos ? nullptr :
        g_inet_socket_address_new_from_string(target.substr(0, colon).c_str(),
                                              atoi(target.c_str() + colon + 1));
      if (address)
        to.push_back(address);
    }

    // Kept if already set: tests run two in one process
    if (id.empty())
      id = DeviceId();
    if (name.empty())
      name = DeviceName();
    platform = Platform();
    port = connections;
    Lock(true);
    Announce();
    return true;
  }

  void Discovery::Stop() {
    if (!socket)
      return;
    Announce(true);
    for (GSocketAddress *address : to)
      g_object_unref(address);
    to.clear();
    g_socket_close(socket, nullptr);
    g_object_unref(socket);
    socket = nullptr;
    peers.clear();
    Lock(false);
  }

  void Discovery::Announce(bool bye) {
    Peer self;
    self.id = id;
    self.name = name;
    self.platform = platform;
    self.port = port;
    const string packet = Encode(self, bye);
    for (GSocketAddress *address : to) {
      GError *error = nullptr;
      // Without a network it fails each time: said once, in Read
      if (g_socket_send_to(socket, address, packet.data(), packet.size(), nullptr, &error) < 0)
        g_error_free(error);
    }
    announced = g_get_monotonic_time();
  }

  bool Discovery::Read() {
    bool changed = false;
    char buffer[MaxPacket];
    for (;;) {
      GSocketAddress *from = nullptr;
      GError *error = nullptr;
      const gssize size = g_socket_receive_from(socket, &from, buffer, sizeof buffer,
                                                nullptr, &error);
      if (size < 0) {
        g_error_free(error);
        break;
      }

      Peer peer;
      bool bye = false;
      if (from && G_IS_INET_SOCKET_ADDRESS(from) &&
          Decode(string(buffer, size), peer, bye) && peer.id != id) {
        GInetAddress *address = g_inet_socket_address_get_address(G_INET_SOCKET_ADDRESS(from));
        gchar *text = g_inet_address_to_string(address);
        peer.address = text;
        g_free(text);
        peer.heard = g_get_monotonic_time();

        auto known = find_if(peers.begin(), peers.end(),
                             [&](const Peer &p) { return p.id == peer.id; });
        if (bye) {
          if (known != peers.end()) {
            peers.erase(known);
            changed = true;
          }
        } else if (known == peers.end()) {
          peers.push_back(peer);
          changed = true;
        } else {
          changed |= known->name != peer.name || known->address != peer.address ||
                     known->port != peer.port || known->platform != peer.platform;
          *known = peer;
        }
      }
      if (from)
        g_object_unref(from);
    }
    return changed;
  }

  bool Discovery::Expire() {
    const int64_t now = g_get_monotonic_time();
    const size_t before = peers.size();
    peers.erase(remove_if(peers.begin(), peers.end(),
                          [&](const Peer &p) { return now - p.heard > Gone; }),
                peers.end());
    return peers.size() != before;
  }

  bool Discovery::Update() {
    if (!socket)
      return false;
    bool changed = Read();
    if (g_get_monotonic_time() - announced >= Every)
      Announce();
    changed |= Expire();
    return changed;
  }
}
