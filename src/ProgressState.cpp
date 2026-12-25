// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "ProgressState.h"
#include "SongLibState.h"
#include "PlayingState.h"
#include "TrackSelectionState.h"
#include "SongPaths.h"
#include "Appearance.h"
#include "Header.h"
#include "MyMusic.h"
#include "Renderer.h"
#include "StringUtil.h"
#include "TextWriter.h"
#include "Textures.h"

#include <algorithm>
#include <ctime>

using namespace std;

const static int RowHeight = 32;
const static int TabsY = Layout::ScreenMarginY + 10;
const static int TableY = TabsY + 34 + 12;

// At the right of the rows of songs: Sample, Open and Play
const static int SampleWidth = 70, OpenWidth = 60, PlayWidth = 60, ButtonGap = 6;
const static int ShareWidth = 32;
const static int ButtonsWidth = ShareWidth + SampleWidth + OpenWidth + PlayWidth + 3 * ButtonGap;

static SDL_Color Shade(int v) {
  return Appearance::Map(Renderer::ToColor(v, v, v));
}

static string Time(long long when, const char *format) {
  const time_t t = static_cast<time_t>(when);
  char text[64];
  return strftime(text, sizeof(text), format, localtime(&t)) ? text : "";
}

static string Length(long long seconds) {
  if (seconds < 60)
    return STRING(seconds << " s");
  if (seconds < 3600)
    return STRING(seconds / 60 << " min");
  return STRING(seconds / 3600 << " h " << seconds % 3600 / 60 << " min");
}

static string Percent(long long part, long long whole) {
  return whole > 0 ? STRING(part * 100 / whole << " %") : "-";
}

static string Count(int n, const char *what) {
  return STRING(n << " " << what << (n == 1 ? "" : "s"));
}

// Cut to fit, between characters
static string Fit(const string &text, int size, int width) {
  string result = text;
  for (size_t end = text.size(); end > 1 && TextWriter::Width(result, size) > width;) {
    do
      --end;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80);
    result = text.substr(0, end) + "..";
  }
  return result;
}

static string HandName(const string &hand) {
  return hand == "both" ? "Both hands" : hand == "left" ? "Left hand" : hand == "right" ? "Right hand" : "-";
}

static string ModeName(const string &mode) {
  return mode == "learning" ? "Learning" : mode == "you-play" ? "Playing" : "Mixed";
}

void ProgressState::Init() {
  m_profile = Progress::Current().name;
  m_summary = Progress::Overall();
  m_sessions = Progress::Sessions();
  Show(Overview);
}

void ProgressState::Show(Tab tab) {
  m_tab = tab;
  m_in_session = false;
  m_page = 0;
  m_title = "";
  m_rows.clear();
  m_paths.clear();
  m_together.clear();
  // Its row is gone
  m_sample.Stop(m_state);
  m_message = "";
  m_focus.Clear();

  if (tab == SessionList) {
    m_empty = "No sessions yet. They start when you play a song or a drill.";
    m_columns = { 0, 0.30, 0.45, 0.62, 0.80 };
    m_heading = { "Started", "Lasted", "Practiced", "Songs", "Drills" };

    for (size_t i = 0; i < m_sessions.size(); ++i) {
      const Progress::Session &s = m_sessions[i];
      m_rows.push_back({ Time(s.started_at, "%a %d %b %Y, %H:%M"), Length(s.Length()),
                         Length(s.practice_us / 1000000), Count(s.songs, "song"), Count(s.drills, "drill") });
    }
  }
  else if (tab == SongList || tab == DrillList)
    Songs(tab == DrillList);

  Resize();
}

