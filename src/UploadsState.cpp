// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "UploadsState.h"
#include "Header.h"
#include "MyMusic.h"
#include "Playability.h"
#include "Renderer.h"
#include "ScoreImport.h"
#include "SongLibState.h"
#include "TextWriter.h"
#include "Textures.h"
#include "TitleState.h"
#include "UserSettings.h"

#include <algorithm>
#include <sys/stat.h>

#include <glib.h>

using namespace std;

const static int Top = Layout::ScreenMarginY + 14;
const static int RowHeight = 48;
const static int ButtonsWidth = 152;

void UploadsState::Init() {
  Refresh();
  Resize();
}

void UploadsState::Refresh() {
  m_version = Uploads::Version();
  m_entries = Uploads::List();
  PlaceRows();
}

int UploadsState::RowsPerPage() const {
  return max(1, (GetStateHeight() - Layout::ScreenMarginY - Top) / RowHeight);
}

int UploadsState::PageCount() const {
  return max(1, (static_cast<int>(m_entries.size()) + RowsPerPage() - 1) / RowsPerPage());
}

// Of songs, not of folders. Several have no one grade.
string UploadsState::Info(const vector<string> &songs) {
  off_t size = 0;
  for (const string &song : songs) {
    struct stat st;
    if (stat((MyMusic::Path() + "/" + song).c_str(), &st) != 0 || !S_ISREG(st.st_mode))
      return "";
    size += st.st_size;
  }
  if (songs.empty())
    return "";

  gchar *text = g_format_size(static_cast<guint64>(size));
  string info = text;
  g_free(text);
  if (songs.size() == 1) {
    const Playability::Grade grade = Playability::OfFile(MyMusic::Path() + "/" + songs[0]);
    info += grade.level == Playability::Grade::None ? ", no piano part" : ", " + Playability::Text(grade);
  }
  return info;
}

void UploadsState::PlaceRows() {
  m_page = max(0, min(m_page, PageCount() - 1));
  m_rows.clear();
  const string music = MyMusic::Path();
  const size_t first = static_cast<size_t>(m_page) * RowsPerPage();
  for (size_t i = first; i < m_entries.size() && i < first + RowsPerPage(); ++i) {
    const vector<string> &songs = m_entries[i].songs;
    Row row;
    if (!songs.empty()) {
      row.path = music + "/" + songs[0];
      // Several are together in a folder
      if (songs.size() > 1)
        row.path = row.path.substr(0, row.path.find_last_of('/'));
      row.there = MyMusic::CanRename(row.path) || MyMusic::IsDirectory(row.path);
      row.there = row.there && (MyMusic::IsDirectory(row.path) || g_file_test(row.path.c_str(), G_FILE_TEST_EXISTS));
    }
    if (row.there)
      row.info = Info(songs);
    const int y = Top + static_cast<int>(i - first) * RowHeight + 6;
    const int x = GetStateWidth() - Layout::ScreenMarginX - ButtonsWidth;
    row.open = ButtonState(x + 8, y, 66, 28);
    row.folder = ButtonState(x + 82, y, 66, 28);
    row.cancel = row.folder;
    row.can_cancel = m_entries[i].Active() && ScoreImport::CanCancel(m_entries[i].id);
    m_rows.push_back(row);
  }
}

void UploadsState::Resize() {
  m_back = Layout::BottomLeft(0, GetStateHeight());
  m_clear = Layout::BottomLeft(1, GetStateHeight());
  m_next = Layout::BottomRight(0, GetStateWidth(), GetStateHeight());
  m_prev = Layout::BottomRight(1, GetStateWidth(), GetStateHeight());
  PlaceRows();
}

void UploadsState::OpenSong(const string &path) {
  if (Midi *midi = SongLibState::ReadSong(path)) {
    SongLibState::UseSong(m_state, midi, path);
    ChangeState(new TitleState(m_state));
  }
}

void UploadsState::OpenFolder(const string &folder) {
  UserSetting::Set(SONG_LIB_DIR_SETTINGS_KEY, folder);
  ChangeState(new SongLibState(m_state));
}

