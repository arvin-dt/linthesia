// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "UserSettings.h"
#include "DataPaths.h"
#include "StringUtil.h"
#include <glib.h>
#include <giomm/init.h>
#include <giomm/settings.h>

using namespace std;

namespace UserSetting {

  static bool g_initialized(false);
  Glib::RefPtr<Gio::Settings> settings;

  void Initialize() {
    if (g_initialized) 
      return;

    // Where make install put the schema, or the one that came with the
    // program. glib only looks in some places by itself: not on macOS, nor
    // in a prefix of one's own. It still looks in its own as well.
    const string schemas = DataPaths::Schemas();
    if (g_file_test((schemas + "/gschemas.compiled").c_str(), G_FILE_TEST_EXISTS))
      g_setenv("GSETTINGS_SCHEMA_DIR", schemas.c_str(), FALSE);
    // An AppImage brings its own glib, which shouldn't load the system's
    // dconf module: the settings go in a file of their own instead
    if (getenv("APPIMAGE"))
      g_setenv("GSETTINGS_BACKEND", "keyfile", FALSE);

    // Registers the wrapper types, which settings need
    Gio::init();
    settings = Gio::Settings::create(SCHEMA, SCHEMA_PATH);
    g_initialized = true;
  }

  string Get(const string &setting, const string &default_value) {
    if (!g_initialized) 
      return default_value;

    string value = settings->get_string(Glib::ustring(setting)).raw();

    if (value == "")
      return default_value;
    
    return value;
  }
    
  void Set(const string &setting, const string &value) {
    if (!g_initialized) 
      return;

    settings->set_string(setting.c_str(), value.c_str());
  }

}; // End namespace
