// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __LIBRARY_PANELS_H
#define __LIBRARY_PANELS_H

#include <string>
#include <vector>

#include "GameState.h"
#include "MenuLayout.h"
#include "MyMusic.h"

// Both cover the library while they're open

// Tells which programs are missing for what is added, and how to install them
class MissingPanel {
public:
  enum Answer { None, Continue, Cancel };

  // Whether there's something to tell, for what there is to add
  static bool IsNeeded(bool scores, bool photos, bool audio);
  static bool IsNeeded(const std::vector<MyMusic::Score> &scores);

  // For files that were dropped, or to choose some
  void Open(const MyMusic::Result &dropped);
  void Open();
  bool IsOpen() const { return m_open; }
  void Close() { m_open = false; }

  // Continues by itself once nothing is missing
  Answer Update(const MouseInfo &mouse, int width, int height);
  void Draw(Renderer &renderer, int width, int height) const;

  bool IsForDropped() const { return m_for_dropped; }
  // More can be dropped meanwhile
  MyMusic::Result dropped;

private:
  struct Row {
    std::string command;
    ButtonState copy;
    int y;
  };

  bool Scores() const;   // or photos
  bool Photos() const;
  bool Audio() const;

  bool m_open = false, m_for_dropped = false, m_looking = false, m_make = false;
  std::string m_copied, m_message;
  std::vector<Row> m_rows;
  int m_muse_y = 0, m_homr_y = 0, m_audio_y = 0;
  ButtonState m_again, m_continue, m_cancel;
};

// Asks what recordings are of
class AudioPanel {
public:
  enum Answer { None, Piano, Cover, CoverEasy, Cancel };

  void Open(const MyMusic::Result &result) { dropped = result; m_open = true; }
  bool IsOpen() const { return m_open; }
  void Close() { m_open = false; }

  Answer Update(const MouseInfo &mouse, int width, int height);
  void Draw(Renderer &renderer, int width, int height) const;

  // What is to be done with the answer. More can be dropped meanwhile.
  static MyMusic::Result Answered(MyMusic::Result result, Answer answer);
  MyMusic::Result dropped;

private:
  bool m_open = false;
  ButtonState m_piano, m_cover, m_cover_easy, m_cancel;
};

// Asks what to make of songs of My Music that were dropped again
class SongPanel {
public:
  // Then, to match one to a recording, where the recording is
  enum Answer { None, Simpler, Fuller, Piano, Match, MatchFile, MatchRecord, MatchLink, MatchKept, Cancel };

  void Open(const std::vector<std::string> &songs);
  bool IsOpen() const { return !songs.empty(); }
  void Close() { songs.clear(); m_matching = false; }

  // Asks for the recording of the first one
  void BeginMatching() { m_matching = true; }
  bool IsMatching() const { return IsOpen() && m_matching; }

  Answer Update(const MouseInfo &mouse, int width, int height);
  void Draw(Renderer &renderer, int width, int height) const;

  // The recordings of the songs, to be read as a piano. Those that have none are left out.
  MyMusic::Result Recordings() const;

  std::vector<std::string> songs;

private:
  int m_recordings = 0;
  bool m_matching = false;
  ButtonState m_simpler, m_fuller, m_piano, m_match, m_cancel;
  ButtonState m_file, m_record, m_link, m_kept;
};

// Records what the computer plays, or a microphone, into My Music
class RecordPanel {
public:
  enum Answer { None, Recorded, Cancel };

  void Open();
  bool IsOpen() const { return m_open; }
  // Stops recording, and forgets it
  void Close();

  // Once recorded, Path() is the file
  Answer Update(const MouseInfo &mouse, bool escape, int width, int height);
  void Draw(Renderer &renderer, int width, int height) const;
  const std::string &Path() const { return m_path; }

private:
  bool m_open = false;
  std::string m_message, m_path;
  ButtonState m_playback, m_microphone, m_stop, m_cancel;
};

// Takes the sound of a web page into My Music
class LinkPanel {
public:
  enum Answer { None, Taken, Cancel };

  void Open();
  bool IsOpen() const { return m_open; }
  void Close();

  // Once taken, Path() is the file
  Answer Update(const MouseInfo &mouse, bool enter, bool escape, int width, int height);
  void Draw(Renderer &renderer, int width, int height) const;
  const std::string &Path() const { return m_path; }

private:
  void Begin();

  bool m_open = false, m_typing = false;
  std::string m_message, m_path;
  ButtonState m_take, m_cancel, m_paste;
};

// Asks for the new name of a song or folder
class RenamePanel {
public:
  void Open(const std::string &path);
  bool IsOpen() const { return !m_path.empty(); }
  void Close();

  // True once it's renamed, and then says what it was and what it is
  bool Update(const MouseInfo &mouse, bool enter, bool escape, int width, int height);
  const std::string &From() const { return m_from; }
  const std::string &To() const { return m_to; }

  void Draw(Renderer &renderer, int width, int height) const;

private:
  bool Apply();

  std::string m_path, m_from, m_to, m_error;
  ButtonState m_ok, m_cancel;
};

// Adds a song to a playlist: one that's there, or a new one by its name
class PlaylistPanel {
public:
  void Open(const std::string &song);
  bool IsOpen() const { return !m_song.empty(); }
  void Close();

  // True once it's added, and then says to which
  bool Update(const MouseInfo &mouse, bool enter, bool escape, int width, int height);
  const std::string &Added() const { return m_added; }

  void Draw(Renderer &renderer, int width, int height) const;

private:
  bool Add(const std::string &name);

  // As many as there's room for. Others are added to by typing their names.
  const static size_t MaxRows = 6;
  std::string m_song, m_added, m_error;
  std::vector<std::string> m_names;
  std::vector<bool> m_has;
  std::vector<ButtonState> m_rows;
  ButtonState m_ok, m_cancel;
};

#endif // __LIBRARY_PANELS_H
