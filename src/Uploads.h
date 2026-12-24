// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __UPLOADS_H
#define __UPLOADS_H

#include <ctime>
#include <string>
#include <vector>

// What was added to My Music, how that went and what became of it.
// Kept in a file, for all profiles. Any thread can use it.
namespace Uploads {

  enum Status { Waiting, Working, Added, AlreadyThere, Check, Failed, Missing, Interrupted, Cancelled };

  // What it was made from. Only known of older entries by their name.
  enum Origin { Unknown, Midi, Score, Photo, Piano, Cover, Simpler, Matched, Fuller };

  struct Entry {
    std::string id, source, note;
    time_t when = 0;
    Status status = Waiting;
    Origin origin = Unknown;
    // In My Music, relative to it. Songs, or one folder.
    std::vector<std::string> songs;

    bool Active() const { return status == Waiting || status == Working; }
  };

  const char *Name(Status status);

  // Like "From audio: piano cover". Empty for songs, which were there as they are.
  std::string OriginText(const Entry &entry);

  // Returns its id
  std::string Add(const std::string &source, Status status, const std::string &note = "",
                  const std::vector<std::string> &paths = std::vector<std::string>(), Origin origin = Unknown);

  // Paths are whole ones
  void Update(const std::string &id, Status status, const std::string &note = "",
              const std::vector<std::string> &paths = std::vector<std::string>());

  // The newest first. Those of a game that ended are interrupted.
  std::vector<Entry> List();

  // Whether a song came of one, and the newest. Whole path.
  bool Of(const std::string &path, Entry &entry);

  // Changes whenever something does
  unsigned Version();

  // A song, or a folder and what is in it. Whole paths. What other entries listed
  // by the new name is forgotten, as that was gone already.
  void Renamed(const std::string &from, const std::string &to);

  // Whether a newer entry made a song of this one's since, by the same name, so
  // this one's is gone already. Its own song isn't for this one to delete.
  bool Replaced(const Entry &entry);

  // Songs or folders that are gone, whole paths. Entries without any other go with them.
  void Removed(const std::vector<std::string> &paths);

  // Forgets one, unless it's active. Its songs stay.
  void Remove(const std::string &id);

  // Forgets all but the active ones. The songs stay.
  void Clear();
};

#endif // __UPLOADS_H
