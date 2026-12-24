// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "SectionStore.h"
#include "ProfileSettings.h"

#include <glib.h>

using namespace std;

namespace SectionStore {

  const static char *FileName = "sections.ini";

  Section Load(const string &song_id) {
    Section section;
    GKeyFile *file = g_key_file_new();

    if (ProfileSettings::ReadOwn(file, FileName) && g_key_file_has_group(file, song_id.c_str())) {
      GError *e1 = nullptr, *e2 = nullptr, *e3 = nullptr;
      const int first = g_key_file_get_integer(file, song_id.c_str(), "first", &e1);
      const int last = g_key_file_get_integer(file, song_id.c_str(), "last", &e2);
      const bool repeat = g_key_file_get_boolean(file, song_id.c_str(), "repeat", &e3);

      if (!e1 && !e2 && !e3 && first >= 0 && last >= first) {
        section.active = section.remember = true;
        section.first = first;
        section.last = last;
        section.repeat = repeat;

        // Not there if it was chosen by bars
        const int measures = g_key_file_get_integer(file, song_id.c_str(), "measures", nullptr);
        const gint64 start = g_key_file_get_int64(file, song_id.c_str(), "start", nullptr);
        const gint64 end = g_key_file_get_int64(file, song_id.c_str(), "end", nullptr);
        if (measures > 0 && start >= 0 && end > start) {
          section.measures = measures;
          section.start = start;
          section.end = end;
        }
      }
      g_clear_error(&e1);
      g_clear_error(&e2);
      g_clear_error(&e3);
    }

    g_key_file_free(file);
    return section;
  }

  bool Save(const string &song_id, const Section &section) {
    GKeyFile *file = g_key_file_new();
    bool ok = ProfileSettings::ReadOwn(file, FileName);
    if (ok) {
      g_key_file_set_integer(file, song_id.c_str(), "first", static_cast<int>(section.first));
      g_key_file_set_integer(file, song_id.c_str(), "last", static_cast<int>(section.last));
      g_key_file_set_boolean(file, song_id.c_str(), "repeat", section.repeat);
      if (section.measures > 0) {
        g_key_file_set_integer(file, song_id.c_str(), "measures", section.measures);
        g_key_file_set_int64(file, song_id.c_str(), "start", section.start);
        g_key_file_set_int64(file, song_id.c_str(), "end", section.end);
      }
      else
        for (const char *key : { "measures", "start", "end" })
          g_key_file_remove_key(file, song_id.c_str(), key, nullptr);
      ok = ProfileSettings::WriteOwn(file, FileName);
    }

    g_key_file_free(file);
    return ok;
  }

  bool Forget(const string &song_id) {
    GKeyFile *file = g_key_file_new();
    bool ok = ProfileSettings::ReadOwn(file, FileName);
    if (ok && g_key_file_has_group(file, song_id.c_str())) {
      g_key_file_remove_group(file, song_id.c_str(), nullptr);
      ok = ProfileSettings::WriteOwn(file, FileName);
    }

    g_key_file_free(file);
    return ok;
  }
};
