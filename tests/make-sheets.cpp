// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

// Makes the sheet music that comes with the game: for each song of a folder,
// what the game would show with the tracks the song starts with, named the
// way the game looks for it. Run by make sheets, with a profile of its own.
//
//   linthesia-sheets MUSIC OUT [JOBS]
//
// Pages already in OUT are kept, and those of no song are removed.

#include "SheetMusic.h"
#include "SheetPages.h"
#include "SheetView.h"
#include "TrackStore.h"
#include "libmidi/Midi.h"

#include <SDL.h>
#include <glib.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace std;

// The game's own, which it doesn't use without a window
SDL_Window *sdl_window = 0;
bool main_loop_running = true;

static void Songs(const string &folder, vector<string> &found) {
  GDir *dir = g_dir_open(folder.c_str(), 0, 0);
  if (!dir)
    return;
  while (const gchar *name = g_dir_read_name(dir)) {
    const string path = folder + "/" + name;
    if (g_file_test(path.c_str(), G_FILE_TEST_IS_DIR))
      Songs(path, found);
    else if (g_str_has_suffix(name, ".mid") || g_str_has_suffix(name, ".midi"))
      found.push_back(path);
  }
  g_dir_close(dir);
}

static void Remove(const string &folder) {
  if (GDir *dir = g_dir_open(folder.c_str(), 0, 0)) {
    while (const gchar *name = g_dir_read_name(dir))
      remove((folder + "/" + name).c_str());
    g_dir_close(dir);
  }
  remove(folder.c_str());
}

int main(int argc, char **argv) {
  if (argc < 3) {
    fprintf(stderr, "Usage: %s MUSIC OUT [JOBS]\n", argv[0]);
    return 2;
  }
  const string music = argv[1], out = argv[2];
  const int jobs = max(1, argc > 3 ? atoi(argv[3]) : static_cast<int>(thread::hardware_concurrency()));

  SheetMusic::Available();
  while (SheetMusic::IsSearching())
    this_thread::sleep_for(chrono::milliseconds(100));
  if (!SheetMusic::Available()) {
    fprintf(stderr, "%s\n", SheetMusic::Status().c_str());
    return 1;
  }
  if (g_mkdir_with_parents(out.c_str(), 0755) != 0) {
    fprintf(stderr, "Can't make %s\n", out.c_str());
    return 1;
  }

  vector<string> songs;
  Songs(music, songs);
  sort(songs.begin(), songs.end());

  mutex lock;
  set<string> keys;
  vector<string> failed;
  atomic<size_t> next(0), done(0), made(0);
  const auto work = [&] {
    for (size_t i = next++; i < songs.size(); i = next++) {
      string key, problem;
      try {
        // As the library opens it, for a profile that never chose anything
        Midi midi = Midi::ReadFromFile(songs[i]);
        TrackStore::LoadSplit(midi);
        const Notation::Score score = SheetView::ScoreOf(midi, TrackStore::Load(midi, true));
        if (score.Empty() || score.free)
          problem = "nothing to write";
        else {
          key = SheetJob::Key(score);
          if (SheetJob::Bundle(score, out))
            ++made;
          else
            problem = "MuseScore failed";
        }
      }
      catch (...) {
        problem = "can't be read";
      }

      lock_guard<mutex> guard(lock);
      if (!key.empty())
        keys.insert(key);
      if (!problem.empty() && problem != "nothing to write")
        failed.push_back(songs[i] + ": " + problem);
      printf("%zu/%zu %s%s\n", ++done, songs.size(), songs[i].c_str() + music.size() + 1,
             problem.empty() ? "" : (" (" + problem + ")").c_str());
      fflush(stdout);
    }
  };
  vector<thread> threads;
  for (int j = 0; j < jobs; ++j)
    threads.emplace_back(work);
  for (thread &t : threads)
    t.join();

  // Of songs that changed, or are gone
  size_t removed = 0;
  if (GDir *dir = g_dir_open(out.c_str(), 0, 0)) {
    vector<string> old;
    while (const gchar *name = g_dir_read_name(dir))
      if (!keys.count(name))
        old.push_back(name);
    g_dir_close(dir);
    for (const string &name : old)
      Remove(out + "/" + name);
    removed = old.size();
  }

  printf("%zu songs have sheet music, %zu failed, %zu old ones removed\n", made.load(), failed.size(), removed);
  for (const string &f : failed)
    printf("  %s\n", f.c_str());
  return 0;
}
