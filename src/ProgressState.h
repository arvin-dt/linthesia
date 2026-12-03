// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __PROGRESS_STATE_H
#define __PROGRESS_STATE_H

#include "SharedState.h"
#include "GameState.h"
#include "HomeButton.h"
#include "FullscreenButton.h"
#include "MenuLayout.h"
#include "Progress.h"

#include <map>
#include <string>
#include <vector>

// What the current profile has done so far: overall,
// in each session, and with each song or drill
class ProgressState : public GameState {
public:
  ProgressState(const SharedState &state) : m_state(state) { }

protected:
  virtual void Init();
  virtual void Update();
  virtual void Resize();
  virtual void Draw(Renderer &renderer) const;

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
  void DrawRow(Renderer &renderer, const Row &row, int y, bool heading) const;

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
  std::vector<ButtonState> m_play_buttons;    // in the rows shown
  std::map<std::string, std::string> m_found; // paths, by song id
  int m_page = 0;
  int m_session_page = 0;
};

#endif // __PROGRESS_STATE_H
