// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "SystemTheme.h"

#include <gio/gio.h>
#include <string>

#ifdef __ANDROID__
#include <SDL.h>
#include <jni.h>
#endif

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <SDL.h>
#endif

using namespace std;

namespace SystemTheme {

  // 0 is no preference, which is what GNOME calls its light style
  Scheme FromPortal(guint32 value) { return value == 1 ? Dark : Light; }

#ifdef __ANDROID__

  // The phone's dark theme, from LinthesiaActivity
  static Scheme Ask() {
    JNIEnv *env = static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv());
    jobject activity = env ? static_cast<jobject>(SDL_AndroidGetActivity()) : 0;
    if (!activity)
      return Unknown;
    jclass c = env->GetObjectClass(activity);
    jmethodID dark = env->GetStaticMethodID(c, "darkTheme", "()Z");
    Scheme answer = Unknown;
    if (dark)
      answer = env->CallStaticBooleanMethod(c, dark) ? Dark : Light;
    else
      env->ExceptionClear();
    env->DeleteLocalRef(c);
    env->DeleteLocalRef(activity);
    return answer;
  }

  static Scheme scheme = Unknown;
  static Uint32 asked = 0;

  // It may change while the game runs, but needn't be asked every frame
  void Poll() {
    if (asked && SDL_GetTicks() - asked < 500)
      return;
    asked = SDL_GetTicks();
    scheme = Ask();
  }

  Scheme Get() {
    if (!asked)
      Poll();
    return scheme;
  }

#elif defined(__APPLE__)

  static Scheme scheme = Unknown;
  static Uint32 asked = 0;

  // AppleInterfaceStyle is "Dark" in the dark appearance, and missing in the light one
  static Scheme Ask() {
    CFPreferencesAppSynchronize(kCFPreferencesAnyApplication);
    CFPropertyListRef style = CFPreferencesCopyValue(CFSTR("AppleInterfaceStyle"), kCFPreferencesAnyApplication,
                                                     kCFPreferencesCurrentUser, kCFPreferencesAnyHost);
    Scheme answer = Light;
    if (style) {
      if (CFGetTypeID(style) == CFStringGetTypeID() &&
          CFStringCompare(static_cast<CFStringRef>(style), CFSTR("Dark"), kCFCompareCaseInsensitive) == kCFCompareEqualTo)
        answer = Dark;
      CFRelease(style);
    }
    return answer;
  }

  // It may change while the game runs, but needn't be asked every frame
  void Poll() {
    if (asked && SDL_GetTicks() - asked < 500)
      return;
    asked = SDL_GetTicks();
    scheme = Ask();
  }

  Scheme Get() {
    if (!asked)
      Poll();
    return scheme;
  }

#else

  const static char *Bus = "org.freedesktop.portal.Desktop";
  const static char *Path = "/org/freedesktop/portal/desktop";
  const static char *Interface = "org.freedesktop.portal.Settings";
  const static char *Namespace = "org.freedesktop.appearance";
  const static char *Key = "color-scheme";

  const static int LongestWait = 500;  // milliseconds

  // Our own, so nothing else runs in the middle of a frame
  static GMainContext *context = nullptr;
  static Scheme scheme = Unknown;
  static bool answered = false;
  static bool changed = false;


  // Read wraps the value in one more variant than the signal does
  static bool Take(GVariant *value) {
    g_variant_ref(value);
    while (g_variant_is_of_type(value, G_VARIANT_TYPE_VARIANT)) {
      GVariant *inner = g_variant_get_variant(value);
      g_variant_unref(value);
      value = inner;
    }

    const bool ok = g_variant_is_of_type(value, G_VARIANT_TYPE_UINT32);
    if (ok)
      scheme = FromPortal(g_variant_get_uint32(value));
    g_variant_unref(value);
    return ok;
  }

  static void OnChanged(GDBusConnection *, const gchar *, const gchar *, const gchar *,
                        const gchar *, GVariant *parameters, gpointer) {
    if (!g_variant_is_of_type(parameters, G_VARIANT_TYPE("(ssv)")))
      return;

    const char *space = nullptr, *key = nullptr;
    GVariant *value = nullptr;
    g_variant_get(parameters, "(&s&sv)", &space, &key, &value);
    if (string(space) == Namespace && string(key) == Key)
      changed |= Take(value);
    g_variant_unref(value);
  }

  static void OnAnswer(GObject *source, GAsyncResult *result, gpointer) {
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, nullptr);
    if (reply) {
      GVariant *value = g_variant_get_child_value(reply, 0);

      // A change that came first is newer
      if (!changed)
        Take(value);
      g_variant_unref(value);
      g_variant_unref(reply);
    }
    answered = true;
  }

  static gboolean OnTimeout(gpointer out) {
    *static_cast<bool *>(out) = true;
    return G_SOURCE_REMOVE;
  }

  static void Listen() {
    context = g_main_context_new();
    g_main_context_push_thread_default(context);

    // The connection stays open until the end. Without one there's nothing to ask.
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
    if (bus) {
      // Losing the desktop's bus isn't a reason to quit
      g_dbus_connection_set_exit_on_close(bus, FALSE);
      g_dbus_connection_signal_subscribe(bus, Bus, Interface, "SettingChanged", Path, Namespace,
                                         G_DBUS_SIGNAL_FLAGS_NONE, OnChanged, nullptr, nullptr);
      g_dbus_connection_call(bus, Bus, Path, Interface, "Read", g_variant_new("(ss)", Namespace, Key),
                             G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE, -1, nullptr, OnAnswer, nullptr);

      // So the window doesn't start out in the wrong one
      bool late = false;
      GSource *timeout = g_timeout_source_new(LongestWait);
      g_source_set_callback(timeout, OnTimeout, &late, nullptr);
      g_source_attach(timeout, context);
      while (!answered && !late)
        g_main_context_iteration(context, TRUE);
      g_source_destroy(timeout);
      g_source_unref(timeout);
    }
    g_main_context_pop_thread_default(context);
  }

  void Poll() {
    if (!context)
      return;

    // What follows from a callback belongs here too
    g_main_context_push_thread_default(context);
    while (g_main_context_iteration(context, FALSE)) { }
    g_main_context_pop_thread_default(context);
  }

  Scheme Get() {
    if (!context)
      Listen();
    return scheme;
  }

#endif

}; // End namespace
