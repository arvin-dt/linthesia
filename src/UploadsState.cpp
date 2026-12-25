// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "UploadsState.h"
#include "DataPaths.h"
#include "Header.h"
#include "MyMusic.h"
#include "Playability.h"
#include "Renderer.h"
#include "ScoreImport.h"
#include "SongLibState.h"
#include "TextWriter.h"
#include "Textures.h"
#include "Devices.h"
#include "TrackSelectionState.h"
#include "UserSettings.h"
#include "VolumeSlider.h"

#include <algorithm>
#include <sys/stat.h>

#include <glib.h>

#include "StringUtil.h"

using namespace std;

const static int Top = Layout::ScreenMarginY + 14;
const static int RowHeight = 58;
const static int ButtonsWidth = 338;

// More than in the library, to hear what became of a recording or photo
const static microseconds_t UploadSampleLength = 30000000;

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
    row.song = row.there && songs.size() == 1 && !MyMusic::IsDirectory(row.path);
    row.share = ButtonState(x + 8, y, 30, 28);
    row.sample = ButtonState(x + 46, y, 66, 28);
    row.open = ButtonState(x + 120, y, 66, 28);
    row.folder = ButtonState(x + 194, y, 66, 28);
    row.remove = ButtonState(x + 268, y, 66, 28);
    row.cancel = row.remove;
    row.can_cancel = m_entries[i].Active() && ScoreImport::CanCancel(m_entries[i].id);
    m_rows.push_back(row);
  }
  m_focus.Fit(static_cast<int>(m_rows.size()));
}

vector<UploadsState::Action> UploadsState::Actions(size_t i) const {
  const Row &row = m_rows[i];
  const Uploads::Entry &entry = m_entries[static_cast<size_t>(m_page) * RowsPerPage() + i];
  vector<Action> actions;
  if (row.can_cancel)
    actions.push_back(ActCancel);
  else if (row.there) {
    if (row.song)
      actions.push_back(ActSample);
    actions.push_back(ActOpen);
    actions.push_back(ActFolder);
  }
  if (!entry.Active())
    actions.push_back(ActRemove);
  return actions;
}

ButtonState &UploadsState::Button(Row &row, Action action) {
  switch (action) {
  case ActSample: return row.sample;
  case ActOpen:   return row.open;
  case ActFolder: return row.folder;
  case ActCancel: return row.cancel;
  default:        return row.remove;
  }
}

const ButtonState &UploadsState::Button(const Row &row, Action action) {
  return Button(const_cast<Row &>(row), action);
}

void UploadsState::Resize() {
  m_back = Layout::BottomLeft(0, GetStateHeight());
  m_home_button.PlaceAtBottom(GetStateHeight());
  m_clear = Layout::BottomLeft(1, GetStateHeight());
  m_next = Layout::BottomRight(0, GetStateWidth(), GetStateHeight());
  m_prev = Layout::BottomRight(1, GetStateWidth(), GetStateHeight());
  PlaceRows();
}

