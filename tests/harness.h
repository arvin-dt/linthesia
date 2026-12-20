// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

// Drives the real game without a screen. Each test is a program which
// includes this once, and is run by run.sh. They're compiled without access
// control, to look inside of the states.

#ifndef __TEST_HARNESS_H
#define __TEST_HARNESS_H

// The game's own functions and globals
#define main game_main
#include "main.cpp"
#undef main

#include "FreePlayState.h"
#include "MyMusic.h"
#include "HelpState.h"
#include "ProfileSettings.h"
#include "SectionStore.h"
#include "StatsState.h"
#include "TrackSelectionState.h"
#include "TrackStore.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

// Meson takes this as a test that can't be run here
const static int Skipped = 77;

static int s_checks = 0, s_fails = 0;

static void Check(bool ok, const char *what, const char *file, int line) {
  ++s_checks;
  if (!ok) {
    ++s_fails;
    printf("FAIL %s:%d: %s\n", file, line, what);
    fflush(stdout);
  }
}

// Doesn't run destructors: the game doesn't either, and states own threads
[[noreturn]] static void Finish() {
  printf("%d checks, %d failed\n", s_checks, s_fails);
  fflush(stdout);
  _exit(s_fails || !s_checks ? 1 : 0);
}

[[noreturn]] static void Skip(const string &why) {
  printf("Skipped: %s\n", why.c_str());
  fflush(stdout);
  _exit(Skipped);
}

#define CHECK(condition) Check((condition), #condition, __FILE__, __LINE__)

// Two strings, and what they were if they differ
#define CHECK_SAME(actual, expected) do { \
    const std::string actual_ = (actual), expected_ = (expected); \
    if (actual_ != expected_) printf("    was \"%s\", not \"%s\"\n", actual_.c_str(), expected_.c_str()); \
    Check(actual_ == expected_, #actual " == " #expected, __FILE__, __LINE__); \
  } while (0)

// When going on makes no sense
#define REQUIRE(condition) do { \
    const bool ok_ = static_cast<bool>(condition); \
    Check(ok_, #condition, __FILE__, __LINE__); \
    if (!ok_) Finish(); \
  } while (0)

// Where tests can write. Without it they'd change the settings of the user.
static string TestDir() {
  const char *dir = getenv("LINTHESIA_TEST_DIR");
  if (!dir) {
    fprintf(stderr, "Use meson test, or run.sh\n");
    _exit(1);
  }

  // Never the user's own songs: My Music has to be in the home of the test
  const char *home = getenv("HOME");
  if (!home || MyMusic::Where().find(string(home) + "/") != 0) {
    fprintf(stderr, "My Music would be %s, outside the home of the test (%s). Stopped, to leave it alone.\n",
            MyMusic::Where().c_str(), home ? home : "none");
    _exit(1);
  }
  return dir;
}

static DrawingArea *s_area = 0;

static void StartGame(int argc, char **argv) {
  TestDir();
  const int width = argc > 2 ? atoi(argv[1]) : 800;
  const int height = argc > 2 ? atoi(argv[2]) : 600;

  UserSetting::Initialize();
  if (SDL_Init(SDL_INIT_VIDEO) != 0)
    Skip(SDL_GetError());

  sdl_window = SDL_CreateWindow("test", 0, 0, width, height, SDL_WINDOW_OPENGL);
  if (!sdl_window || !SDL_GL_CreateContext(sdl_window))
    Skip(SDL_GetError());

  TTF_Init();
  Compatible::SetRequestedUIScale(1);
  state_manager = new GameStateManager(width, height);
  s_area = new DrawingArea(sdl_window);
  s_area->on_configure_event();

  UserSetting::Set(SONG_LIB_PATH_KEY, MUSICDIR);

  // Otherwise nothing could be played
  TrackStore::AssumePiano(true);
}

static SharedState NewState() {
  SharedState state;
  state.dpms_thread = new DpmsThread();
  state.keyboard = Keyboard::GetKeyboardDefaults(KeyboardSize(KeyboardSize::Size88));
  return state;
}

