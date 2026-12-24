// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "SheetMusic.h"
#include "MyMusic.h"
#include "StringUtil.h"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <poll.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include <glib.h>
#include <glib/gstdio.h>

using namespace std;

namespace SheetMusic {

  const static int VersionTimeout = 20, ConvertTimeout = 120;  // seconds

  struct Shared {
    mutex lock;
    bool searched = false, searching = false, busy = false, has_message = false;
    string program, version, other, message;
  };

  // Never deleted, since a thread may be running when the game ends
  static Shared &State() {
    static Shared *state = new Shared;
    return *state;
  }

  // It ends with the thread that waits for it, and so with the game
  static void OwnGroup(gpointer) {
    setpgid(0, 0);
#ifdef __linux__
    prctl(PR_SET_PDEATHSIG, SIGKILL);
#endif
  }

  bool Run(const vector<string> &command, int timeout, string *output, const function<bool()> &go_on) {
    vector<gchar *> args;
    for (const string &c : command)
      args.push_back(const_cast<gchar *>(c.c_str()));
    args.push_back(0);

    GPid pid;
    int out = -1;
    const GSpawnFlags flags = static_cast<GSpawnFlags>(
      G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDERR_TO_DEV_NULL |
      (output ? 0 : G_SPAWN_STDOUT_TO_DEV_NULL));
    if (!g_spawn_async_with_pipes(0, args.data(), 0, flags, OwnGroup, 0, &pid, 0, output ? &out : 0, 0, 0))
      return false;

    const auto end = chrono::steady_clock::now() + chrono::seconds(timeout);
    int status = 0;
    bool ended = false, failed = false;
    while (!ended && !failed && chrono::steady_clock::now() < end && (!go_on || go_on())) {
      pollfd fd = { out, POLLIN, 0 };
      if (out >= 0 && poll(&fd, 1, 50) > 0) {
        char buffer[4096];
        const ssize_t n = read(out, buffer, sizeof(buffer));
        if (n > 0) {
          if (output->size() < 65536)
            output->append(buffer, n);
          continue;
        }
        close(out);
        out = -1;
      }
      else if (out < 0)
        this_thread::sleep_for(chrono::milliseconds(50));

      const pid_t waited = waitpid(pid, &status, WNOHANG);
      ended = (waited == pid);
      failed = (waited < 0 && errno != EINTR);
    }

    if (!ended && !failed) {
      kill(-pid, SIGKILL);
      kill(pid, SIGKILL);
      waitpid(pid, &status, 0);
    }
    if (out >= 0)
      close(out);
    g_spawn_close_pid(pid);
    return ended && WIFEXITED(status) && WEXITSTATUS(status) == 0;
  }

  // Such as "MuseScore4 4.7.5", after other lines
  bool IsVersion4(const string &text) {
    const size_t name = text.find("MuseScore");
    if (name == string::npos)
      return false;

    const size_t space = text.find(' ', name);
    return space != string::npos && atoi(text.c_str() + space + 1) >= 4;
  }

  // The number after the name, or nothing
  static string VersionIn(const string &text) {
    const size_t name = text.find("MuseScore");
    const size_t space = name == string::npos ? name : text.find(' ', name);
    if (space == string::npos)
      return "";
    const size_t end = text.find_first_not_of("0123456789.", space + 1);
    return text.substr(space + 1, end == string::npos ? end : end - space - 1);
  }

  static void Search() {
    vector<string> names;
    if (const char *chosen = getenv("LINTHESIA_MUSESCORE"))
      names.push_back(chosen);
    else {
      names = { "musescore", "mscore", "musescore4", "mscore4", "mscore4portable", "org.musescore.MuseScore",
                "/var/lib/flatpak/exports/bin/org.musescore.MuseScore" };
#ifdef __APPLE__
      // Where its installer puts it, which isn't in PATH
      for (const string &apps : { string("/Applications"), string(g_get_home_dir()) + "/Applications" })
        names.push_back(apps + "/MuseScore 4.app/Contents/MacOS/mscore");
#endif
    }

    string found, version, other;
    for (size_t i = 0; i < names.size() && found.empty(); ++i) {
      gchar *path = names[i].empty() ? 0 : g_find_program_in_path(names[i].c_str());
      string text;
      const bool runs = path && Run({ path, "--version" }, VersionTimeout, &text);
      if (runs && IsVersion4(text)) {
        found = path;
        version = VersionIn(text);
      }
      else if (path && other.empty())
        other = VersionIn(text).empty() ? "?" : VersionIn(text);
      g_free(path);
    }

    lock_guard<mutex> guard(State().lock);
    State().program = found;
    State().version = version;
    State().other = other;
    State().searching = false;
  }