void ProgressState::Songs(bool drills) {
  m_empty = drills ? "No drills yet. Look for the Drills folder in the library." : "No songs yet.";
  m_columns = { 0, 0.36, 0.52, 0.64, 0.75, 0.86 };
  m_heading = { drills ? "Drill" : "Song", drills ? "Type" : "Status", "Tries", "Best", "Practiced", "Last" };

  const vector<Progress::Entry> songs = Progress::Songs(drills);
  for (size_t i = 0; i < songs.size(); ++i) {
    const Progress::Entry &e = songs[i];
    if (e.together > 0)
      m_together.insert(i);
    const string status = !e.completed ? (e.together == e.attempts ? "Ensemble" : "Started") :
      e.accuracy >= Progress::LearnedAccuracy ? "Learned" : "Completed";
    m_rows.push_back({ e.title, drills ? e.drill : status, STRING(e.attempts), STRING(e.accuracy << " %"),
                       Length(e.practice_us / 1000000), Time(e.last_at, "%d %b %Y") });
    m_paths.push_back(PathOf(e));
  }
}

string ProgressState::PathOf(const Progress::Entry &e) {
  map<string, string>::const_iterator i = m_found.find(e.song_id);
  if (i != m_found.end())
    return i->second;
  return m_found[e.song_id] = SongPaths::Find(e.song_id, e.title);
}

bool ProgressState::Playable() const {
  for (size_t i = 0; i < m_paths.size(); ++i)
    if (!m_paths[i].empty())
      return true;
  return false;
}

void ProgressState::OpenSession(size_t index) {
  const Progress::Session s = m_sessions[index];

  m_session_page = m_page;
  m_in_session = true;
  m_page = 0;
  m_title = Time(s.started_at, "%a %d %b %Y, %H:%M") + " - " + Time(s.ended_at, "%H:%M") +
            "   (" + Length(s.Length()) + ", practiced " + Length(s.practice_us / 1000000) + ")";
  m_empty = "";
  m_columns = { 0, 0.32, 0.45, 0.59, 0.70, 0.79, 0.89 };
  m_heading = { "What", "Type", "Hands", "Mode", "Speed", "Good", "Time" };
  m_rows.clear();
  m_paths.clear();
  m_together.clear();
  // Its row is gone
  m_sample.Stop(m_state);
  m_message = "";
  m_focus.Clear();

  const vector<Progress::Entry> entries = Progress::SessionEntries(s.id);
  for (size_t i = 0; i < entries.size(); ++i) {
    const Progress::Entry &e = entries[i];
    if (e.together > 0)
      m_together.insert(i);
    m_rows.push_back({ e.title + (e.ensemble.empty() ? "" : " with " + e.ensemble) + (e.completed ? "" : " (unfinished)"), e.drill.empty() ? "Song" : e.drill,
                       HandName(e.hand), ModeName(e.mode), STRING(e.speed << " %"),
                       STRING(e.accuracy << " %"), Length(e.practice_us / 1000000) });
    m_paths.push_back(PathOf(e));
  }
  Resize();
}

void ProgressState::GoBack() {
  if (m_in_session) {
    const int page = m_session_page;
    Show(SessionList);
    TurnPage(page);
  }
  else
    ChangeState(new SongLibState(m_state));
}

int ProgressState::RowsPerPage() const {
  // Under the title and the heading
  const int available = GetStateHeight() - Layout::ScreenMarginY - 8 - (TableY + 2 * RowHeight);
  return max(1, available / RowHeight);
}

int ProgressState::PageCount() const {
  return max(1, (static_cast<int>(m_rows.size()) + RowsPerPage() - 1) / RowsPerPage());
}

void ProgressState::TurnPage(int delta) {
  if (delta) {
    m_sample.Stop(m_state);
    m_message = "";
  }
  m_page = max(0, min(PageCount() - 1, m_page + delta));
  m_focus.Fit(RowsShown());
}