static string Song(const string &path) { return string(MUSICDIR) + "/" + path; }
// Songs only the tests have, for what isn't shipped: Song(TEST_MUSIC "Band.mid")
#define TEST_MUSIC "../tests/music/"

static const char *Clementi = "Classical/Clementi_Opus_36_no_1_First_Movement.mid";
static const char *Sonatina = "Learning/4_-_Hard/Sonatina_in_G.mid";

template <class T> T *Is() { return dynamic_cast<T *>(state_manager->m_current_state); }

// A change of state takes more than one update
static void Frame() {
  state_manager->Update(false);
  state_manager->Update(false);
  if (!state_manager->m_current_state)
    state_manager->Update(false);
}

static void Press(GameKey key) {
  state_manager->KeyPress(key);
  Frame();
  Frame();
}

static void MoveMouse(int x, int y) {
  state_manager->MouseMove(x, y);
  Frame();
}

static void MouseDown() {
  state_manager->MousePress(MouseLeft);
  Frame();
}

static void MouseUp() {
  state_manager->MouseRelease(MouseLeft);
  Frame();
}

static void Click(int x, int y) {
  MoveMouse(x, y);
  MouseDown();
  MouseUp();
  Frame();
}

static void Click(const ButtonState &b) { Click(b.x + b.w / 2, b.y + b.h / 2); }

// Away from everything
static void LeaveMouse() { MoveMouse(-500, 0); }

static void Start(GameState *state) {
  if (!state_manager->m_current_state)
    state_manager->SetInitialState(state);
  else {
    state_manager->m_inside_update = true;
    state_manager->ChangeState(state);
    state_manager->m_inside_update = false;
  }
  Frame();
  Frame();
}

// Forgets what a profile chose
static void RemoveSetting(const char *file) { remove(ProfileSettings::WritePath(file).c_str()); }

static void WriteSetting(const char *file, const string &text) {
  ofstream(ProfileSettings::WritePath(file)) << text;
}

static string ReadSetting(const char *file) {
  ifstream in(ProfileSettings::WritePath(file));
  return string(istreambuf_iterator<char>(in), istreambuf_iterator<char>());
}

// Draws the state. The picture is only kept if LINTHESIA_TEST_SHOTS
// is the name of a folder.
static void Screenshot(const string &name) {
  int w, h;
  SDL_GetWindowSize(sdl_window, &w, &h);

  // Only those of the drawing matter. Resizing leaves one, from a glEnd too many.
  while (glGetError() != GL_NO_ERROR) { }

  // It normally swaps buffers, after which nothing can be read
  Renderer renderer(sdl_window);
  glClearColor(.25, .25, .25, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();
  glTranslatef(0, static_cast<GLfloat>(state_manager->GetStateHeight()), 0);
  glScalef(1, -1, 1);
  glTranslatef(0.375, 0.375, 0);
  state_manager->m_current_state->Draw(renderer);
  glFinish();
  CHECK(glGetError() == GL_NO_ERROR);

  const char *folder = getenv("LINTHESIA_TEST_SHOTS");
  if (!folder)
    return;

  vector<unsigned char> pixels(w * h * 4);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

  // From the bottom up
  // Opaque: the window's alpha isn't meant to be seen (RGBX32 is newer than SDL 2.0.20, for the AppImage)
  SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
  for (int y = 0; y < h; ++y) {
    unsigned char *row = static_cast<unsigned char *>(s->pixels) + y * s->pitch;
    memcpy(row, &pixels[(h - 1 - y) * w * 4], w * 4);
    for (int x = 0; x < w; ++x)
      row[x * 4 + 3] = 0xFF;
  }

  const string path = STRING(folder << "/" << name << "-" << w << "x" << h << ".png");
  CHECK(IMG_SavePNG(s, path.c_str()) == 0);
  SDL_FreeSurface(s);
}

#endif // __TEST_HARNESS_H
