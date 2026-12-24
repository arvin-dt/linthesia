// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "ScoreImport.h"
#include "AudioScan.h"
#include "Versions.h"
#include "PhotoScan.h"
#include "SheetMusic.h"
#include "StringUtil.h"
#include "Uploads.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <thread>
#include <unistd.h>

#include <glib.h>
#include <glib/gstdio.h>

#include "libmidi/Midi.h"

using namespace std;

namespace ScoreImport {

  const static int ConvertTimeout = 120, SearchTimeout = 30;  // seconds

  struct Shared {
    mutex lock;
    deque<MyMusic::Score> waiting;
    MyMusic::Result result;
    size_t done = 0, total = 0;
    string reading;          // the upload of the recording that's being read
    bool cancelled = false;  // that one
    bool busy = false, has_message = false, added = false;
    string message;
  };

  // Never deleted, since a thread may be running when the game ends
  static Shared &State() {
    static Shared *state = new Shared;
    return *state;
  }

  // With the lock
  static void Say(const string &message) {
    State().message = message;
    State().has_message = true;
  }

  static bool HasNotes(const string &path) {
    try {
      return !Midi::ReadFromFile(path).Notes().empty();
    }
    catch (...) {
      return false;
    }
  }

  // It may be looked for since the game started
  static string FindProgram() {
    const auto end = chrono::steady_clock::now() + chrono::seconds(SearchTimeout);
    SheetMusic::Available();
    while (SheetMusic::IsSearching() && chrono::steady_clock::now() < end)
      this_thread::sleep_for(chrono::milliseconds(50));
    return SheetMusic::Available() ? SheetMusic::Program() : "";
  }

  // MuseScore may only see folders of the user that aren't hidden. Empty if it can't be used.
  static string Working() {
    const string folder = SheetMusic::Folder(), working = folder + "/Working";
    return folder.empty() || g_mkdir_with_parents(working.c_str(), 0755) != 0 ? "" : working;
  }

  // Adds the song by that name, and returns where it is
  static string ConvertData(const string &program, const string &data, const string &extension, const string &name,
                            const string &folder, MyMusic::Result &result) {
    const string working = Working();
    if (working.empty()) {
      result.failed++;
      return "";
    }

    string added;
    static atomic<int> count(0);
    const string base = STRING(working << "/import" << getpid() << "-" << ++count);
    const string in = base + extension, out = base + ".mid";
    string midi;
    if (g_file_set_contents(in.c_str(), data.data(), static_cast<gssize>(data.size()), 0) &&
        SheetMusic::Run({ program, "-o", out, in }, ConvertTimeout, 0) &&
        HasNotes(out) && MyMusic::ReadMidi(out, midi))
      added = MyMusic::Add(midi, name + ".mid", folder, result);
    else
      result.failed++;

    unlink(in.c_str());
    unlink(out.c_str());
    // Unless something else uses it
    rmdir(working.c_str());
    return added;
  }

  static void Convert(const string &program, const MyMusic::Score &score, MyMusic::Result &result) {
    const string name = score.source.substr(score.source.find_last_of('/') + 1);
    const size_t dot = name.find_last_of('.');
    string data;
    if (MyMusic::ReadScore(score.source, data))
      ConvertData(program, data, StringLower(name.substr(dot)), name.substr(0, dot), score.folder, result);
    else
      result.failed++;
  }

  // The photos, beside the song, to look at and to read again. Those
  // of My Music are there already, and nothing is replaced.
  static void KeepPhotos(const vector<string> &photos, const string &song) {
    const string music = MyMusic::Path(), base = song.substr(0, song.find_last_of('.'));
    for (size_t i = 0; i < photos.size(); ++i) {
      const string &photo = photos[i];
      if (photo.compare(0, music.size() + 1, music + "/") == 0)
        continue;
      const string extension = StringLower(photo.substr(photo.find_last_of('.')));
      const string kept = base + (photos.size() > 1 ? STRING("-" << i + 1) : string()) + extension;
      if (g_file_test(kept.c_str(), G_FILE_TEST_EXISTS))
        continue;
      gchar *contents = 0;
      gsize size = 0;
      if (g_file_get_contents(photo.c_str(), &contents, &size, 0))
        g_file_set_contents(kept.c_str(), contents, static_cast<gssize>(size), 0);
      g_free(contents);
    }
  }

