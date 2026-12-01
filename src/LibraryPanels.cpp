// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "LibraryPanels.h"
#include "FileSelector.h"
#include "FreePlayState.h"
#include "PhotoScan.h"
#include "ProfilePanel.h"
#include "Progress.h"
#include "Renderer.h"
#include "ScoreImport.h"
#include "SheetMusic.h"
#include "TextWriter.h"
#include "Uploads.h"

#include "libmidi/Midi.h"

#include <SDL.h>
#include <algorithm>

using namespace std;

const static int Left = 40;
const static char *MuseCommand = "sudo snap install musescore";

bool MissingPanel::IsNeeded(bool photos) {
  return SheetMusic::IsMissing() || (photos && PhotoScan::IsMissing());
}

void MissingPanel::Open(const MyMusic::Result &result) {
  Open();
  dropped = result;
  m_for_dropped = true;
}

void MissingPanel::Open() {
  dropped = MyMusic::Result();
  m_open = true;
  m_for_dropped = m_looking = false;
  m_copied = m_message = "";
}

bool MissingPanel::Photos() const {
  return !m_for_dropped ||
    any_of(dropped.scores.begin(), dropped.scores.end(), [](const MyMusic::Score &s) { return s.photo; });
}

MissingPanel::Answer MissingPanel::Update(const MouseInfo &mouse, int width, int height) {
  m_again = ButtonState(Left, height - 60, 130, 34);
  m_continue = ButtonState(Left + 142, height - 60, 150, 34);
  m_cancel = ButtonState(width - Left - 110, height - 60, 110, 34);
  for (ButtonState *b : { &m_again, &m_continue, &m_cancel })
    b->Update(mouse);

  m_rows.clear();
  m_muse_y = m_homr_y = 0;
  int y = 150;
  const auto add = [&](const string &command) {
    Row row = { command, ButtonState(width - Left - 80, y - 6, 80, 26), y };
    row.copy.Update(mouse);
    m_rows.push_back(row);
    y += 34;
  };
  // One command does it all, if the source is there
  const bool homr = Photos() && PhotoScan::IsMissing();
  const string make = PhotoScan::MakeCommand(homr ? "photos" : "sheet-music");
  m_make = !make.empty();

  if (SheetMusic::IsMissing() || SheetMusic::IsSearching()) {
    m_muse_y = y;
    y += 30;
    if (!m_make) {
      add(MuseCommand);
      y += 22;
    }
  }
  if (homr) {
    m_homr_y = y;
    y += 50;
    for (const string &c : PhotoScan::Commands())
      if (!m_make)
        add(c);
  }
  if (m_make) {
    y += 16;
    add(make);
  }

  for (const Row &r : m_rows)
    if (r.copy.hit) {
      m_copied = SDL_SetClipboardText(r.command.c_str()) == 0 ? r.command : "";
      m_message = m_copied.empty() ? "It couldn't be copied." : "Copied. Paste it into a terminal (Ctrl+Shift+V) and press Enter.";
    }

  if (m_again.hit) {
    SheetMusic::SearchAgain();
    m_looking = true;
  }
  if (m_looking && !SheetMusic::IsSearching()) {
    m_looking = false;
    m_message = "Still missing. It has to be installed completely first.";
  }
  if (!SheetMusic::IsSearching() && !IsNeeded(Photos()))
    return Continue;
  return m_continue.hit ? Continue : m_cancel.hit ? Cancel : None;
}

