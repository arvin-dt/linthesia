// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __UPLOADS_STATE_H
#define __UPLOADS_STATE_H

#include "SharedState.h"
#include "GameState.h"
#include "HomeButton.h"
#include "FullscreenButton.h"
#include "MenuLayout.h"
#include "Uploads.h"

#include <string>
#include <vector>

// What was added to My Music, newest first, with the songs that came of it
class UploadsState : public GameState {
public:
  UploadsState(const SharedState &state) : m_state(state) { }

protected:
  virtual void Init();
  virtual void Update();
  virtual void Resize();
  virtual void Draw(Renderer &renderer) const;

private:
  struct Row {
    ButtonState open, folder, cancel;
    bool there = false, can_cancel = false;
    std::string path;    // of the song, or the folder if there are several
    std::string info;    // the size of its MIDI file, and how hard it is
  };

  void Refresh();
  static std::string Info(const std::vector<std::string> &songs);
  void PlaceRows();
  int RowsPerPage() const;
  int PageCount() const;
  void OpenSong(const std::string &path);
  void OpenFolder(const std::string &folder);

  SharedState m_state;
  FullscreenButton m_fullscreen;
  HomeButton m_home_button;
  ButtonState m_back, m_prev, m_next, m_clear;

  std::vector<Uploads::Entry> m_entries;
  std::vector<Row> m_rows;   // of this page
  unsigned m_version = 0;
  int m_page = 0;
  bool m_sure = false;       // to clear it
};

#endif // __UPLOADS_STATE_H
