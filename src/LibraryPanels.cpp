// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "LibraryPanels.h"
#include "AudioScan.h"
#include "FileSelector.h"
#include "FreePlayState.h"
#include "PhotoScan.h"
#include "ProfilePanel.h"
#include "Progress.h"
#include "SongPaths.h"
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

static bool HasScores(const vector<MyMusic::Score> &scores) {
  return any_of(scores.begin(), scores.end(), [](const MyMusic::Score &s) { return !s.audio; });
}

static bool HasPhotos(const vector<MyMusic::Score> &scores) {
  return any_of(scores.begin(), scores.end(), [](const MyMusic::Score &s) { return s.photo; });
}

static bool HasAudio(const vector<MyMusic::Score> &scores) {
  return any_of(scores.begin(), scores.end(), [](const MyMusic::Score &s) { return s.audio; });
}

bool MissingPanel::IsNeeded(bool scores, bool photos, bool audio) {
  return (scores && SheetMusic::IsMissing()) || (photos && PhotoScan::IsMissing()) || (audio && AudioScan::IsMissing());
}

bool MissingPanel::IsNeeded(const vector<MyMusic::Score> &scores) {
  return IsNeeded(HasScores(scores), HasPhotos(scores), HasAudio(scores));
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

bool MissingPanel::Scores() const { return !m_for_dropped || HasScores(dropped.scores); }
bool MissingPanel::Photos() const { return !m_for_dropped || HasPhotos(dropped.scores); }
bool MissingPanel::Audio() const { return !m_for_dropped || HasAudio(dropped.scores); }

MissingPanel::Answer MissingPanel::Update(const MouseInfo &mouse, int width, int height) {
  m_again = ButtonState(Left, height - 60, 130, 34);
  m_continue = ButtonState(Left + 142, height - 60, 150, 34);
  m_cancel = ButtonState(width - Left - 110, height - 60, 110, 34);
  for (ButtonState *b : { &m_again, &m_continue, &m_cancel })
    b->Update(mouse);

  m_rows.clear();
  m_muse_y = m_homr_y = m_audio_y = 0;
  int y = 150;
  const auto add = [&](const string &command) {
    Row row = { command, ButtonState(width - Left - 80, y - 6, 80, 26), y };
    row.copy.Update(mouse);
    m_rows.push_back(row);
    y += 34;
  };
  // One command does it all, if the source is there
  const bool homr = Photos() && PhotoScan::IsMissing();
  const bool audio = Audio() && AudioScan::IsMissing();
  const bool muse = Scores() && (SheetMusic::IsMissing() || SheetMusic::IsSearching());
  const string make = PhotoScan::MakeCommand(string(homr ? "photos" : muse || !audio ? "sheet-music" : "audio") +
                                             (audio && (homr || muse) ? " audio" : ""));
  m_make = !make.empty();

  if (muse) {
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
  if (audio) {
    m_audio_y = y;
    y += 50;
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
  if (!SheetMusic::IsSearching() && !IsNeeded(Scores(), Photos(), Audio()))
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

  write(m_for_dropped ? "Something is missing to add these" : "Something is missing to add scores, photos and audio", 78, 20, false);
  write(string("MIDI files don't need it. These are free programs by others. ") +
        (m_rows.empty() ? "" : m_make ? "Run this in a terminal:" : "Run these in a terminal, in this order:"), 112, 13, true);

  if (m_muse_y)
    write("MuseScore 4, for scores and photos" + string(SheetMusic::IsSearching() ? " (looking for it...)" : ""), m_muse_y, 15, false);
  if (m_homr_y) {
    write("homr, for photos of sheet music", m_homr_y, 15, false);
    write("About 700 MB. It reads them on this computer, they aren't sent anywhere.", m_homr_y + 22, 13, true);
  }
  if (m_audio_y) {
    write("linthesia-audio, for recordings of a piano", m_audio_y, 15, false);
    write(m_make ? "About 1.2 GB. It reads them on this computer, they aren't sent anywhere."
                 : "About 1.2 GB. It's installed from the source of the game: make audio", m_audio_y + 22, 13, true);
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

AudioPanel::Answer AudioPanel::Update(const MouseInfo &mouse, int width, int height) {
  m_piano = ButtonState(Left, 158, 190, 38);
  m_cover = ButtonState(Left, 258, 190, 38);
  m_cancel = ButtonState(width - Left - 110, height - 60, 110, 34);
  for (ButtonState *b : { &m_piano, &m_cover, &m_cancel })
    b->Update(mouse);
  return m_piano.hit ? Piano : m_cover.hit ? Cover : m_cancel.hit ? Cancel : None;
}

MyMusic::Result AudioPanel::Answered(MyMusic::Result result, Answer answer) {
  vector<MyMusic::Score> kept;
  for (MyMusic::Score &s : result.scores)
    if (!s.audio || answer != Cancel) {
      s.cover = s.audio && answer == Cover;
      kept.push_back(s);
    }
  result.scores = kept;
  return result;
}

void AudioPanel::Draw(Renderer &renderer, int width, int) const {
  const auto write = [&](const string &text, int x, int y, int size, bool gray) {
    const string fitted = Layout::Fit(text, width - x - Left, size, 10);
    TextWriter w(x, y, renderer, false, size);
    if (gray) w << Text(fitted, Gray);
    else w << fitted;
  };

  string names;
  int count = 0;
  for (const MyMusic::Score &s : dropped.scores)
    if (s.audio && ++count <= 3)
      names += (names.empty() ? "" : ", ") + s.name;
  write(count == 1 ? "What is this recording of?" : STRING("What are these " << count << " recordings of?"), Left, 84, 22, false);
  write(names + (count > 3 ? ", ..." : ""), Left, 118, 15, true);

  const int x = Left + 210;
  Layout::DrawTextButton(renderer, m_piano, "Only a piano");
  write("Writes what is played, as exactly as it's heard.", x, 160, 16, false);
  write("Takes one to three times as long as the recording.", x, 184, 15, true);
  Layout::DrawTextButton(renderer, m_cover, "A song: piano cover");
  write("Makes a piano version, of any instruments and voices.", x, 260, 16, false);
  write("Takes two to four times as long. Not for commercial use.", x, 284, 15, true);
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
  SongPaths::Renamed(m_from, m_to);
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
