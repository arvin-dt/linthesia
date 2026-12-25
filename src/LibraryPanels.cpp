// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "LibraryPanels.h"
#include "AudioScan.h"
#include "AudioSources.h"
#include "FileSelector.h"
#include "FreePlayState.h"
#include "PhotoScan.h"
#include "ProfilePanel.h"
#include "Playlists.h"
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
  m_cover_easy = ButtonState(Left, 358, 190, 38);
  m_cancel = ButtonState(width - Left - 110, height - 60, 110, 34);
  for (ButtonState *b : { &m_piano, &m_cover, &m_cover_easy, &m_cancel })
    b->Update(mouse);
  return m_piano.hit ? Piano : m_cover.hit ? Cover : m_cover_easy.hit ? CoverEasy : m_cancel.hit ? Cancel : None;
}

MyMusic::Result AudioPanel::Answered(MyMusic::Result result, Answer answer) {
  vector<MyMusic::Score> kept;
  for (MyMusic::Score &s : result.scores)
    if (!s.audio || answer != Cancel) {
      s.cover = s.audio && (answer == Cover || answer == CoverEasy);
      s.easy = s.audio && answer == CoverEasy;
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
  Layout::DrawTextButton(renderer, m_cover_easy, "Cover and simpler one");
  write("Also a version with only the melody and a bass note on the beats.", x, 360, 16, false);
  write("Any song can get a simpler version later too: Simpler, below hard ones.", x, 384, 15, true);
  Layout::DrawTextButton(renderer, m_cancel, "Not now");
}

// ---- Songs dropped again ----

void SongPanel::Open(const vector<string> &dropped) {
  songs = dropped;
  m_recordings = 0;
  for (const string &s : songs)
    m_recordings += !MyMusic::RecordingPath(s).empty();
}

SongPanel::Answer SongPanel::Update(const MouseInfo &mouse, int width, int height) {
  m_cancel = ButtonState(width - Left - 110, height - 60, 110, 34);
  m_cancel.Update(mouse);
  const bool program = !AudioScan::Program().empty();

  if (m_matching) {
    m_file = ButtonState(Left, 158, 190, 38);
    m_record = ButtonState(Left, 228, 190, 38);
    m_link = ButtonState(Left, 298, 190, 38);
    m_kept = ButtonState(Left, 368, 190, 38);
    for (ButtonState *b : { &m_file, &m_record, &m_link })
      b->Update(mouse);
    const bool kept = !MyMusic::RecordingPath(songs[0]).empty();
    if (kept)
      m_kept.Update(mouse);
    return m_file.hit ? MatchFile : m_record.hit ? MatchRecord : m_link.hit ? MatchLink : kept && m_kept.hit ? MatchKept
         : m_cancel.hit ? Cancel : None;
  }

  m_simpler = ButtonState(Left, 158, 190, 38);
  m_fuller = ButtonState(Left, 228, 190, 38);
  m_piano = ButtonState(Left, 298, 190, 38);
  m_match = ButtonState(Left, 368, 190, 38);
  m_simpler.Update(mouse);
  m_fuller.Update(mouse);
  const bool piano = m_recordings > 0 && program;
  if (piano)
    m_piano.Update(mouse);
  if (program)
    m_match.Update(mouse);
  return m_simpler.hit ? Simpler : m_fuller.hit ? Fuller : piano && m_piano.hit ? Piano : program && m_match.hit ? Match : m_cancel.hit ? Cancel : None;
}

MyMusic::Result SongPanel::Recordings() const {
  MyMusic::Result result;
  for (const string &song : songs) {
    MyMusic::Score s;
    if (!MyMusic::RecordingOf(song, s))
      continue;
    // Read as a piano, by the name of the recording
    s.name = MyMusic::NameOf(s.source);
    s.folder = song.substr(0, song.find_last_of('/'));
    if (none_of(result.scores.begin(), result.scores.end(), [&](const MyMusic::Score &o) { return o.source == s.source; }))
      result.scores.push_back(s);
  }
  return result;
}

static void WriteAt(Renderer &renderer, int width, const string &text, int x, int y, int size, bool gray) {
  const string fitted = Layout::Fit(text, width - x - Left, size, 10);
  TextWriter w(x, y, renderer, false, size);
  if (gray) w << Text(fitted, Gray);
  else w << fitted;
}

void SongPanel::Draw(Renderer &renderer, int width, int) const {
  const int x = Left + 210;
  const bool program = !AudioScan::Program().empty();
  if (m_matching) {
    WriteAt(renderer, width, "Where is the recording of it?", Left, 84, 22, false);
    WriteAt(renderer, width, MyMusic::NameOf(songs[0]) + ". Drop it onto the window, or:", Left, 118, 15, true);
    Layout::DrawTextButton(renderer, m_file, "Choose a file");
    WriteAt(renderer, width, "A recording of it: mp3, wav, flac or ogg.", x, 170, 16, false);
    Layout::DrawTextButton(renderer, m_record, "Record it");
    WriteAt(renderer, width, "What the computer plays, or a microphone, while it's played.", x, 240, 16, false);
    Layout::DrawTextButton(renderer, m_link, "From a link");
    WriteAt(renderer, width, "A page with it, such as a video of it being played.", x, 310, 16, false);
    const string kept = MyMusic::RecordingPath(songs[0]);
    Layout::DrawTextButton(renderer, m_kept, "Its recording", false, !kept.empty());
    WriteAt(renderer, width, kept.empty() ? "None was kept beside it." : "The one beside it: " + kept.substr(kept.find_last_of('/') + 1),
            x, 380, 16, kept.empty());
    Layout::DrawTextButton(renderer, m_cancel, "Not now");
    return;
  }

  string names;
  for (size_t i = 0; i < songs.size() && i < 3; ++i)
    names += (names.empty() ? "" : ", ") + MyMusic::NameOf(songs[i]);
  WriteAt(renderer, width, songs.size() == 1 ? "It's in My Music already. What should be made of it?"
                                            : STRING("These " << songs.size() << " are in My Music already. What should be made of them?"),
          Left, 84, 22, false);
  WriteAt(renderer, width, names + (songs.size() > 3 ? ", ..." : ""), Left, 118, 15, true);

  Layout::DrawTextButton(renderer, m_simpler, "Simpler version");
  WriteAt(renderer, width, "The melody in the right hand, a bass note on the beats in the left.", x, 160, 16, false);
  WriteAt(renderer, width, "Made right away, beside it, as Simpler below hard songs does.", x, 184, 15, true);

  Layout::DrawTextButton(renderer, m_fuller, "Fuller version");
  WriteAt(renderer, width, "All of it, with chords under the melody and fuller bass notes.", x, 230, 16, false);
  WriteAt(renderer, width, "Made right away, beside it, as Fuller below other songs does.", x, 254, 15, true);

  Layout::DrawTextButton(renderer, m_piano, "Read as a piano", false, m_recordings > 0 && program);
  WriteAt(renderer, width, "Reads its recording again with Transkun, as exactly as it's heard.", x, 300, 16, false);
  const string why = m_recordings == 0 ? "Its recording wasn't kept: drop the recording itself, and choose Only a piano."
                   : !program ? "linthesia-audio is needed. See Audio in Help."
                   : m_recordings < static_cast<int>(songs.size()) ? STRING(m_recordings << " of them have their recording. Takes one to three times as long.")
                   : "Takes one to three times as long as the recording.";
  WriteAt(renderer, width, why, x, 324, 15, true);

  Layout::DrawTextButton(renderer, m_match, "Match a recording", false, program);
  WriteAt(renderer, width, "Its notes and bars, with the timing and loudness of someone playing it.", x, 370, 16, false);
  WriteAt(renderer, width, program ? (songs.size() > 1 ? "Of the first one. Notes misread from sheet music are corrected to what's heard."
                                                       : "Notes misread from sheet music are corrected to what's heard.")
                                   : "linthesia-audio is needed. See Audio in Help.", x, 394, 15, true);
  Layout::DrawTextButton(renderer, m_cancel, "Not now");
}

// ---- Recording ----

void RecordPanel::Open() {
  AudioCapture::Refresh();
  m_open = true;
  m_message = m_path = "";
}

void RecordPanel::Close() {
  AudioCapture::Cancel();
  m_open = false;
}

static string Clock(double seconds) {
  const int s = static_cast<int>(seconds);
  return STRING(s / 60 << ":" << (s % 60 < 10 ? "0" : "") << s % 60);
}

RecordPanel::Answer RecordPanel::Update(const MouseInfo &mouse, bool escape, int width, int height) {
  m_playback = ButtonState(Left, 158, 190, 38);
  m_microphone = ButtonState(Left, 258, 190, 38);
  m_stop = ButtonState(Left, 158, 190, 38);
  m_cancel = ButtonState(width - Left - 110, height - 60, 110, 34);
  m_cancel.Update(mouse);
  if (escape || m_cancel.hit) {
    Close();
    return Cancel;
  }

  // Once the file is made
  string path, why;
  if (AudioCapture::Take(path, why)) {
    m_message = why;
    if (path.empty())
      return None;
    m_path = path;
    m_open = false;
    return Recorded;
  }

  if (AudioCapture::IsBusy()) {
    if (AudioCapture::IsRecording()) {
      m_stop.Update(mouse);
      if (m_stop.hit)
        AudioCapture::Stop();
    }
    return None;
  }

  m_playback.Update(mouse);
  m_microphone.Update(mouse);
  if (!m_playback.hit && !m_microphone.hit)
    return None;

  const string music = MyMusic::Path();
  if (music.empty()) {
    m_message = "The music folder can't be used.";
    return None;
  }
  char date[32];
  const time_t now = time(0);
  strftime(date, sizeof(date), "%Y-%m-%d %H.%M.%S", localtime(&now));
  m_message = AudioCapture::Start(m_playback.hit ? AudioCapture::Playback : AudioCapture::Microphone, music,
                                  STRING("Recorded " << date));
  return None;
}

void RecordPanel::Draw(Renderer &renderer, int width, int height) const {
  const int x = Left + 210;
  if (AudioCapture::IsBusy()) {
    const bool recording = AudioCapture::IsRecording();
    WriteAt(renderer, width, recording ? "Recording... " + Clock(AudioCapture::Seconds()) : string("Saving the recording..."),
            Left, 84, 22, false);
    WriteAt(renderer, width, STRING("With " << AudioCapture::Tool() << ". It stops by itself after " << AudioCapture::MaxSeconds / 60 << " minutes."),
            Left, 118, 15, true);
    if (recording) {
      Layout::DrawTextButton(renderer, m_stop, "Stop and read it");
      const double silence = AudioCapture::Silence();
      const string status = !AudioCapture::Heard() ? "Waiting for the song. Take your time to start it."
                          : silence >= 1 ? STRING("Quiet for " << static_cast<int>(silence) << " of " << AudioCapture::SilentSeconds << " seconds")
                          : string("Hearing it.");
      WriteAt(renderer, width, status, x, 160, 16, false);
      WriteAt(renderer, width, STRING("It stops by itself " << AudioCapture::SilentSeconds << " seconds after the song ends, "
                                      "and the silence before and after it is cut."), x, 184, 15, true);
    }
    Layout::DrawTextButton(renderer, m_cancel, "Cancel");
  }
  else {
    WriteAt(renderer, width, "What should be recorded?", Left, 84, 22, false);
    WriteAt(renderer, width, "A song is read from what is heard, once it's stopped.", Left, 118, 15, true);

    const vector<string> playback = AudioCapture::Tools(AudioCapture::Playback);
    const vector<string> microphone = AudioCapture::Tools(AudioCapture::Microphone);
    const auto tools = [](const vector<string> &names) {
      string others;
      for (size_t i = 1; i < names.size(); ++i)
        others += (others.empty() ? "" : ", ") + names[i];
      return "With " + names[0] + (others.empty() ? "." : ", or if that can't: " + others + ".");
    };
    Layout::DrawTextButton(renderer, m_playback, "What this plays", false, !playback.empty());
    WriteAt(renderer, width, "What the computer plays, such as a song in a web browser.", x, 160, 16, false);
    WriteAt(renderer, width, playback.empty() ? AudioCapture::Missing(AudioCapture::Playback) : tools(playback), x, 184, 15, true);
    Layout::DrawTextButton(renderer, m_microphone, "A microphone", false, !microphone.empty());
    WriteAt(renderer, width, "What the microphone hears, such as a piano in the room.", x, 260, 16, false);
    WriteAt(renderer, width, microphone.empty() ? AudioCapture::Missing(AudioCapture::Microphone) : tools(microphone), x, 284, 15, true);
    Layout::DrawTextButton(renderer, m_cancel, "Not now");
  }
  WriteAt(renderer, width, m_message, Left, height - 92, 14, false);
}

// ---- Links ----

const static size_t MaxLinkLength = 500;

void LinkPanel::Open() {
  m_open = true;
  m_message = m_path = "";
  Begin();
}

void LinkPanel::Begin() {
  // What was copied, if it's a link
  string copied;
  if (char *text = SDL_GetClipboardText()) {
    copied = text;
    SDL_free(text);
  }
  TextInput::Begin(AudioLink::IsLink(copied) && copied.size() <= MaxLinkLength ? copied : "", MaxLinkLength, true);
  m_typing = true;
}

void LinkPanel::Close() {
  if (m_typing)
    TextInput::End();
  m_typing = false;
  AudioLink::Cancel();
  m_open = false;
}

LinkPanel::Answer LinkPanel::Update(const MouseInfo &mouse, bool enter, bool escape, int width, int height) {
  m_take = ButtonState(width / 2 - 120, height / 2 + 30, 110, 32);
  m_cancel = ButtonState(width / 2 + 10, height / 2 + 30, 110, 32);
  m_cancel.Update(mouse);

  string path, why;
  if (AudioLink::Take(path, why)) {
    if (!path.empty()) {
      m_path = path;
      m_open = false;
      return Taken;
    }
    m_message = why;
    Begin();
  }

  if (escape || m_cancel.hit) {
    Close();
    return Cancel;
  }
  if (AudioLink::IsBusy())
    return None;

  m_take.Update(mouse);
  if (!enter && !m_take.hit)
    return None;

  const string url = TextInput::Text();
  const string music = MyMusic::Path();
  if (AudioLink::Program().empty())
    m_message = AudioLink::Missing() + " is needed. See Links in Help.";
  else if (!AudioLink::IsLink(url))
    m_message = "That isn't a link. It begins with https://";
  else if (music.empty())
    m_message = "The music folder can't be used.";
  else if (AudioLink::Start(url, music)) {
    m_message = "";
    TextInput::End();
    m_typing = false;
  }
  return None;
}

void LinkPanel::Draw(Renderer &renderer, int width, int height) const {
  const int y = height / 2;
  TextWriter title(width / 2, y - 120, renderer, true, 16);
  title << "The link of a page with a song";
  TextWriter hint(width / 2, y - 94, renderer, true, 13);
  hint << Text("Its sound is taken with yt-dlp, and then read like a dropped recording. Only what you may download.", Gray);

  const ButtonState box(width / 2 - 280, y - 50, 560, 40);
  int size = 14;
  if (AudioLink::IsBusy()) {
    TextWriter busy(width / 2, y - 40, renderer, true, 16);
    busy << STRING("Taking the sound... " << AudioLink::Percent() << " %");
  }
  else {
    Layout::DrawButtonBox(renderer, box, TextInput::IsSelected());
    const string text = Layout::Fit(TextInput::Text() + (TextInput::IsSelected() ? "" : "_"), box.w - 20, size, 10);
    TextWriter link(width / 2, y - 30 - size * 2 / 3, renderer, true, size);
    link << text;
    Layout::DrawTextButton(renderer, m_take, "Add");
  }
  Layout::DrawTextButton(renderer, m_cancel, "Cancel");

  const string missing = AudioLink::Missing();
  TextWriter message(width / 2, y + 76, renderer, true, 14);
  message << (!m_message.empty() ? m_message
              : !missing.empty() ? missing + " is needed: make links, in the source of the game. Ctrl+V pastes."
              : "Ctrl+V pastes.");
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
  Playlists::Renamed(m_from, m_to);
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

void PlaylistPanel::Open(const string &song) {
  m_song = song;
  m_added = m_error = "";
  m_names = Playlists::Names();
  m_has.clear();
  for (const string &name : m_names)
    m_has.push_back(Playlists::Contains(name, song));
  TextInput::Begin("", 40);
}

void PlaylistPanel::Close() {
  if (IsOpen())
    TextInput::End();
  m_song = "";
}

bool PlaylistPanel::Add(const string &name) {
  m_error = Playlists::Check(name);
  if (!m_error.empty() || !Playlists::Add(name, m_song))
    return false;
  m_added = name;
  Close();
  return true;
}

bool PlaylistPanel::Update(const MouseInfo &mouse, bool enter, bool escape, int width, int height) {
  const int y = height / 2;
  m_rows.clear();
  for (size_t i = 0; i < m_names.size() && i < MaxRows; ++i)
    m_rows.push_back(ButtonState(width / 2 + (i % 2 ? 10 : -280), y - 130 + static_cast<int>(i / 2) * 40, 270, 32));
  m_ok = ButtonState(width / 2 - 120, y + 60, 110, 32);
  m_cancel = ButtonState(width / 2 + 10, y + 60, 110, 32);

  m_ok.Update(mouse);
  m_cancel.Update(mouse);
  for (ButtonState &row : m_rows)
    row.Update(mouse);

  if (escape || m_cancel.hit) {
    Close();
    return false;
  }
  for (size_t i = 0; i < m_rows.size(); ++i)
    if (m_rows[i].hit && !m_has[i])
      return Add(m_names[i]);
  return (enter || m_ok.hit) && Add(TextInput::Text());
}

void PlaylistPanel::Draw(Renderer &renderer, int width, int height) const {
  const int y = height / 2;
  int size = 16;
  TextWriter title(width / 2, y - 175, renderer, true, size);
  title << Layout::Fit("Add " + FileSelector::TrimFilename(m_song) + " to a playlist", 560, size, 12);

  if (m_rows.empty()) {
    TextWriter none(width / 2, y - 100, renderer, true, 14);
    none << Text("There are no playlists yet. Name the first one.", Gray);
  }
  for (size_t i = 0; i < m_rows.size(); ++i) {
    int fit = 14;
    Layout::DrawTextButton(renderer, m_rows[i], Layout::Fit(m_names[i] + (m_has[i] ? " (has it)" : ""), m_rows[i].w - 12, fit, 10),
                           false, !m_has[i]);
  }

  TextWriter label(width / 2 - 280, y + 2 - 22, renderer, false, 14);
  label << Text(m_names.size() > MaxRows ? "A new one, or the name of another:" : "Or a new one:", Gray);
  const ButtonState box(width / 2 - 280, y + 2, 560, 40);
  Layout::DrawButtonBox(renderer, box);
  int box_size = 16;
  const string text = Layout::Fit(TextInput::Text() + "_", box.w - 20, box_size, 10);
  TextWriter name(width / 2, y + 22 - box_size * 2 / 3, renderer, true, box_size);
  name << text;

  Layout::DrawTextButton(renderer, m_ok, "Add");
  Layout::DrawTextButton(renderer, m_cancel, "Cancel");
  TextWriter error(width / 2, y + 106, renderer, true, 14);
  error << m_error;
}
