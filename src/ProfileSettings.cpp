// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "ProfileSettings.h"
#include "Appearance.h"
#include "CompatibleSystem.h"
#include "Progress.h"
#include "StringUtil.h"
#include "VolumeSlider.h"

#include <glib.h>

using namespace std;

namespace ProfileSettings {

  static string BaseDir() {
    return string(g_get_user_config_dir()) + "/linthesia";
  }

  static string Dir() {
    const long long id = Progress::Current().id;
    return id > 0 ? STRING(BaseDir() << "/profiles/" << id) : BaseDir();
  }

  string ReadPath(const string &filename) {
    const string own = Dir() + "/" + filename;
    if (g_file_test(own.c_str(), G_FILE_TEST_EXISTS))
      return own;

    return BaseDir() + "/" + filename;
  }

  string WritePath(const string &filename) {
    const string dir = Dir();
    g_mkdir_with_parents(dir.c_str(), 0700);
    return dir + "/" + filename;
  }

  void Apply() {
    Appearance::LoadScale();
    Appearance::Reload();
    Compatible::RequestLayout();
  }

  bool CreateWithDefaults(const string &name) {
    if (!Progress::Create(name))
      return false;

    Appearance::Reset();
    Appearance::Save();
    VolumeSlider::Save(1.0);
    Compatible::RequestLayout();
    return true;
  }

  bool SaveAs(const string &name) {
    const double volume = VolumeSlider::Load();
    if (!Progress::Create(name))
      return false;

    Appearance::Save();
    VolumeSlider::Save(volume);
    return true;
  }
};