void MissingPanel::Draw(Renderer &renderer, int width, int height) const {
  const auto write = [&](const string &text, int y, int size, bool gray) {
    const string fitted = Layout::Fit(text, width - 2 * Left, size, 9);
    TextWriter w(Left, y, renderer, false, size);
    if (gray) w << Text(fitted, Gray);
    else w << fitted;
  };

  write(m_for_dropped ? "Something is missing to add these" : "Something is missing to add scores and photos", 78, 20, false);
  write(string("MIDI files don't need it. These are free programs by others. ") +
        (m_make ? "Run this in a terminal:" : "Run these in a terminal, in this order:"), 112, 13, true);

  if (m_muse_y)
    write("MuseScore 4, for scores and photos" + string(SheetMusic::IsSearching() ? " (looking for it...)" : ""), m_muse_y, 15, false);
  if (m_homr_y) {
    write("homr, for photos of sheet music", m_homr_y, 15, false);
    write("About 700 MB. It reads them on this computer, they aren't sent anywhere.", m_homr_y + 22, 13, true);
  }
  for (const Row &r : m_rows) {
    int size = 13;
    const string fitted = Layout::Fit(r.command, r.copy.x - Left - 12, size, 8);
    TextWriter w(Left, r.y, renderer, false, size);
    w << fitted;
    Layout::DrawTextButton(renderer, r.copy, m_copied == r.command ? "Copied" : "Copy", m_copied == r.command);
  }

  write(m_message, height - 92, 13, false);
  Layout::DrawTextButton(renderer, m_again, "Check again");
  Layout::DrawTextButton(renderer, m_continue, m_for_dropped ? "Continue without" : "Choose files");
  Layout::DrawTextButton(renderer, m_cancel, "Not now");
}

const static size_t MaxNameLength = 80;

void RenamePanel::Open(const string &path) {
  m_path = path;
  m_error = "";
  TextInput::Begin(MyMusic::NameOf(path), MaxNameLength, true);
}

void RenamePanel::Close() {
  if (IsOpen())
    TextInput::End();
  m_path = "";
}

bool RenamePanel::Apply() {
  // Songs that are being added may go there
  if (MyMusic::IsDirectory(m_path) && ScoreImport::IsBusy()) {
    m_error = "Folders can be renamed once everything is added. See Uploads.";
    return false;
  }

  const bool song = !MyMusic::IsDirectory(m_path);
  string to;
  m_error = MyMusic::Rename(m_path, TextInput::Text(), to);
  if (!m_error.empty())
    return false;

  m_from = m_path;
  m_to = to;
  Close();
  if (m_from == m_to)
    return true;

  Uploads::Renamed(m_from, m_to);
  FreePlayState::Renamed(m_from, m_to);
  if (song)
    try {
      // All else that's kept of a song is found by its notes
      Progress::RenameSong(Progress::SongId(Midi::ReadFromFile(m_to).Notes()),
                           FileSelector::TrimFilename(m_from), FileSelector::TrimFilename(m_to));
    }
    catch (...) {
      // It can't be played either
    }
  return true;
}

bool RenamePanel::Update(const MouseInfo &mouse, bool enter, bool escape, int width, int height) {
  m_ok = ButtonState(width / 2 - 120, height / 2 + 30, 110, 32);
  m_cancel = ButtonState(width / 2 + 10, height / 2 + 30, 110, 32);
  m_ok.Update(mouse);
  m_cancel.Update(mouse);

  if (escape || m_cancel.hit) {
    Close();
    return false;
  }
  return (enter || m_ok.hit) && Apply();
}

void RenamePanel::Draw(Renderer &renderer, int width, int height) const {
  const int y = height / 2;
  TextWriter title(width / 2, y - 90, renderer, true, 16);
  title << (MyMusic::IsDirectory(m_path) ? "New name of the folder" : "New name of the song");

  const ButtonState box(width / 2 - 280, y - 50, 560, 40);
  Layout::DrawButtonBox(renderer, box, TextInput::IsSelected());
  int size = 16;
  const string text = Layout::Fit(TextInput::Text() + (TextInput::IsSelected() ? "" : "_"), box.w - 20, size, 10);
  TextWriter name(width / 2, y - 30 - size * 2 / 3, renderer, true, size);
  name << text;

  Layout::DrawTextButton(renderer, m_ok, "Rename");
  Layout::DrawTextButton(renderer, m_cancel, "Cancel");
  TextWriter error(width / 2, y + 76, renderer, true, 14);
  error << m_error;
}