void ProgressState::Resize() {
  const int left = Layout::ScreenMarginX;

  for (int i = 0; i < TabCount; ++i)
    m_tabs[i] = ButtonState(left + i * 128, TabsY, 120, 34);

  m_back = Layout::BottomLeft(0, GetStateHeight());
  m_home_button.PlaceAtBottom(GetStateHeight());
  m_next = Layout::BottomRight(0, GetStateWidth(), GetStateHeight());
  m_prev = Layout::BottomRight(1, GetStateWidth(), GetStateHeight());

  m_row_buttons.clear();
  m_sample_buttons.clear();
  m_open_buttons.clear();
  m_play_buttons.clear();
  m_share_buttons.clear();
  for (int i = 0; i < RowsPerPage(); ++i) {
    const ButtonState row(left, TableY + (2 + i) * RowHeight, GetStateWidth() - 2 * left, RowHeight - 2);
    m_row_buttons.push_back(row);
    const int play_x = row.x + row.w - PlayWidth - 3, open_x = play_x - ButtonGap - OpenWidth;
    m_play_buttons.push_back(ButtonState(play_x, row.y + 2, PlayWidth, row.h - 4));
    m_open_buttons.push_back(ButtonState(open_x, row.y + 2, OpenWidth, row.h - 4));
    m_sample_buttons.push_back(ButtonState(open_x - ButtonGap - SampleWidth, row.y + 2, SampleWidth, row.h - 4));
    m_share_buttons.push_back(ButtonState(m_sample_buttons.back().x - ButtonGap - ShareWidth, row.y + 2, ShareWidth, row.h - 4));
  }

  TurnPage(0);
}

int ProgressState::RowsShown() const {
  if (m_tab == Overview)
    return 0;
  const int per_page = static_cast<int>(m_row_buttons.size());
  return max(0, min(per_page, static_cast<int>(m_rows.size()) - m_page * per_page));
}

void ProgressState::Finish() {
  m_sample.Stop(m_state);
}

