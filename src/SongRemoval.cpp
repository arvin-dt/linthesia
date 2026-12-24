// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "SongRemoval.h"
#include "HandEdit.h"
#include "SongTrim.h"
#include "SongInstrument.h"
#include "MyMusic.h"
#include "Notation.h"
#include "ProfileSettings.h"
#include "Progress.h"
#include "SheetMusic.h"
#include "SheetTracks.h"
#include "TrackStore.h"
#include "Uploads.h"

#include <algorithm>
#include <map>
#include <set>

#include <dirent.h>
#include <gio/gio.h>
#include <sys/stat.h>

using namespace std;

namespace SongRemoval {

  const static int MaxDepth = 12;

  static bool IsThere(const string &path) {
    struct stat st;
    return lstat(path.c_str(), &st) == 0;
  }

  static bool IsLink(const string &path) {
    struct stat st;
    return lstat(path.c_str(), &st) == 0 && S_ISLNK(st.st_mode);
  }

  // Not through links, which may lead anywhere
  static void ListSongs(const string &folder, int depth, set<string> &songs) {
    DIR *dir = opendir(folder.c_str());
    if (!dir)
      return;
    while (struct dirent *ent = readdir(dir)) {
      const string name = ent->d_name, path = folder + "/" + name;
      if (name[0] == '.')
        continue;
      if (MyMusic::IsDirectory(path)) {
        if (depth < MaxDepth && !IsLink(path))
          ListSongs(path, depth + 1, songs);
      }
      else if (MyMusic::IsMidiName(name))
        songs.insert(path);
    }
    closedir(dir);
  }

  static string IdOf(const string &path) {
    try {
      return Progress::SongId(Midi::ReadFromFile(path).Notes());
    }
    catch (...) {
      return "";
    }
  }

  // As it would be made now, with either choice of tracks, and as it was before that
  static void ListSheets(const string &song, set<string> &files) {
    try {
      Midi midi = Midi::ReadFromFile(song);
      for (int split = 0; split < 2; ++split) {
        if (split)
          TrackStore::LoadSplit(midi);
        const vector<Track::Properties> tracks = TrackStore::Load(midi, true);
        for (const vector<bool> &wanted : { SheetTracks::Choose(midi, tracks, false), SheetTracks::Choose(midi, tracks, true),
                                            vector<bool>() }) {
          const string file = SheetMusic::FileOf(Notation::FromMidi(midi, MyMusic::NameOf(song), wanted));
          if (!file.empty())
            files.insert(file);
        }
      }
    }
    catch (...) {
      // It has none
    }
  }

  static bool IsInside(const string &path, const string &folder) {
    return path.compare(0, folder.size() + 1, folder + "/") == 0;
  }

  Plan Find(const vector<string> &paths, const string &library) {
    Plan plan;
    const string music = MyMusic::Path();
    set<string> removed, files;
    for (const string &path : paths) {
      if (!MyMusic::CanRename(path) || !IsThere(path) || IsInside(path, music + "/Sheet Music"))
        continue;
      const bool folder = MyMusic::IsDirectory(path) && !IsLink(path);
      if (!folder && !MyMusic::IsMidiName(path))
        continue;

      files.insert(path);
      if (folder) {
        ListSongs(path, 0, removed);
        continue;
      }
      removed.insert(path);

      // The scores and photos that belong to it
      const string parent = path.substr(0, path.find_last_of('/')), name = MyMusic::NameOf(path);
      if (DIR *dir = opendir(parent.c_str())) {
        while (struct dirent *ent = readdir(dir)) {
          const string file = ent->d_name;
          if (MyMusic::BelongsTo(file, name) && !MyMusic::IsDirectory(parent + "/" + file))
            files.insert(parent + "/" + file);
        }
        closedir(dir);
      }
    }
    if (files.empty())
      return plan;

    map<string, vector<string> > ids;
    for (const string &song : removed) {
      const string id = IdOf(song);
      if (!id.empty())
        ids[id].push_back(song);
    }

    // What is known of a song is found by its notes, so others may have the same
    set<string> all;
    ListSongs(music, 0, all);
    if (!library.empty())
      ListSongs(library, 0, all);
    set<string> shared;
    for (const string &other : all)
      if (!removed.count(other)) {
        const string id = IdOf(other);
        if (ids.count(id)) {
          shared.insert(id);
          plan.copies.push_back(other);
        }
      }

    for (const auto &i : ids)
      if (!shared.count(i.first)) {
        plan.ids.push_back(i.first);
        Progress::History(i.first, plan.attempts, plan.practice_us);
        for (const string &song : i.second)
          ListSheets(song, files);
      }

    // As it was before its hands were changed, or it was trimmed
    for (const string &song : removed) {
      if (HandEdit::HasBackup(song))
        files.insert(HandEdit::Backup(song));
      if (SongTrim::HasBackup(song))
        files.insert(SongTrim::Backup(song));
      if (g_file_test(SongInstrument::Backup(song).c_str(), G_FILE_TEST_IS_REGULAR))
        files.insert(SongInstrument::Backup(song));
    }

    // The recording songs were made of, once no song of it is left
    for (const string &song : removed) {
      const string recording = MyMusic::RecordingPath(song);
      if (recording.empty() || files.count(recording))
        continue;
      const string parent = song.substr(0, song.find_last_of('/'));
      bool used = false;
      if (DIR *dir = opendir(parent.c_str())) {
        while (struct dirent *ent = readdir(dir)) {
          const string other = parent + "/" + ent->d_name;
          if (MyMusic::IsMidiName(ent->d_name) && !removed.count(other) && MyMusic::RecordingPath(other) == recording)
            used = true;
        }
        closedir(dir);
      }
      if (!used)
        files.insert(recording);
    }

    // The songs first, as nothing is done if that fails
    for (const string &f : files)
      if (MyMusic::IsDirectory(f) || MyMusic::IsMidiName(f))
        plan.files.push_back(f);
    for (const string &f : files)
      if (!MyMusic::IsDirectory(f) && !MyMusic::IsMidiName(f))
        plan.files.push_back(f);
    plan.songs.assign(removed.begin(), removed.end());
    return plan;
  }

  static bool Trash(const string &path) {
    GFile *file = g_file_new_for_path(path.c_str());
    const bool ok = g_file_trash(file, 0, 0);
    g_object_unref(file);
    return ok;
  }

  string Apply(const Plan &plan) {
    string left;
    for (const string &f : plan.files) {
      if (!IsThere(f) || Trash(f))
        continue;
      const string name = f.substr(f.find_last_of('/') + 1);
      if (MyMusic::IsDirectory(f) || MyMusic::IsMidiName(f))
        return name + " couldn't be moved to the trash, so what is known of it stays.";
      left += (left.empty() ? "" : ", ") + name;
    }

    bool forgotten = true;
    for (const string &id : plan.ids) {
      forgotten = Progress::Forget(id) && forgotten;
      forgotten = ProfileSettings::ForgetSong(id) && forgotten;
    }
    Uploads::Removed(plan.files);

    if (!left.empty())
      return "Couldn't be moved to the trash: " + left;
    return forgotten ? "" : "Some of its practice couldn't be forgotten.";
  }
};