  // Photos are read into MusicXML, which is kept beside the song to be corrected
  static string ConvertPhoto(const string &program, const string &homr, const MyMusic::Score &photo, MyMusic::Result &result) {
    vector<string> photos(1, photo.source);
    photos.insert(photos.end(), photo.pages.begin(), photo.pages.end());

    const string working = Working();
    int count = 0;
    const vector<PhotoScan::Page> pages = working.empty() ? vector<PhotoScan::Page>()
                                                          : PhotoScan::Read(homr, photos, working, count);
    rmdir(working.c_str());

    vector<string> notes;
    const bool joined = pages.size() == 1 && pages[0].number == 0;
    if (count > 1 && !joined && !pages.empty())
      notes.push_back("The pages couldn't be joined");

    int used = 0;
    string first_song;
    for (const PhotoScan::Page &page : pages) {
      if (page.check.Hopeless())
        continue;

      const string title = page.number > 0 ? STRING(photo.name << " page " << page.number) : photo.name;
      const int before = result.added;
      const string xml = PhotoScan::AsPiano(page.xml);
      const string song = ConvertData(program, xml, ".musicxml", title, photo.folder, result);
      if (song.empty())
        continue;
      ++used;
      if (first_song.empty())
        first_song = song;

      const string base = song.substr(0, song.find_last_of('.')), score = base + ".musicxml";
      // It may be corrected already
      if (!g_file_test(score.c_str(), G_FILE_TEST_EXISTS))
        g_file_set_contents(score.c_str(), xml.data(), static_cast<gssize>(xml.size()), 0);

      const string text = page.check.Text();
      if (!text.empty() && result.added > before) {
        result.checks.push_back(MyMusic::NameOf(song) + ": " + text);
        notes.push_back((page.number > 0 ? STRING("Page " << page.number << ", check ") : string("Check ")) + text);
      }
    }
    if (!first_song.empty())
      KeepPhotos(photos, first_song);
    if (used == 0 && result.failed == 0)
      result.unreadable++;
    if (used > 0 && !joined && used < count)
      notes.push_back(STRING(count - used << (count - used == 1 ? " page" : " pages") << " couldn't be read"));

    string note;
    for (const string &n : notes)
      note += (note.empty() ? "" : ". ") + n;
    if (used == 0)
      note = "It couldn't be read well enough. See Good photos in Help.";
    return note;
  }

  // A song with a track for each hand, as the program makes it
  static string ConvertAudio(const string &audio, const MyMusic::Score &score, MyMusic::Result &result) {
    // A folder of its own: the file is only written at the end, and until then
    // another job that's done could remove the shared one, as it's empty
    static atomic<int> jobs(0);
    const string working = Working();
    const string job = working.empty() ? "" : STRING(working << "/audio-" << getpid() << "-" << ++jobs);
    if (job.empty() || g_mkdir_with_parents(job.c_str(), 0755) != 0) {
      result.failed++;
      return "The folder for it can't be used.";
    }

    int shown = -1;
    AudioScan::Reading reading = AudioScan::Read(audio, score.Readable(), score.cover, job, [&](int percent) {
      {
        lock_guard<mutex> guard(State().lock);
        if (State().cancelled)
          return false;
        // The list is a file, so not for each of them
        if (percent / 5 == shown)
          return true;
        shown = percent / 5;
        Say(STRING((!score.follow.empty() ? "Matching to recording " : score.cover ? "Making piano cover " : "Reading recording ") << State().done << " of " << State().total << ", " << shown * 5 <<
                   " %. See Uploads in My Music."));
      }
      Uploads::Update(score.upload, Uploads::Working, STRING(shown * 5 << " %"));
      return true;
    }, score.follow);
    rmdir(job.c_str());
    rmdir(working.c_str());

    {
      lock_guard<mutex> guard(State().lock);
      State().reading = "";
      if (State().cancelled) {
        result.cancelled++;
        return "";
      }
    }

    if (reading.midi.empty()) {
      result.unheard++;
      if ((score.cover || !score.follow.empty()) && reading.reason.empty())
        return "It couldn't be made, and linthesia-audio didn't say why. If it's an older one, run make audio again.";
      return "It couldn't be read" + (reading.reason.empty() ? string() : ": " + reading.reason) + ". See Audio in Help.";
    }

    const int before = result.added;
    const string song = MyMusic::Add(reading.midi, score.name + (score.follow.empty() && score.cover ? " (piano cover).mid" : ".mid"),
                                     score.folder, result);
    if (song.empty())
      return "It couldn't be written.";
    if (result.added > before)
      MyMusic::KeepRecording(score, song);
    string easy_failed;
    if (score.easy)
      easy_failed = Versions::AddData(reading.midi, MyMusic::NameOf(song), score.folder, result);
    string note;
    for (const string &c : reading.checks)
      note += (note.empty() ? "" : ", ") + c;
    if (!note.empty() && result.added > before)
      result.checks.push_back(MyMusic::NameOf(song) + ": " + note);
    if (result.added == before)
      return "";
    if (!note.empty())
      note[0] = g_ascii_toupper(note[0]);
    if (!easy_failed.empty())
      note += (note.empty() ? "" : ". ") + string("No simpler version: ") + easy_failed;
    return note;
  }