void ProgressState::Update() {
  const MouseInfo mouse = Mouse();
  m_sample.Update(m_state, static_cast<microseconds_t>(GetDeltaMicroseconds()));

  // Sending a song, or one that came: over everything else
  // Escape closing it isn't also Escape leaving here
  const bool sharing = m_share.IsOpen();
  m_share.Update(mouse, GetStateWidth(), GetStateHeight(), IsKeyPressed(KeyEnter), IsKeyPressed(KeyEscape));
  string opened;
  if (m_share.TakeOpened(opened) && SongLibState::OpenSong(m_state, opened)) {
    ChangeState(new TrackSelectionState(m_state));
    return;
  }
  if (m_share.IsOpen() || (sharing && IsKeyPressed(KeyEscape)))
    return;

  m_fullscreen.PlaceInHeader(GetStateWidth());
  m_fullscreen.Update(mouse);
  m_home_button.Update(mouse);
  m_back.Update(mouse);
  m_prev.Update(mouse);
  m_next.Update(mouse);

  // The library imports them
  if (MyMusic::HasDrops()) {
    ChangeState(new SongLibState(m_state));
    return;
  }

  if (IsKeyPressed(KeyHome) || m_home_button.Hit()) {
    ChangeState(new SongLibState(m_state, true));
    return;
  }

  if (IsKeyPressed(KeyEscape) || m_back.hit) {
    GoBack();
    return;
  }

  // The arrows go from tab to tab, as in Help, and Page Up and Down turn the pages
  const int turn = IsKeyPressed(KeyRight) ? 1 : IsKeyPressed(KeyLeft) ? -1 : 0;
  if (turn && m_tab + turn >= 0 && m_tab + turn < TabCount) {
    Show(static_cast<Tab>(m_tab + turn));
    return;
  }

  if (IsKeyPressed(KeyBackward) || (m_prev.hit && m_page > 0)) TurnPage(-1);
  if (IsKeyPressed(KeyForward) || (m_next.hit && m_page + 1 < PageCount())) TurnPage(1);

  // Up and Down choose a row, also on the next page; Tab its Sample, Open
  // or Play, and Enter presses it, or opens a session
  const int rows = RowsShown();
  if (IsKeyPressed(KeyDown) || IsKeyPressed(KeyUp)) {
    const int turn = m_focus.MoveRow(IsKeyPressed(KeyDown) ? 1 : -1, rows, m_page > 0, m_page + 1 < PageCount());
    if (turn)
      TurnPage(turn);
  }
  const int tab = IsKeyPressed(KeyTab) ? 1 : IsKeyPressed(KeyBackTab) ? -1 : 0;
  if (tab && rows > 0)
    m_focus.MoveAction(tab, 3, rows);

  for (int i = 0; i < TabCount; ++i) {
    m_tabs[i].Update(mouse);
    if (m_tabs[i].hit) {
      Show(static_cast<Tab>(i));
      return;
    }
  }

  for (size_t i = 0; i < m_row_buttons.size(); ++i) {
    m_row_buttons[i].Update(mouse);

    const size_t index = m_page * m_row_buttons.size() + i;
    const bool chosen = IsKeyPressed(KeyEnter) && m_focus.IsRow(static_cast<int>(i));
    if (m_tab == SessionList && !m_in_session && (m_row_buttons[i].hit || chosen) && index < m_sessions.size()) {
      OpenSession(index);
      return;
    }

    // Like the buttons beside a song in the library
    m_sample_buttons[i].Update(mouse);
    m_open_buttons[i].Update(mouse);
    m_play_buttons[i].Update(mouse);
    if (index >= m_paths.size() || m_paths[index].empty())
      continue;
    if (chosen)
      (m_focus.action == 0 ? m_sample_buttons : m_focus.action == 1 ? m_open_buttons : m_play_buttons)[i].hit = true;
    const string &path = m_paths[index];

    if (m_sample_buttons[i].hit) {
      if (m_sample.IsPlaying(path))
        m_sample.Stop(m_state);
      else
        m_message = m_sample.Start(m_state, path);
    }
    if (m_open_buttons[i].hit && SongLibState::OpenSong(m_state, path)) {
      ChangeState(new TrackSelectionState(m_state));
      return;
    }
    m_share_buttons[i].Update(mouse);
    if (m_share_buttons[i].hit && SharePanel::CanShare()) {
      m_sample.Stop(m_state);
      m_share.Open(path, MyMusic::NameOf(path));
      return;
    }
    if (m_play_buttons[i].hit && SongLibState::StartSong(m_state, path)) {
      ChangeState(new PlayingState(m_state));
      return;
    }
  }
}

void ProgressState::DrawDays(Renderer &renderer, int x, int y, int w, int h) const {
  const vector<Progress::Day> &days = m_summary.days;

  TextWriter title(x, y, renderer, false, 14);
  title << Text("Practice in the last two weeks (minutes)", Gray);

  long long most = 1;
  for (size_t i = 0; i < days.size(); ++i)
    most = max(most, days[i].practice_us);

  // Room for the title, the minutes above each bar and the days below
  const int bottom = y + h - 20;
  const int tallest = max(1, bottom - (y + 46));
  const int step = w / max(1, static_cast<int>(days.size()));

  for (size_t i = 0; i < days.size(); ++i) {
    const int bar_x = x + static_cast<int>(i) * step;
    const int height = static_cast<int>(days[i].practice_us * tallest / most);
    const bool today = (i + 1 == days.size());

    renderer.ForceTexture(0);
    renderer.SetColor(Shade(today ? 0xF0 : 0x98));
    renderer.DrawQuad(bar_x + 3, bottom - max(height, 2), step - 6, max(height, 2));
    renderer.SetColor(White);

    if (days[i].practice_us > 0) {
      const long long minutes = days[i].practice_us / 60000000;
      TextWriter value(bar_x + step / 2, bottom - max(height, 2) - 18, renderer, true, 12);
      value << (minutes ? STRING(minutes) : string("<1"));
    }

    TextWriter day(bar_x + step / 2, bottom + 4, renderer, true, 12);
    day << Text(today ? string("now") : Time(days[i].start, "%d"), Gray);
  }
}

