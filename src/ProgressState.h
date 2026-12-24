// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __PROGRESS_STATE_H
#define __PROGRESS_STATE_H

#include "SharedState.h"
#include "GameState.h"
#include "SharePanel.h"
#include "HomeButton.h"
#include "ListFocus.h"
#include "FullscreenButton.h"
#include "MenuLayout.h"
#include "Progress.h"
#include "SongSample.h"

#include <map>
#include <set>
#include <string>
#include <vector>

// What the current profile has done so far: overall,
// in each session, and with each song or drill
class ProgressState : public GameState {
public:
  ProgressState(const SharedState &state) : m_state(state) { }

protected:
  void Init() override;
  void Update() override;
  void Resize() override;
  void Draw(Renderer &renderer) const override;
  // Tab chooses a row's button, rather than being a note
  bool TypesNotes() const override { return false; }
  void Finish() override;

private:
  enum Tab { Overview, SessionList, SongList, DrillList, TabCount };

  // A row of text, with a fraction of the width for each column
  typedef std::vector<std::string> Row;

  void Show(Tab tab);
  void OpenSession(size_t index);
  void GoBack();
  void TurnPage(int delta);
  int RowsPerPage() const;
  int PageCount() const;
  void Songs(bool drills);

  // Where a song or drill is, to play it again. Empty if it can't be found.
  std::string PathOf(const Progress::Entry &e);
  bool Playable() const;

  void DrawOverview(Renderer &renderer) const;
  void DrawDays(Renderer &renderer, int x, int y, int w, int h) const;
  void DrawTable(Renderer &renderer) const;
  // Rows of what was played with others
  std::set<size_t> m_together;
  void DrawRow(Renderer &renderer, const Row &row, int y, bool heading, bool together = false) const;

  SharedState m_state;
  FullscreenButton m_fullscreen;
  HomeButton m_home_button;
  ButtonState m_tabs[TabCount];
  ButtonState m_back, m_prev, m_next;

  Tab m_tab = Overview;
  bool m_in_session = false;   // looking at what was done in one
  std::string m_profile;
  Progress::Summary m_summary;
  std::vector<Progress::Session> m_sessions;

  // The table being shown
  std::string m_title, m_empty;
  std::vector<double> m_columns;
  Row m_heading;
  std::vector<Row> m_rows;
  std::vector<ButtonState> m_row_buttons;
  std::vector<std::string> m_paths;           // of each row, if it's a song
  // Sample, Open and Play, in the rows shown, as beside a song in the library
  std::vector<ButtonState> m_sample_buttons, m_open_buttons, m_play_buttons, m_share_buttons;
  SharePanel m_share;
  SongSample m_sample;
  std::string m_message;
  std::map<std::string, std::string> m_found; // paths, by song id
  int m_page = 0;
  int m_session_page = 0;
  ListFocus m_focus;

  // Rows on this page
  int RowsShown() const;
};

#endif // __PROGRESS_STATE_H