void UploadsState::Update() {
  const MouseInfo mouse = Mouse();

  m_fullscreen.PlaceInHeader(GetStateWidth());
  m_fullscreen.Update(mouse);
  m_home_button.Update(mouse);
  for (ButtonState *b : { &m_back, &m_clear, &m_prev, &m_next })
    b->Update(mouse);

  if (IsKeyPressed(KeyHome) || m_home_button.Hit()) {
    ChangeState(new SongLibState(m_state, true));
    return;
  }

  // The library imports what's dropped
  if (MyMusic::HasDrops() || IsKeyPressed(KeyEscape) || IsKeyPressed(KeyBackward) || m_back.hit) {
    ChangeState(new SongLibState(m_state));
    return;
  }

  if (m_version != Uploads::Version())
    Refresh();

  // Asked again, as it can't be undone
  if (m_clear.hit && !m_entries.empty()) {
    if (m_sure)
      Uploads::Clear();
    m_sure = !m_sure;
  }
  else if (mouse.released.left)
    m_sure = false;

  const int turn = (IsKeyPressed(KeyRight) || m_next.hit ? 1 : 0) - (IsKeyPressed(KeyLeft) || m_prev.hit ? 1 : 0);
  if (turn) {
    m_page += turn;
    PlaceRows();
  }

  for (size_t i = 0; i < m_rows.size(); ++i) {
    Row &row = m_rows[i];
    const string id = m_entries[static_cast<size_t>(m_page) * RowsPerPage() + i].id;
    row.can_cancel = row.can_cancel && ScoreImport::CanCancel(id);
    row.cancel.Update(mouse);
    if (row.can_cancel && row.cancel.hit) {
      ScoreImport::Cancel(id);
      Refresh();
      return;
    }
    row.open.Update(mouse);
    row.folder.Update(mouse);
    if (!row.there)
      continue;

    const bool directory = MyMusic::IsDirectory(row.path);
    if (row.folder.hit || (row.open.hit && directory)) {
      OpenFolder(directory ? row.path : row.path.substr(0, row.path.find_last_of('/')));
      return;
    }
    if (row.open.hit) {
      OpenSong(row.path);
      return;
    }
  }
}

void UploadsState::Draw(Renderer &renderer) const {
  renderer.ForceTexture(0);
  renderer.SetColor(White);

  Header::Draw(renderer, GetTexture(TitleLogo, true), GetStateWidth());
  m_home_button.Draw(renderer);
  m_fullscreen.Draw(renderer);
  Layout::DrawTitle(renderer, "Uploads");
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), Layout::ScreenMarginY);
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), GetStateHeight() - Layout::ScreenMarginY);

  const int left = Layout::ScreenMarginX, right = GetStateWidth() - left - ButtonsWidth;
  const int name_x = left + 104, status_x = max(name_x + 120, right - 132);
  const auto write = [&](const string &text, int x, int y, int width, int size, bool gray) {
    const string fitted = Layout::Fit(text, width, size, 11);
    TextWriter w(x, y, renderer, false, size);
    if (gray) w << Text(fitted, Gray);
    else w << fitted;
  };

  for (size_t i = 0; i < m_rows.size(); ++i) {
    const Uploads::Entry &e = m_entries[static_cast<size_t>(m_page) * RowsPerPage() + i];
    const Row &row = m_rows[i];
    const int y = Top + static_cast<int>(i) * RowHeight;

    char when[32];
    strftime(when, sizeof(when), "%d %b %H:%M", localtime(&e.when));
    write(when, left, y + 6, 100, 13, true);
    write(e.source, name_x, y + 6, status_x - name_x - 10, 14, false);
    write(Uploads::Name(e.status), status_x, y + 6, right - status_x, 14, false);

    string second = e.note;
    if (!e.songs.empty() && !row.there)
      second = "It was deleted, or moved by something else" + string(second.empty() ? "" : ". ") + second;
    else if (e.songs.size() == 1)
      second = e.songs[0] + (row.info.empty() ? "" : " (" + row.info + ")") + (second.empty() ? "" : ".  " + second);
    else if (!row.info.empty())
      second = row.info + (second.empty() ? "" : ".  " + second);
    write(second, name_x, y + 25, right - name_x - 4, 12, true);

    if (row.can_cancel)
      Layout::DrawTextButton(renderer, row.cancel, "Cancel");
    else if (row.there) {
      Layout::DrawTextButton(renderer, row.open, "Open");
      Layout::DrawTextButton(renderer, row.folder, "Folder");
    }
  }

  if (m_entries.empty()) {
    TextWriter empty(GetStateWidth() / 2, GetStateHeight() / 2, renderer, true, Layout::ButtonFontSize);
    empty << "Nothing was added yet.";
  }

  Layout::DrawTextButton(renderer, m_back, "Back");
  Layout::DrawTextButton(renderer, m_clear, m_sure ? "Really?" : "Clear list", m_sure, !m_entries.empty());
  if (PageCount() > 1) {
    Layout::DrawTextButton(renderer, m_prev, "Previous", false, m_page > 0);
    Layout::DrawTextButton(renderer, m_next, "Next", false, m_page + 1 < PageCount());
  }
  if (m_sure) {
    TextWriter sure(m_clear.x + m_clear.w + 14, m_clear.y + 9, renderer, false, 13);
    sure << Text("The songs stay.", Gray);
  }
}