void ProgressState::DrawOverview(Renderer &renderer) const {
  const Progress::Summary &s = m_summary;

  if (!Progress::IsOpen() || s.attempts == 0) {
    TextWriter empty(GetStateWidth() / 2, GetStateHeight() / 2, renderer, true, Layout::ButtonFontSize);
    empty << (Progress::IsOpen() ? "Nothing yet. Play a song or a drill to get started." :
                                   "Progress can't be shown: the database is unavailable.");
    return;
  }

  vector<pair<string, string> > rows = {
    { "Practiced", Length(s.practice_us / 1000000) },
    { "Last 7 days", Length(s.week_practice_us / 1000000) },
    { "Days in a row", STRING(s.streak << "  (longest " << s.longest_streak << ")") },
    { "Sessions", STRING(s.sessions) },
    { "Average session", s.sessions ? Length(s.session_seconds / s.sessions) : string("-") },
    { "Longest session", Length(s.longest_session) },
    { "Songs learned", STRING(s.songs_learned << " of " << s.songs << " played") },
    { "Drills learned", STRING(s.drills_learned << " of " << s.drills << " played") },
    { "Tries completed", STRING(s.completed << " of " << s.attempts) },
    { "Good notes", Percent(s.notes_correct, s.notes_played) },
    { "Good, last 7 days", Percent(s.week_correct, s.week_played) },
    { "Notes played", STRING(s.notes_played) }
  };

  // Numbers on the left, and the days beside them
  const int left = Layout::ScreenMarginX + 12;
  const int top = TableY + 6;
  const int bottom = GetStateHeight() - Layout::ScreenMarginY - 10;
  const int row_height = min(36, (bottom - top) / static_cast<int>(rows.size()));
  const int font_size = min(16, max(10, row_height * 5 / 9));
  const int middle = GetStateWidth() / 2;

  for (size_t i = 0; i < rows.size(); ++i) {
    const int y = top + static_cast<int>(i) * row_height;
    TextWriter label(left, y, renderer, false, font_size);
    label << Text(rows[i].first, Gray);
    TextWriter value(left + (middle - left) * 45 / 100, y, renderer, false, font_size);
    value << rows[i].second;
  }

  DrawDays(renderer, middle + 10, top, GetStateWidth() - Layout::ScreenMarginX - middle - 10,
           min(bottom - top, row_height * static_cast<int>(rows.size())));
}

void ProgressState::DrawRow(Renderer &renderer, const Row &row, int y, bool heading, bool together) const {
  const int left = Layout::ScreenMarginX + 10;
  const int width = GetStateWidth() - 2 * left - (Playable() ? ButtonsWidth + 10 : 0);

  for (size_t i = 0; i < row.size(); ++i) {
    const double end = (i + 1 < m_columns.size()) ? m_columns[i + 1] : 1.0;
    // The icon of those played with others goes first
    const int icon = together && i == 0 ? 22 : 0;
    const int x = left + static_cast<int>(width * m_columns[i]) + icon;
    if (icon)
      Layout::DrawSmallIcon(renderer, Layout::IconTogether, x - 14, y + 15);
    const string text = Fit(row[i], 14, static_cast<int>(width * (end - m_columns[i])) - 8 - icon);

    TextWriter writer(x, y + 6, renderer, false, 14);
    if (heading)
      writer << Text(text, Gray);
    else
      writer << text;
  }
}