  // With the lock
  static void StartSearch() {
    State().searched = State().searching = true;
    thread(Search).detach();
  }

  bool Available() {
    lock_guard<mutex> guard(State().lock);
    if (!State().searched)
      StartSearch();
    return !State().program.empty();
  }

  void SearchAgain() {
    lock_guard<mutex> guard(State().lock);
    if (!State().searching && State().program.empty())
      StartSearch();
  }

  void Forget() {
    lock_guard<mutex> guard(State().lock);
    State().program = "";
  }

  bool IsMissing() {
    const char *chosen = getenv("LINTHESIA_MUSESCORE");
    lock_guard<mutex> guard(State().lock);
    return (!chosen || *chosen) && State().searched && !State().searching && State().program.empty();
  }

  bool IsSearching() {
    lock_guard<mutex> guard(State().lock);
    return State().searching;
  }

  string Status() {
    const char *chosen = getenv("LINTHESIA_MUSESCORE");
    lock_guard<mutex> guard(State().lock);
    if (!State().program.empty())
      return "MuseScore " + State().version + " was found.";
    if (State().searching || !State().searched)
      return "Looking for MuseScore...";
    if (chosen && !*chosen)
      return "MuseScore is turned off by LINTHESIA_MUSESCORE.";
    if (State().other == "?")
      return "MuseScore was found, but not which version it is. Version 4 is needed.";
    if (!State().other.empty())
      return "MuseScore " + State().other + " was found, but version 4 is needed.";
    return "MuseScore 4 wasn't found.";
  }

  string Program() {
    lock_guard<mutex> guard(State().lock);
    return State().program;
  }

  bool IsBusy() {
    lock_guard<mutex> guard(State().lock);
    return State().busy;
  }

  bool TakeMessage(string &message) {
    lock_guard<mutex> guard(State().lock);
    if (!State().has_message)
      return false;

    message = State().message;
    State().has_message = false;
    return true;
  }

  // Not hidden, since programs installed as snaps can't see what is
  string Folder() {
    const string music = MyMusic::Path();
    const string folder = music + "/Sheet Music";
    return (music.empty() || g_mkdir_with_parents(folder.c_str(), 0755) != 0) ? "" : folder;
  }

  static bool Write(const string &path, const string &data) {
    return g_file_set_contents(path.c_str(), data.data(), static_cast<gssize>(data.size()), 0);
  }

  static bool IsPdf(const string &path) {
    char start[4] = { 0 };
    FILE *f = fopen(path.c_str(), "rb");
    const bool ok = f && fread(start, 1, 4, f) == 4 && string(start, 4) == "%PDF";
    if (f)
      fclose(f);
    return ok;
  }

  static string FileName(const string &title) {
    string name;
    for (char c : title)
      name += (c == '/' || static_cast<unsigned char>(c) < 0x20) ? '-' : c;
    if (name.empty() || name[0] == '.')
      name = "Sheet " + name;

    // Whole characters, with space left for a number
    size_t end = min<size_t>(name.size(), 180);
    while (end < name.size() && end > 0 && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80)
      --end;
    return name.substr(0, end);
  }

  // Gives it a name that's free. Never replaces a file.
  static string Keep(const string &from, const string &folder, const string &title) {
    const string name = FileName(title);
    for (int i = 1; i < 1000; ++i) {
      const string file = name + (i > 1 ? STRING(" (" << i << ")") : "") + ".pdf";
      const string path = folder + "/" + file;
      if (link(from.c_str(), path.c_str()) == 0) {
        unlink(from.c_str());
        return file;
      }
      // Not all file systems have links
      if (errno != EEXIST && !g_file_test(path.c_str(), G_FILE_TEST_EXISTS))
        return rename(from.c_str(), path.c_str()) == 0 ? file : "";
    }
    return "";
  }

  // Which notes each file was made from
  static string IndexPath(const string &folder) { return folder + "/.index.ini"; }