void UploadsState::OpenSong(const string &path) {
  if (Midi *midi = SongLibState::ReadSong(path)) {
    SongLibState::UseSong(m_state, midi, path);
    ChangeState(new TrackSelectionState(m_state));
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
  if (MyMusic::HasDrops() || (!m_removing && IsKeyPressed(KeyEscape)) || (!m_removing && (IsKeyPressed(KeyBackward) || m_back.hit))) {
    ChangeState(new SongLibState(m_state));
    return;
  }

  PlaySample(static_cast<microseconds_t>(GetDeltaMicroseconds()));

  // Sending a song, or one that came: over everything else
  // Escape closing it isn't also Escape leaving here
  const bool sharing = m_share.IsOpen();
  m_share.Update(mouse, GetStateWidth(), GetStateHeight(), IsKeyPressed(KeyEnter), IsKeyPressed(KeyEscape));
  string opened;
  if (m_share.TakeOpened(opened)) {
    OpenSong(opened);
    return;
  }
  if (m_share.IsOpen() || (sharing && IsKeyPressed(KeyEscape)))
    return;

  if (m_version != Uploads::Version())
    Refresh();

  if (m_removing) {
    UpdateRemoval(mouse);
    return;
  }

  // Asked again, as it can't be undone
  if (m_clear.hit && !m_entries.empty()) {
    if (m_sure)
      Uploads::Clear();
    m_sure = !m_sure;
  }
  else if (mouse.released.left)
    m_sure = false;

  int turn = (IsKeyPressed(KeyRight) || m_next.hit ? 1 : 0) - (IsKeyPressed(KeyLeft) || m_prev.hit ? 1 : 0);

  // Up and Down choose a row, also on the next page, Tab its buttons
  const int rows = static_cast<int>(m_rows.size());
  if (IsKeyPressed(KeyDown) || IsKeyPressed(KeyUp))
    turn = m_focus.MoveRow(IsKeyPressed(KeyDown) ? 1 : -1, rows, m_page > 0, m_page + 1 < PageCount());
  const int tab = IsKeyPressed(KeyTab) ? 1 : IsKeyPressed(KeyBackTab) ? -1 : 0;
  if (tab && rows > 0)
    m_focus.MoveAction(tab, static_cast<int>(Actions(static_cast<size_t>(max(0, m_focus.row))).size()), rows);

  if (turn) {
    StopSample();
    m_page += turn;
    PlaceRows();
  }

  for (size_t i = 0; i < m_rows.size(); ++i) {
    Row &row = m_rows[i];
    const string id = m_entries[static_cast<size_t>(m_page) * RowsPerPage() + i].id;
    row.can_cancel = row.can_cancel && ScoreImport::CanCancel(id);
    row.cancel.Update(mouse);
    row.sample.Update(mouse);
    row.share.Update(mouse);
    row.open.Update(mouse);
    row.folder.Update(mouse);
    row.remove.Update(mouse);

    // Enter presses the chosen button
    if (IsKeyPressed(KeyEnter) && m_focus.IsRow(static_cast<int>(i))) {
      const vector<Action> actions = Actions(i);
      if (!actions.empty())
        Button(row, actions[min<size_t>(m_focus.action, actions.size() - 1)]).hit = true;
    }

    if (row.can_cancel && row.cancel.hit) {
      ScoreImport::Cancel(id);
      Refresh();
      return;
    }
    const Uploads::Entry entry = m_entries[static_cast<size_t>(m_page) * RowsPerPage() + i];
    if (!entry.Active() && row.remove.hit) {
      AskRemove(entry);
      return;
    }
    if (!row.there)
      continue;

    if (row.song && row.share.hit && SharePanel::CanShare()) {
      StopSample();
      m_share.Open(row.path, MyMusic::NameOf(row.path));
      return;
    }
    if (row.song && row.sample.hit) {
      // A copy, since the rows may be made again
      const string path = row.path;
      if (m_sample && m_sample_path == path)
        StopSample();
      else
        StartSample(path);
      return;
    }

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

void UploadsState::StartSample(const string &path) {
  StopSample();
  m_message = "";

  // Nothing chose an output yet, if no song was opened
  if (!m_state.midi_out) {
    MidiCommOut::UpdateDeviceList();
    m_state.midi_out = Devices::OpenLastOutput();
  }
  if (!m_state.midi_out) {
    m_message = "Open a song to choose a sound output";
    return;
  }
  BeginSample(path);
}

// With or without an output
void UploadsState::BeginSample(const string &path) {
  try {
    m_sample.reset(new Midi(Midi::ReadFromFile(path)));
  }
  catch (const MidiError &) {
    m_message = "This song can't be read";
    return;
  }

  const microseconds_t LeadIn = 250000;
  m_sample->Reset(LeadIn, LeadIn);
  m_sample_path = path;
  m_sample_left = UploadSampleLength + LeadIn;
}

void UploadsState::PlaySample(microseconds_t delta) {
  if (!m_sample)
    return;

  // Not beyond its end, also after a long frame
  delta = min(delta, m_sample_left);
  for (const auto &e : m_sample->Update(delta)) {
    MidiEvent ev = e.second;
    if (ev.Type() == MidiEventType_NoteOn)
      ev.SetVelocity(VolumeSlider::Velocity(ev.NoteVelocity(), m_state.base_volume));
    if (m_state.midi_out)
      m_state.midi_out->Write(ev);
  }

  m_sample_left -= delta;
  if (m_sample_left <= 0 || m_sample->IsSongOver())
    StopSample();
}

void UploadsState::StopSample() {
  if (!m_sample)
    return;

  m_sample.reset();
  m_sample_path = "";
  if (m_state.midi_out)
    m_state.midi_out->Reset();
}

void UploadsState::AskRemove(const Uploads::Entry &entry) {
  StopSample();
  m_message = "";
  // Its song is another one now: only the entry goes
  if (Uploads::Replaced(entry)) {
    Uploads::Remove(entry.id);
    m_message = "Forgot it. Its song was replaced by a newer one, which stays.";
    Refresh();
    return;
  }
  // Exactly its songs, and never the folder around them
  vector<string> paths;
  for (const string &song : entry.songs)
    paths.push_back(MyMusic::Path() + "/" + song);
  m_plan = SongRemoval::Find(paths, UserSetting::Get(SONG_LIB_PATH_KEY, DataPaths::Music()));
  if (m_plan.Empty()) {
    // Nothing is there to lose
    Uploads::Remove(entry.id);
    Refresh();
    return;
  }
  m_remove_id = entry.id;
  m_remove_name = entry.songs.size() == 1 ? MyMusic::NameOf(paths[0]) : entry.source;
  m_removing = true;
  m_sure = false;
}

void UploadsState::UpdateRemoval(const MouseInfo &mouse) {
  m_remove_yes = ButtonState(40, GetStateHeight() - 60, 140, 34);
  m_remove_no = ButtonState(GetStateWidth() - 40 - 140, GetStateHeight() - 60, 140, 34);
  m_remove_yes.Update(mouse);
  m_remove_no.Update(mouse);

  // Enter does nothing, as it can't all be undone
  if (IsKeyPressed(KeyEscape) || m_remove_no.hit) {
    m_removing = false;
    return;
  }
  if (!m_remove_yes.hit)
    return;

  m_removing = false;
  // Songs that are being added may go there
  const bool folder = any_of(m_plan.files.begin(), m_plan.files.end(), [](const string &f) { return MyMusic::IsDirectory(f); });
  if (folder && ScoreImport::IsBusy()) {
    m_message = "Folders can be deleted once everything is added.";
    return;
  }

  m_message = SongRemoval::Apply(m_plan);
  if (!g_file_test(m_plan.files[0].c_str(), G_FILE_TEST_EXISTS)) {
    Uploads::Remove(m_remove_id);
    // Nothing goes on with a song that's gone
    if (m_state.midi && find(m_plan.songs.begin(), m_plan.songs.end(), m_state.song_path) != m_plan.songs.end()) {
      delete m_state.midi;
      m_state.midi = 0;
      m_state.track_properties.clear();
      m_state.section = Section();
      m_state.song_title = m_state.song_path = m_state.song_drill = "";
    }
    if (m_message.empty())
      m_message = m_remove_name + " was deleted.";
  }
  Refresh();
}

void UploadsState::DrawRemoval(Renderer &renderer) const {
  const int left = 40, width = GetStateWidth() - 2 * left;
  int y = 84;
  const auto write = [&](const string &text, int x, int size, bool gray, int step) {
    const string fitted = Layout::Fit(text, width - (x - left), size, 10);
    TextWriter w(x, y, renderer, false, size);
    if (gray) w << Text(fitted, Gray);
    else w << fitted;
    y += step;
  };

  write("Delete " + m_remove_name + "?", left, 22, false, 44);
  write("These go to the trash:", left, 16, false, 26);
  const string music = MyMusic::Path() + "/";
  const size_t shown = min<size_t>(m_plan.files.size(), 6);
  for (size_t i = 0; i < shown; ++i) {
    const string &f = m_plan.files[i];
    string text = f.compare(0, music.size(), music) == 0 ? f.substr(music.size()) : f;
    if (MyMusic::IsDirectory(f)) {
      const size_t count = count_if(m_plan.songs.begin(), m_plan.songs.end(),
                                    [&](const string &s) { return s.compare(0, f.size() + 1, f + "/") == 0; });
      text += STRING(" (the whole folder, with " << count << (count == 1 ? " song)" : " songs)"));
    }
    write(text, left + 16, 15, true, 22);
  }
  if (m_plan.files.size() > shown)
    write(STRING("and " << m_plan.files.size() - shown << " more"), left + 16, 15, true, 22);
  y += 14;

  if (!m_plan.ids.empty()) {
    write("This is forgotten for good, for all profiles:", left, 16, false, 26);
    if (m_plan.attempts > 0) {
      write(STRING("Its practice: " << m_plan.attempts << (m_plan.attempts == 1 ? " try, " : " tries, ") <<
                   (m_plan.practice_us + 30000000) / 60000000 << " min"), left + 16, 15, true, 22);
      write("That no longer counts in Progress, also for days in a row.", left + 16, 15, true, 22);
    }
    write("Its section, and how its tracks are played", left + 16, 15, true, 36);
  }
  if (!m_plan.copies.empty()) {
    const string &copy = m_plan.copies[0];
    write("What is known of it stays where another song has the same notes:", left, 16, false, 26);
    write(MyMusic::NameOf(copy) + (m_plan.copies.size() > 1 ? STRING(" and " << m_plan.copies.size() - 1 << " more") : ""),
          left + 16, 15, true, 22);
  }

  Layout::DrawTextButton(renderer, m_remove_yes, "Delete");
  Layout::DrawTextButton(renderer, m_remove_no, "Keep it");
}

void UploadsState::Draw(Renderer &renderer) const {
  renderer.ForceTexture(0);
  renderer.SetColor(White);

  Header::Draw(renderer, GetTexture(TitleLogo, true), GetTexture(TitleIcon, true), GetStateWidth());
  m_home_button.Draw(renderer);
  m_fullscreen.Draw(renderer);
  if (m_removing) {
    DrawRemoval(renderer);
    return;
  }
  Layout::DrawTitle(renderer, "Uploads");
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), Layout::ScreenMarginY);
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), GetStateHeight() - Layout::ScreenMarginY);

  const int left = Layout::ScreenMarginX, right = GetStateWidth() - left - ButtonsWidth;
  const int name_x = left + 116, status_x = max(name_x + 120, right - 150);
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
    write(when, left, y + 8, 110, 15, true);
    write(e.source, name_x, y + 5, status_x - name_x - 10, 18, false);
    write(Uploads::Name(e.status), status_x, y + 6, right - status_x, 16, false);

    string second = e.note;
    if (!e.songs.empty() && !row.there)
      second = "It was deleted, or moved by something else" + string(second.empty() ? "" : ". ") + second;
    else if (e.songs.size() == 1)
      second = e.songs[0] + (row.info.empty() ? "" : " (" + row.info + ")") + (second.empty() ? "" : ".  " + second);
    else if (!row.info.empty())
      second = row.info + (second.empty() ? "" : ".  " + second);
    const string origin = Uploads::OriginText(e);
    if (!origin.empty())
      second = origin + (second.empty() ? "" : ".  " + second);
    // Below the buttons, so there's room up to the side
    write(second, name_x, y + 35, GetStateWidth() - left - name_x, 15, true);

    if (!e.Active())
      Layout::DrawTextButton(renderer, row.remove, "Delete");
    if (row.can_cancel)
      Layout::DrawTextButton(renderer, row.cancel, "Cancel");
    else if (row.there) {
      if (row.song) {
        const bool playing = m_sample && m_sample_path == row.path;
        Layout::DrawTextButton(renderer, row.sample, playing ? "Stop" : "Sample", playing);
        if (SharePanel::CanShare())
          Layout::DrawIconButton(renderer, row.share, Layout::IconShare, "");
      }
      Layout::DrawTextButton(renderer, row.open, "Open");
      Layout::DrawTextButton(renderer, row.folder, "Folder");
    }

    // Chosen with the keys
    if (m_focus.IsRow(static_cast<int>(i))) {
      Layout::DrawFocus(renderer, left - 6, y, GetStateWidth() - 2 * left + 12, RowHeight - 2);
      const vector<Action> actions = Actions(i);
      if (!actions.empty()) {
        const ButtonState &b = Button(row, actions[min<size_t>(m_focus.action, actions.size() - 1)]);
        Layout::DrawFocus(renderer, b.x - 3, b.y - 3, b.w + 6, b.h + 6, 3);
      }
    }
  }

  if (m_entries.empty()) {
    TextWriter empty(GetStateWidth() / 2, GetStateHeight() / 2, renderer, true, Layout::ButtonFontSize);
    empty << "Nothing was added yet.";
  }

  Layout::DrawIconButton(renderer, m_back, Layout::IconBack, "Back");
  Layout::DrawTextButton(renderer, m_clear, m_sure ? "Really?" : "Clear list", m_sure, !m_entries.empty());
  if (PageCount() > 1) {
    Layout::DrawIconButton(renderer, m_prev, Layout::IconPrevious, "Previous", false, m_page > 0);
    Layout::DrawIconButton(renderer, m_next, Layout::IconNext, "Next", false, m_page + 1 < PageCount());
  }
  if (!m_sure && !m_message.empty()) {
    const int x = m_clear.x + m_clear.w + 14;
    int size = 15;
    const string fitted = Layout::Fit(m_message, (PageCount() > 1 ? m_prev.x : GetStateWidth()) - x - 14, size, 10);
    TextWriter text(x, m_clear.y + 8, renderer, false, size);
    text << fitted;
  }
  if (m_sure) {
    TextWriter sure(m_clear.x + m_clear.w + 14, m_clear.y + 8, renderer, false, 15);
    sure << Text("The songs stay.", Gray);
  }
  m_share.Draw(renderer, GetStateWidth(), GetStateHeight());
}
