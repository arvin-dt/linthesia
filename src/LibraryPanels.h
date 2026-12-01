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

  // Whether there's something to tell. Without photos, homr isn't needed.
  static bool IsNeeded(bool photos);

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

  bool Photos() const;

  bool m_open = false, m_for_dropped = false, m_looking = false, m_make = false;
  std::string m_copied, m_message;
  std::vector<Row> m_rows;
  int m_muse_y = 0, m_homr_y = 0;
  ButtonState m_again, m_continue, m_cancel;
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
