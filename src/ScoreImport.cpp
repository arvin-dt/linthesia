// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "ScoreImport.h"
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
    for (const PhotoScan::Page &page : pages) {
      if (page.check.Hopeless())
        continue;

      const string title = page.number > 0 ? STRING(photo.name << " page " << page.number) : photo.name;
      const int before = result.added;
      const string song = ConvertData(program, page.xml, ".musicxml", title, photo.folder, result);
      if (song.empty())
        continue;
      ++used;

      const string base = song.substr(0, song.find_last_of('.')), score = base + ".musicxml";
      // It may be corrected already
      if (!g_file_test(score.c_str(), G_FILE_TEST_EXISTS))
        g_file_set_contents(score.c_str(), page.xml.data(), static_cast<gssize>(page.xml.size()), 0);

      const string text = page.check.Text();
      if (!text.empty() && result.added > before) {
        result.checks.push_back(MyMusic::NameOf(song) + ": " + text);
        notes.push_back((page.number > 0 ? STRING("Page " << page.number << ", check ") : string("Check ")) + text);
      }
    }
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

  static void Work() {
    const string program = FindProgram();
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
        Say(STRING((score.photo ? "Reading photo " : "Converting score ") << State().done << " of " << State().total <<
                   (score.photo ? ", this takes a while. See Uploads in My Music." : "...")));
      }

      Uploads::Update(score.upload, Uploads::Working,
                      score.pages.empty() ? "" : STRING(score.pages.size() + 1 << " pages, joined"));
      MyMusic::Result result;
      string note;
      if (program.empty())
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
      else if (!any && note.empty())
        note = "MuseScore couldn't read it.";
      Uploads::Update(score.upload,
                      result.need_musescore + result.need_homr > 0 ? Uploads::Missing : !any ? Uploads::Failed :
                      !note.empty() ? Uploads::Check : result.added > 0 ? Uploads::Added : Uploads::AlreadyThere,
                      note, result.songs);

      lock_guard<mutex> guard(State().lock);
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
                                              : STRING(s.name << " (" << s.pages.size() + 1 << " pages)"), Uploads::Waiting);
      State().waiting.push_back(s);
    }
    State().total += scores.size();
    if (State().busy)
      return;

    State().busy = true;
    Say(result.scores[0].photo ? "Reading photos..." : "Converting scores...");
    thread(Work).detach();
  }

  bool IsBusy() {
    lock_guard<mutex> guard(State().lock);
    return State().busy;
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