  static string Find(const string &folder, const string &id) {
    GKeyFile *index = g_key_file_new();
    string file;
    if (g_key_file_load_from_file(index, IndexPath(folder).c_str(), G_KEY_FILE_NONE, 0)) {
      gchar *value = g_key_file_get_string(index, "files", id.c_str(), 0);
      file = value ? value : "";
      g_free(value);
    }
    g_key_file_free(index);

    // Only those in the folder
    if (file.empty() || file.find('/') != string::npos || !IsPdf(folder + "/" + file))
      return "";
    return file;
  }

  static void Remember(const string &folder, const string &id, const string &file) {
    GKeyFile *index = g_key_file_new();
    g_key_file_load_from_file(index, IndexPath(folder).c_str(), G_KEY_FILE_KEEP_COMMENTS, 0);
    g_key_file_set_string(index, "files", id.c_str(), file.c_str());
    g_key_file_save_to_file(index, IndexPath(folder).c_str(), 0);
    g_key_file_free(index);
  }

  // Not waited for: it may go on for as long as the file is shown
  bool Open(const string &path) {
#ifdef __APPLE__
    string program = "open", file = path;
#else
    string program = "xdg-open", file = path;
#endif
    gchar *args[] = { &program[0], &file[0], 0 };
    const GSpawnFlags flags = static_cast<GSpawnFlags>(G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL |
                                                       G_SPAWN_STDERR_TO_DEV_NULL);
    return g_spawn_async(0, args, 0, flags, 0, 0, 0, 0);
  }

  static string IdOf(const string &all) {
    gchar *sum = g_compute_checksum_for_string(G_CHECKSUM_SHA256, all.c_str(), static_cast<gssize>(all.size()));
    const string id = sum;
    g_free(sum);
    return id;
  }

  string FileOf(const Notation::Score &score) {
    // Doesn't make the folder
    const string folder = MyMusic::Path() + "/Sheet Music";
    if (score.Empty() || !MyMusic::IsDirectory(folder))
      return "";
    const string file = Find(folder, IdOf(Notation::ToMidi(score) + Notation::ToOptions(score) + Notation::ToStyle(score)));
    return file.empty() ? "" : folder + "/" + file;
  }

  static string Convert(const string &program, const string &folder, const string &midi, const string &options,
                        const string &style, const string &title, bool free) {
    const string id = IdOf(midi + options + style);

    string file = Find(folder, id);
    if (file.empty()) {
      const string work = folder + "/Working";
      if (g_mkdir_with_parents(work.c_str(), 0755) != 0)
        return "The sheet music folder can't be used";

      const string base = STRING(work << "/" << getpid());
      const string in = base + ".mid", settings = base + ".xml", look = base + ".mss", out = base + ".pdf";
      unlink(out.c_str());

      const bool written = Write(in, midi) && Write(settings, options) && Write(look, style);
      const bool made = written && Run({ program, "-M", settings, "-o", out, "-S", look, in }, ConvertTimeout, 0) && IsPdf(out);
      if (made)
        file = Keep(out, folder, title);

      for (const string &path : { in, settings, look, out })
        unlink(path.c_str());
      // Unless something else uses it
      rmdir(work.c_str());

      if (!written)
        return "The sheet music folder can't be used";
      if (!made)
        return "MuseScore couldn't make the sheet music";
      if (file.empty())
        return "The sheet music couldn't be saved";
      Remember(folder, id, file);
    }

    const string path = folder + "/" + file;
    const bool opened = Open(path);
    return STRING((opened ? "Opened " : "Saved ") << file << (free ? ". Played freely, so check the rhythm." : ""));
  }

  string Make(const Notation::Score &score) {
    if (score.Empty())
      return "There are no notes to write";

    const string folder = Folder();
    if (folder.empty())
      return "The music folder can't be used";

    lock_guard<mutex> guard(State().lock);
    if (State().busy)
      return "Still making other sheet music";
    if (State().program.empty())
      return "Sheet music needs MuseScore 4";

    State().busy = true;
    State().has_message = false;
    const string program = State().program, midi = Notation::ToMidi(score), options = Notation::ToOptions(score),
                 style = Notation::ToStyle(score);
    const string title = score.title;
    const bool free = score.free;
    thread([=] {
      const string message = Convert(program, folder, midi, options, style, title, free);
      lock_guard<mutex> guard(State().lock);
      State().message = message;
      State().has_message = true;
      State().busy = false;
    }).detach();
    return "Making sheet music...";
  }
};
