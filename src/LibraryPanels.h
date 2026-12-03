// -*- mode: c++; coding: utf-8 -*-

// Linthesia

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
  enum Answer { None, Piano, Cover, Cancel };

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
  ButtonState m_piano, m_cover, m_cancel;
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

#endif // __LIBRARY_PANELS_H