  static void Work() {
    while (true) {
      MyMusic::Score score;
      {
        lock_guard<mutex> guard(State().lock);
        if (State().waiting.empty()) {
          State().added = State().result.added > 0;
          Say(State().result.Message());
          State().result = MyMusic::Result();
          State().done = State().total = 0;
          State().busy = false;
          return;
        }
        score = State().waiting.front();
        State().waiting.pop_front();
        ++State().done;
        State().cancelled = false;
        State().reading = score.audio ? score.upload : "";
        if (score.audio)
          Say(STRING("Reading recording " << State().done << " of " << State().total << ", this takes minutes. See Uploads in My Music."));
        else
          Say(STRING((score.photo ? "Reading photo " : "Converting score ") << State().done << " of " << State().total <<
                   (score.photo ? ", this takes a while. See Uploads in My Music." : "...")));
      }

      Uploads::Update(score.upload, Uploads::Working,
                      score.pages.empty() ? "" : STRING(score.pages.size() + 1 << " pages, joined"));
      MyMusic::Result result;
      string note;
      const string program = score.audio ? "" : FindProgram();
      if (score.audio) {
        const string audio = AudioScan::Program();
        if (audio.empty())
          result.need_audio++;
        else
          note = ConvertAudio(audio, score, result);
      }
      else if (program.empty())
        result.need_musescore++;
      else if (score.photo) {
        const string homr = PhotoScan::Program();
        if (homr.empty())
          result.need_homr++;
        else
          note = ConvertPhoto(program, homr, score, result);
      }
      else
        Convert(program, score, result);

      const bool any = !result.songs.empty();
      if (result.need_musescore > 0)
        note = "MuseScore 4 is needed. See Sheet in Help.";
      else if (result.need_homr > 0)
        note = "homr is needed. See Photos in Help.";
      else if (result.need_audio > 0)
        note = "linthesia-audio is needed. See Audio in Help.";
      else if (!any && note.empty() && result.cancelled == 0)
        note = "MuseScore couldn't read it.";
      Uploads::Update(score.upload,
                      result.cancelled > 0 ? Uploads::Cancelled :
                      result.need_musescore + result.need_homr + result.need_audio > 0 ? Uploads::Missing : !any ? Uploads::Failed :
                      !note.empty() ? Uploads::Check : result.added > 0 ? Uploads::Added : Uploads::AlreadyThere,
                      note, result.songs);

      lock_guard<mutex> guard(State().lock);
      State().reading = "";
      State().result.Join(result);
    }
  }

  void Start(const MyMusic::Result &result) {
    lock_guard<mutex> guard(State().lock);
    State().result.Join(result);
    vector<MyMusic::Score> scores = result.scores;
    MyMusic::JoinPages(scores);
    for (MyMusic::Score &s : scores) {
      s.upload = Uploads::Add(s.pages.empty() ? s.source.substr(s.source.find_last_of('/') + 1)
                                              : STRING(s.name << " (" << s.pages.size() + 1 << " pages)"), Uploads::Waiting, "", vector<string>(),
                              !s.follow.empty() ? Uploads::Matched : s.cover ? Uploads::Cover : s.audio ? Uploads::Piano :
                              s.photo ? Uploads::Photo : Uploads::Score);
      State().waiting.push_back(s);
    }
    State().total += scores.size();
    if (State().busy)
      return;

    State().busy = true;
    Say(result.scores[0].audio ? "Reading recordings..." : result.scores[0].photo ? "Reading photos..." : "Converting scores...");
    thread(Work).detach();
  }

  bool IsBusy() {
    lock_guard<mutex> guard(State().lock);
    return State().busy;
  }

  // With the lock
  static deque<MyMusic::Score>::iterator FindWaiting(const string &upload) {
    return find_if(State().waiting.begin(), State().waiting.end(), [&](const MyMusic::Score &s) { return s.upload == upload; });
  }

  bool CanCancel(const string &upload) {
    lock_guard<mutex> guard(State().lock);
    return !upload.empty() && (FindWaiting(upload) != State().waiting.end() ||
                               (State().reading == upload && !State().cancelled));
  }

  void Cancel(const string &upload) {
    {
      lock_guard<mutex> guard(State().lock);
      const auto waiting = FindWaiting(upload);
      if (waiting == State().waiting.end()) {
        if (!upload.empty() && State().reading == upload)
          State().cancelled = true;
        return;
      }
      State().waiting.erase(waiting);
      --State().total;
      State().result.cancelled++;
    }
    Uploads::Update(upload, Uploads::Cancelled);
  }

  bool TakeMessage(string &message, bool &added) {
    lock_guard<mutex> guard(State().lock);
    added = State().added;
    State().added = false;
    if (!State().has_message)
      return false;

    message = State().message;
    State().has_message = false;
    return true;
  }
};
