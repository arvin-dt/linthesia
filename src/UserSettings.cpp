// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "UserSettings.h"
#include <glib.h>
#include <glib/gstdio.h>

#ifndef __ANDROID__
#include <gio/gio.h>
#endif

using namespace std;

// In a file of their own, like the other settings of the game, rather than
// in GSettings: that needs a schema installed where glib looks, and
// there's no such place on a phone.
namespace UserSetting {

  static const char *Group = "settings";

  static bool g_initialized(false);
  static GKeyFile *settings = nullptr;

  static string Folder() {
    return string(g_get_user_config_dir()) + "/linthesia";
  }

  static string File() {
    return Folder() + "/settings.ini";
  }

  static void Save() {
    g_mkdir_with_parents(Folder().c_str(), 0700);
    g_key_file_save_to_file(settings, File().c_str(), nullptr);
  }

#ifndef __ANDROID__
  static const char *const Keys[] = {
    MIN_KEY_KEY, MAX_KEY_KEY, OUTPUT_DEVICE_KEY, INPUT_DEVICE_KEY, KEYBOARD_SIZE_KEY,
    SQLITE_DB_KEY, REFRESH_RATE_KEY, SONG_LIB_DIR_SETTINGS_KEY, SONG_LIB_PATH_KEY,
  };

  // Versions up to 0.8.0 kept them in GSettings. Brought over the first
  // time, if they can still be read: through the schema, while one is
  // left where glib looks, or else from the file an AppImage kept them in.
  static void Import() {
    GSettingsSchemaSource *source = g_settings_schema_source_get_default();
    GSettingsSchema *schema = source ? g_settings_schema_source_lookup(source, SCHEMA, TRUE) : nullptr;
    if (schema) {
      GSettings *old = g_settings_new_full(schema, nullptr, SCHEMA_PATH);
      for (const char *key : Keys) {
        if (!g_settings_schema_has_key(schema, key))
          continue;
        gchar *value = g_settings_get_string(old, key);
        if (value && *value)
          g_key_file_set_string(settings, Group, key, value);
        g_free(value);
      }
      g_object_unref(old);
      g_settings_schema_unref(schema);
      return;
    }

    // Values written as GVariant text, a string in quotes
    GKeyFile *keyfile = g_key_file_new();
    const string path = string(g_get_user_config_dir()) + "/glib-2.0/settings/keyfile";
    const string group = string(SCHEMA_PATH).substr(1, string(SCHEMA_PATH).size() - 2);
    if (g_key_file_load_from_file(keyfile, path.c_str(), G_KEY_FILE_NONE, nullptr)) {
      for (const char *key : Keys) {
        gchar *text = g_key_file_get_value(keyfile, group.c_str(), key, nullptr);
        GVariant *variant = text ? g_variant_parse(G_VARIANT_TYPE_STRING, text, nullptr, nullptr, nullptr) : nullptr;
        if (variant) {
          const char *value = g_variant_get_string(variant, nullptr);
          if (*value)
            g_key_file_set_string(settings, Group, key, value);
          g_variant_unref(variant);
        }
        g_free(text);
      }
    }
    g_key_file_free(keyfile);
  }
#endif

  void Initialize() {
    if (g_initialized)
      return;

    settings = g_key_file_new();
    if (!g_key_file_load_from_file(settings, File().c_str(), G_KEY_FILE_KEEP_COMMENTS, nullptr)) {
#ifndef __ANDROID__
      if (!g_file_test(File().c_str(), G_FILE_TEST_EXISTS))
        Import();
#endif
      // Even empty, so that it's only brought over once
      Save();
    }
    g_initialized = true;
  }

  string Get(const string &setting, const string &default_value) {
    if (!g_initialized)
      return default_value;

    gchar *value = g_key_file_get_string(settings, Group, setting.c_str(), nullptr);
    const string result = value ? value : "";
    g_free(value);

    if (result == "")
      return default_value;

    return result;
  }

  void Set(const string &setting, const string &value) {
    if (!g_initialized)
      return;

    if (value == Get(setting, "") && g_key_file_has_key(settings, Group, setting.c_str(), nullptr))
      return;

    g_key_file_set_string(settings, Group, setting.c_str(), value.c_str());
    Save();
  }

}; // End namespace