void ProgressState::DrawTable(Renderer &renderer) const {
  if (m_rows.empty()) {
    TextWriter empty(GetStateWidth() / 2, GetStateHeight() / 2, renderer, true, Layout::ButtonFontSize);
    empty << m_empty;
    return;
  }

  const string title = !m_title.empty() ? m_title :
    (m_tab == SessionList) ? "Click on a session to see what was done." : "";
  TextWriter writer(Layout::ScreenMarginX + 10, TableY + 4, renderer, false, 16);
  writer << Fit(title, 16, GetStateWidth() - 2 * Layout::ScreenMarginX - 20);
  DrawRow(renderer, m_heading, TableY + RowHeight, true);

  for (size_t i = 0; i < m_row_buttons.size(); ++i) {
    const size_t index = m_page * m_row_buttons.size() + i;
    if (index >= m_rows.size())
      break;

    const ButtonState &b = m_row_buttons[i];
    const bool clickable = (m_tab == SessionList && !m_in_session);
    renderer.ForceTexture(0);
    renderer.SetColor(Shade(clickable && b.hovering ? 0x70 : 0x48));
    renderer.DrawQuad(b.x, b.y, b.w, b.h);
    renderer.SetColor(White);
    DrawRow(renderer, m_rows[index], b.y, false, m_together.count(index) > 0);

    const bool song = index < m_paths.size() && !m_paths[index].empty();
    if (song) {
      const bool playing = m_sample.IsPlaying(m_paths[index]);
      Layout::DrawTextButton(renderer, m_sample_buttons[i], playing ? "Stop" : "Sample", playing);
      Layout::DrawTextButton(renderer, m_open_buttons[i], "Open");
      Layout::DrawIconButton(renderer, m_play_buttons[i], Layout::IconPlay, "Play");
      if (SharePanel::CanShare())
        Layout::DrawIconButton(renderer, m_share_buttons[i], Layout::IconShare, "");
    }

    // Chosen with the keys
    if (m_focus.IsRow(static_cast<int>(i))) {
      Layout::DrawFocus(renderer, b.x - 3, b.y - 2, b.w + 6, b.h + 4);
      if (song) {
        const ButtonState &a = (m_focus.action == 0 ? m_sample_buttons : m_focus.action == 1 ? m_open_buttons : m_play_buttons)[i];
        Layout::DrawFocus(renderer, a.x - 3, a.y - 3, a.w + 6, a.h + 6, 3);
      }
    }
  }
}

void ProgressState::Draw(Renderer &renderer) const {
  renderer.ForceTexture(0);
  renderer.SetColor(White);

  Header::Draw(renderer, GetTexture(TitleLogo, true), GetTexture(TitleIcon, true), GetStateWidth());
  m_home_button.Draw(renderer);
  m_fullscreen.Draw(renderer);
  Layout::DrawTitle(renderer, "Progress of " + m_profile);
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), Layout::ScreenMarginY);
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), GetStateHeight() - Layout::ScreenMarginY);

  const char *names[TabCount] = { "Overview", "Sessions", "Songs", "Drills" };
  for (int i = 0; i < TabCount; ++i)
    Layout::DrawTextButton(renderer, m_tabs[i], names[i], i == m_tab);

  if (m_tab == Overview)
    DrawOverview(renderer);
  else
    DrawTable(renderer);

  Layout::DrawIconButton(renderer, m_back, Layout::IconBack, "Back");
  // Why a sample can't play, in place of the page
  if (!m_message.empty()) {
    TextWriter message(GetStateWidth() / 2, m_back.y + 8, renderer, true, 14);
    message << m_message;
  }
  if (m_tab != Overview && PageCount() > 1) {
    Layout::DrawIconButton(renderer, m_prev, Layout::IconPrevious, "Previous", false, m_page > 0);
    Layout::DrawIconButton(renderer, m_next, Layout::IconNext, "Next", false, m_page + 1 < PageCount());

    if (m_message.empty()) {
      TextWriter page(GetStateWidth() / 2, m_next.y + 8, renderer, true, 14);
      page << Text(STRING("Page " << m_page + 1 << " of " << PageCount()), Gray);
    }
  }
  m_share.Draw(renderer, GetStateWidth(), GetStateHeight());
}
