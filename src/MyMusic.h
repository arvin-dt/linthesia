// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __MY_MUSIC_H
#define __MY_MUSIC_H

#include <memory>
#include <string>
#include <vector>

// The user's own songs: a folder listed in the
// library along with the songs of the game
namespace MyMusic {

  // Creates the folder if needed. Empty if it can't be used.
  std::string Path();

  // Where it is, without creating it
  std::string Where();

  bool IsMidiName(const std::string &filename);
  // Written music, which MuseScore can make a song of
  bool IsScoreName(const std::string &filename);
  // Photos or scans of sheet music, which homr can read
  bool IsPhotoName(const std::string &filename);

  // Kept beside a song of that name, and renamed and deleted with it: its
  // scores, and the photos it was read from (name.png, or name-1.png and on)
  bool BelongsTo(const std::string &filename, const std::string &song_name);
  // Recordings, which linthesia-audio can read
  bool IsAudioName(const std::string &filename);
  bool IsDirectory(const std::string &path);

  struct Score {
    std::string source, folder;
    bool photo = false, audio = false;
    bool cover = false;  // of a recording with any instruments, for the piano
    bool easy = false;   // also a simpler version of what's made of a recording (see Versions)
    std::string follow;  // a song that's made as it's played in the recording, instead

    // Of photos: those of the other pages, and what it's called then
    std::vector<std::string> pages;
    std::string name;

    // Its entry in the uploads
    std::string upload;

    // Of a recording, that may wait for long: its file stays open, so it can be
    // read even if it's moved or deleted meanwhile
    std::shared_ptr<int> open;
    std::string Readable() const;
  };

  struct Result {
    int added = 0;
    int already_there = 0;
    int failed = 0;       // not MIDI, or couldn't be copied
    int need_musescore = 0;  // scores, without it
    int need_homr = 0;       // photos, without it
    int unreadable = 0;      // photos
    int need_audio = 0;      // recordings, without linthesia-audio
    int unheard = 0;         // recordings that couldn't be read
    int cancelled = 0;
    bool limited = false; // the folder was too big
    bool audio_left = false;  // recordings in a folder

    // What to check in songs made from photos or recordings
    std::vector<std::string> checks;

    // What was added, or was there before
    std::vector<std::string> songs;

    // Songs of My Music that were dropped again, to make something else of them
    std::vector<std::string> again;

    // Left to be converted (see ScoreImport), into their folders
    std::vector<Score> scores;

    // All but the scores
    void Join(const Result &other);

    std::string Message() const;
  };

  // Copies a file, or the MIDI files inside of a folder, into destination.
  // Scores are only listed in the result. Recordings only count by themselves, as
  // a folder may have hundreds and each takes minutes.
  // Never replaces anything, and doesn't follow links to folders.
  void Import(const std::string &source, const std::string &destination, Result &result);

  // Adds a song by that name, with a number if there's another one
  // Where it is then, or was before. Empty if it can't be added.
  std::string Add(const std::string &midi, const std::string &name, const std::string &folder, Result &result);

  // Regular files that look like it, and aren't too big
  bool ReadMidi(const std::string &path, std::string &data);
  bool ReadScore(const std::string &path, std::string &data);
  bool ReadPhoto(const std::string &path, std::string &data);
  // Only looks how it begins
  bool IsAudio(const std::string &path);

  // A copy of the recording songs were made of is kept beside them, by their
  // name without what's added to it: "Song.mp3" of "Song (piano cover).mid".
  // Nothing is copied of one that's in My Music already.
  void KeepRecording(const Score &recording, const std::string &song);
  std::string RecordingName(const std::string &song_name);

  // The recording of a song, empty if there's none. Whole paths.
  std::string RecordingPath(const std::string &song);
  // Ready to be read again. False if there's none.
  bool RecordingOf(const std::string &song, Score &recording);

  // Photos called "name-1", "name-2" and so on are the pages of one song
  void JoinPages(std::vector<Score> &scores);

  // Whether a song or folder is one of the user's, that can have another name
  bool CanRename(const std::string &path);

  // Without the extension
  std::string NameOf(const std::string &path);

  // The scores of a song get the name too. Says why if it can't be done.
  std::string Rename(const std::string &path, const std::string &name, std::string &new_path);

  // Files dropped on the window, waiting to be imported
  void QueueDrop(const std::string &path);
  bool HasDrops();
  std::vector<std::string> TakeDrops();
};

#endif // __MY_MUSIC_H
