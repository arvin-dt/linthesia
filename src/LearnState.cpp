// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "LearnState.h"
#include "Header.h"
#include "MyMusic.h"
#include "Playability.h"
#include "PlayingState.h"
#include "Progress.h"
#include "Renderer.h"
#include "SongLibState.h"
#include "TextWriter.h"
#include "Textures.h"
#include "TrackSelectionState.h"
#include "TrackStore.h"
#include "Uploads.h"

using namespace std;

const static int Top = Layout::ScreenMarginY + 44;
const static int RowHeight = 58, HeadingHeight = 34;
const static int ButtonWidth = 100;

void LearnState::Init() {
  // The section was only for what was practiced from here
  if (m_state.from_learn)
    m_state.section = Section();
  m_state.from_learn = false;

  m_plan = Learn::Find(*m_state.midi);

  // What was read from a recording may have more notes where it was read
  // better, so that says nothing about what is hard
  Uploads::Entry entry;
  if (Uploads::Of(m_state.song_path, entry) && entry.status == Uploads::Check) {
    m_warning = "Read from " + entry.source + ", to check: " + entry.note;
    if (MyMusic::IsAudioName(entry.source))
      m_plan.hard.clear();
  }

  for (const Learn::Part &p : m_plan.hard) {
    m_rows.push_back(Row());
    m_rows.back().part = p;
    if (m_rows.size() == 1)
      m_rows.back().heading = "The hardest parts";
  }
  for (size_t i = 0; i < m_plan.repeated.size(); ++i) {
    m_rows.push_back(Row());
    m_rows.back().part = m_plan.repeated[i];
    if (i == 0)
      m_rows.back().heading = "Parts that come back";
  }
  Resize();
}

void LearnState::Resize() {
  m_back = Layout::BottomLeft(0, GetStateHeight());
  m_home_button.PlaceAtBottom(GetStateHeight());
  m_next = Layout::BottomRight(0, GetStateWidth(), GetStateHeight());
  m_prev = Layout::BottomRight(1, GetStateWidth(), GetStateHeight());
  PlaceRows();
}

void LearnState::PlaceRows() {
  const int top = Top + (m_warning.empty() ? 0 : 24), bottom = GetStateHeight() - Layout::ScreenMarginY - 4;
  m_pages.assign(1, 0);
  int y = top;
  for (size_t i = 0; i < m_rows.size(); ++i) {
    const int heading = m_rows[i].heading.empty() ? 0 : HeadingHeight;
    if (y + heading + RowHeight > bottom && i > m_pages.back()) {
      m_pages.push_back(i);
      y = top;
    }
    m_rows[i].y = y + heading;
    m_rows[i].practice = ButtonState(GetStateWidth() - Layout::ScreenMarginX - ButtonWidth, m_rows[i].y + 9, ButtonWidth, 34);
    y += heading + RowHeight;
  }
  m_page = min(m_page, m_pages.size() - 1);
}

void LearnState::Practice(const Learn::Part &part) {
  // As chosen before, or as Play in the library does it
  if (m_state.track_properties.empty()) {
    TrackStore::LoadSplit(*m_state.midi);
    m_state.track_properties = TrackStore::Load(*m_state.midi, TrackStore::HasPiano(m_state.midi_in));
  }
  m_state.section = Learn::SectionOf(part, *m_state.midi);
  m_state.section.profile = Progress::Current().id;
  m_state.from_learn = true;
  ChangeState(new PlayingState(m_state));
}

void LearnState::Update() {
  const MouseInfo mouse = Mouse();
  m_fullscreen.PlaceInHeader(GetStateWidth());
  m_fullscreen.Update(mouse);
  m_home_button.Update(mouse);
  for (ButtonState *b : { &m_back, &m_prev, &m_next })
    b->Update(mouse);

  if (IsKeyPressed(KeyHome) || m_home_button.Hit()) {
    ChangeState(new SongLibState(m_state, true));
    return;
  }
  // The library imports what's dropped
  if (MyMusic::HasDrops()) {
    ChangeState(new SongLibState(m_state));
    return;
  }
  if (IsKeyPressed(KeyEscape) || IsKeyPressed(KeyBackward) || m_back.hit) {
    ChangeState(new TrackSelectionState(m_state));
    return;
  }

  if ((IsKeyPressed(KeyRight) || m_next.hit) && m_page + 1 < m_pages.size())
    ++m_page;
  else if ((IsKeyPressed(KeyLeft) || m_prev.hit) && m_page > 0)
    --m_page;

  const size_t end = m_page + 1 < m_pages.size() ? m_pages[m_page + 1] : m_rows.size();
  for (size_t i = m_pages[m_page]; i < end; ++i) {
    m_rows[i].practice.Update(mouse);
    if (m_rows[i].practice.hit) {
      // A copy, since changing the state ends this one
      const Learn::Part part = m_rows[i].part;
      Practice(part);
      return;
    }
  }
}

void LearnState::Draw(Renderer &renderer) const {
  renderer.ForceTexture(0);
  renderer.SetColor(White);

  Header::Draw(renderer, GetTexture(TitleLogo, true), GetTexture(TitleIcon, true), GetStateWidth());
  m_home_button.Draw(renderer);
  m_fullscreen.Draw(renderer);
  Layout::DrawTitle(renderer, "Learn");
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), Layout::ScreenMarginY);
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), GetStateHeight() - Layout::ScreenMarginY);

  const int left = Layout::ScreenMarginX, width = GetStateWidth() - 2 * left;
  const auto write = [&](const string &text, int x, int y, int w, int size, bool gray) {
    const string fitted = Layout::Fit(text, w, size, 10);
    TextWriter writer(x, y, renderer, false, size);
    if (gray) writer << Text(fitted, Gray);
    else writer << fitted;
  };

  const string grade = Playability::Text(Playability::Find(*m_state.midi));
  string summary = m_state.song_title + (grade.empty() ? "" : " (" + grade + ")");
  write(summary + (m_plan.Summary().empty() ? "" : ".  " + m_plan.Summary()), left, Layout::ScreenMarginY + 12, width, 18, false);
  write(m_warning, left, Layout::ScreenMarginY + 40, width, 15, true);

  if (m_rows.empty()) {
    TextWriter empty(GetStateWidth() / 2, GetStateHeight() / 2, renderer, true, Layout::ButtonFontSize);
    empty << "Nothing stands out: it's as hard everywhere, and no part comes back as it was.";
  }

  const size_t end = m_page + 1 < m_pages.size() ? m_pages[m_page + 1] : m_rows.size();
  for (size_t i = m_pages[m_page]; i < end; ++i) {
    const Row &row = m_rows[i];
    if (!row.heading.empty())
      write(row.heading, left, row.y - HeadingHeight + 9, width, 16, true);
    write(row.part.Title(), left + 14, row.y + 4, width - ButtonWidth - 30, 18, false);
    write(row.part.Detail(), left + 14, row.y + 31, width - ButtonWidth - 30, 15, true);
    Layout::DrawTextButton(renderer, row.practice, "Practice");
  }

  Layout::DrawIconButton(renderer, m_back, Layout::IconBack, "Back");
  if (m_pages.size() > 1) {
    Layout::DrawIconButton(renderer, m_prev, Layout::IconPrevious, "Previous", false, m_page > 0);
    Layout::DrawIconButton(renderer, m_next, Layout::IconNext, "Next", false, m_page + 1 < m_pages.size());
  }
}
