// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include <limits.h>
#include <string>
#include <locale>
#include <libintl.h>

#include "OSGraphics.h"
#include "DataPaths.h"
#include "StringUtil.h"
#include "FileSelector.h"
#include "UserSettings.h"
#include "Version.h"
#include "CompatibleSystem.h"
#include "LinthesiaError.h"
#include "Tga.h"
#include "Renderer.h"
#include "Appearance.h"
#include "SharedState.h"
#include "GameState.h"
#include "TrackSelectionState.h"
#include "SongInstrument.h"
#include "DpmsThread.h"
#include "SongLibState.h"

#include "libmidi/Midi.h"
#include "libmidi/MidiUtil.h"
#include "PlayingState.h"
#include "VolumeSlider.h"
#include "MyMusic.h"
#include "ProfilePanel.h"
#include "Progress.h"
#include "Network.h"
#include "Session.h"
#include "Invite.h"
#include "NetworkPanel.h"
#include "Ensemble.h"
#ifdef __ANDROID__
#include "AndroidFiles.h"
#endif

#include <unistd.h>
#include <sys/types.h>
#include <glib.h>
#include <sys/stat.h>

#include <iostream>
#include <libgen.h>
#include <cstring>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#include <SDL_image.h>

#define _(String) gettext (String)

using namespace std;

GameStateManager* state_manager;
SDL_Window* sdl_window;
bool main_loop_running = true;

sqlite3 *db;

const static string friendly_app_name = STRING("Linthesia " <<
                                               LinthesiaVersionString);

const static string error_header1 = _("Linthesia detected a");
const static string error_header2 = _(" problem and must close:\n\n");
const static string error_footer = _("\n\nIf you don't think this should have "
  "happened, please fill a bug report on : \nhttps://github.com/linthesia/linthesia\n\nThank you.");

const static int vsync_interval = 1;

class EdgeTracker  {
public:

  EdgeTracker() :
    active(true),
    just_active(true) {
  }

  void Activate() {
    just_active = true;
    active = true;
  }

  void Deactivate() {
    just_active = false;
    active = false;
  }

  bool IsActive() {
    return active;
  }

  bool JustActivated() {
    bool was_active = just_active;
    just_active = false;
    return was_active;
  }

private:
  bool active;
  bool just_active;
};

static EdgeTracker window_state;

class DrawingArea {
public:

  DrawingArea(SDL_Window* sdl_window) :
    m_sdl_window(sdl_window)
  {
  }

  bool GameLoop();

  void PollEvent(SDL_Event& event);

  virtual void on_configure_event();
protected:
  virtual void on_expose_event(SDL_WindowEvent& event);
  virtual void on_hide_event(SDL_WindowEvent& event);

  virtual bool on_motion_notify(SDL_MouseMotionEvent& event);
  virtual bool on_button_press(SDL_MouseButtonEvent& event);
  virtual bool on_key_press(SDL_KeyboardEvent& event);
  virtual bool on_key_release(SDL_KeyboardEvent& event);

  virtual void on_window_event(SDL_WindowEvent& event);

  int get_width()  const
  {
    int w;
    SDL_GetWindowSize(m_sdl_window, &w, nullptr);
    return w;
  }

  int get_height()  const
  {
    int h;
    SDL_GetWindowSize(m_sdl_window, nullptr, &h);
    return h;
  }

  // In pixels, which on a Retina Mac are more than the window's points
  void get_drawable_size(int *w, int *h) const
  {
    Renderer::GetOutputSize(w, h);
  }


  SDL_Window* m_sdl_window;

private:
  void SetFocused(bool focused);

  // Waiting for the screen can take very long in the background
  bool m_focused = true;
  int m_swap_interval = 0;
  Uint32 m_last_draw = 0;
};

void DrawingArea::PollEvent(SDL_Event& event)
{
  // Locked, the cover closed, or another app: what plays pauses. On
  // Android, the game then waits in SDL until it's back.
  if (event.type == SDL_APP_WILLENTERBACKGROUND) {
    state_manager->Interrupt();
    Net::LocalSession().Aside();
    SetFocused(false);
    return;
  }

  if (TextInput::HandleEvent(event))
    return;

  switch (event.type)
  {
    case SDL_MOUSEMOTION:
      on_motion_notify(event.motion);
      break;
    case SDL_MOUSEWHEEL:
      state_manager->MouseWheel(event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y);
      break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
      on_button_press(event.button);
      break;
    case SDL_KEYDOWN:
      on_key_press(event.key);
      break;
    case SDL_KEYUP:
      on_key_release(event.key);
      break;
    case SDL_FINGERDOWN:
    case SDL_FINGERMOTION:
      state_manager->SetTouch(event.tfinger.fingerId,
                              static_cast<int>(event.tfinger.x * static_cast<float>(state_manager->GetStateWidth())),
                              static_cast<int>(event.tfinger.y * static_cast<float>(state_manager->GetStateHeight())));
      break;
    case SDL_FINGERUP:
      state_manager->EndTouch(event.tfinger.fingerId);
      break;
    case SDL_DROPFILE:
      if (event.drop.file) {
        MyMusic::QueueDrop(event.drop.file);
        SDL_free(event.drop.file);
      }
      break;
    case SDL_WINDOWEVENT:
      on_window_event(event.window);
      break;

    default:
      break;
  }
}

void DrawingArea::on_window_event(SDL_WindowEvent& event)
{
  switch (event.event)
  {
    case SDL_WINDOWEVENT_EXPOSED:
      on_expose_event(event);
      break;
    case SDL_WINDOWEVENT_FOCUS_GAINED:
      SetFocused(true);
      break;
    case SDL_WINDOWEVENT_FOCUS_LOST:
      SetFocused(false);
      break;
    case SDL_WINDOWEVENT_HIDDEN:
      on_hide_event(event);
      break;
    case SDL_WINDOWEVENT_RESIZED:
    case SDL_WINDOWEVENT_SIZE_CHANGED:
      on_configure_event();
      break;
  }
}

void DrawingArea::SetFocused(bool focused) {
  if (focused == m_focused)
    return;

  m_focused = focused;
  if (focused)
    Renderer::SetVSync(m_swap_interval);
  else {
    m_swap_interval = Renderer::GetVSync();
    Renderer::SetVSync(0);
    state_manager->ClearTouches();
  }
}

bool DrawingArea::on_motion_notify(SDL_MouseMotionEvent& event) {

  const double scale = Compatible::GetUIScale();
  state_manager->MouseMove(static_cast<int>(event.x / scale),
                           static_cast<int>(event.y / scale));
  return true;
}

bool DrawingArea::on_button_press(SDL_MouseButtonEvent& event) {

  MouseButton b;

  // left and right click allowed
  if (event.button == SDL_BUTTON_LEFT)
    b = MouseLeft;
  else if (event.button == SDL_BUTTON_RIGHT)
    b = MouseRight;

  // ignore other buttons
  else
    return false;

  state_manager->SetMouseTouch(event.which == SDL_TOUCH_MOUSEID);

  // press or release?
  if (event.state == SDL_PRESSED)
    state_manager->MousePress(b);
  else if (event.state == SDL_RELEASED)
    state_manager->MouseRelease(b);
  else
    return false;

  return true;
}

// FIXME: use user settings to do this mapping
int keyToNote(SDL_KeyboardEvent& event) {
  const unsigned short oct = 4;

  switch(event.keysym.scancode) {
  /* no key for C :( */
  case SDL_SCANCODE_GRAVE:        return 12*oct + 1;      /* C# */
  case SDL_SCANCODE_TAB:          return 12*oct + 2;      /* D  */
  case SDL_SCANCODE_1:            return 12*oct + 3;      /* D# */
  case SDL_SCANCODE_Q:            return 12*oct + 4;      /* E  */
  case SDL_SCANCODE_W:            return 12*oct + 5;      /* F  */
  case SDL_SCANCODE_3:            return 12*oct + 6;      /* F# */
  case SDL_SCANCODE_E:            return 12*oct + 7;      /* G  */
  case SDL_SCANCODE_4:            return 12*oct + 8;      /* G# */
  case SDL_SCANCODE_R:            return 12*oct + 9;      /* A  */
  case SDL_SCANCODE_5:            return 12*oct + 10;     /* A# */
  case SDL_SCANCODE_T:            return 12*oct + 11;     /* B  */

  case SDL_SCANCODE_Y:            return 12*(oct+1) + 0;  /* C  */
  case SDL_SCANCODE_7:            return 12*(oct+1) + 1;  /* C# */
  case SDL_SCANCODE_U:            return 12*(oct+1) + 2;  /* D  */
  case SDL_SCANCODE_8:            return 12*(oct+1) + 3;  /* D# */
  case SDL_SCANCODE_I:            return 12*(oct+1) + 4;  /* E  */
  case SDL_SCANCODE_O:            return 12*(oct+1) + 5;  /* F  */
  case SDL_SCANCODE_0:            return 12*(oct+1) + 6;  /* F# */
  case SDL_SCANCODE_P:            return 12*(oct+1) + 7;  /* G  */
  case SDL_SCANCODE_MINUS:        return 12*(oct+1) + 8;  /* G# */
  case SDL_SCANCODE_LEFTBRACKET:  return 12*(oct+1) + 9;  /* A  */
  case SDL_SCANCODE_EQUALS:       return 12*(oct+1) + 10; /* A# */
  case SDL_SCANCODE_RIGHTBRACKET: return 12*(oct+1) + 11; /* B  */

  default:                        break;
  }

  return -1;
}

typedef set<int> ConnectMap;
ConnectMap pressed;

bool __sendNoteOff(int note) 
{

  ConnectMap::iterator it = pressed.find(note);
  if (it == pressed.end())
    return false;

  sendNote(note, false);
  pressed.erase(it);

  return true;
}

bool DrawingArea::on_key_press(SDL_KeyboardEvent& event) {

  // Quits from anywhere, as closing the window does, before Q can be a note
  if (event.keysym.sym == SDLK_q && (event.keysym.mod & KMOD_CTRL)) {
    Compatible::GracefulShutdown();
    return true;
  }

  // With Ctrl, before they can be notes. The theme changes anywhere, and the others lead from the library.
  if (event.keysym.mod & KMOD_CTRL) {
    const SDL_Keycode key = event.keysym.sym;
    if (key == SDLK_f || key == SDLK_p || key == SDLK_r || key == SDLK_t || key == SDLK_n || key == SDLK_m) {
      if (event.repeat)
        return true;
      if (key == SDLK_t) {
        // Dark, light, and then as the desktop is
        const Appearance::Theme theme = Appearance::GetTheme();
        Appearance::SetTheme(theme == Appearance::Dark ? Appearance::Light :
                             theme == Appearance::Light ? Appearance::System : Appearance::Dark);
        Appearance::Save();
      }
      else
        state_manager->KeyPress(key == SDLK_f ? KeySearch : key == SDLK_p ? KeyProgress :
                                key == SDLK_n ? KeyNetwork : key == SDLK_m ? KeyClick : KeySong);
      return true;
    }
  }

  // With another input, or with Ctrl, they aren't needed as notes
  const SDL_Scancode code = event.keysym.scancode;
  if ((code == SDL_SCANCODE_MINUS || code == SDL_SCANCODE_EQUALS) &&
      ((event.keysym.mod & KMOD_CTRL) || !state_manager->TypesNotes())) {
    state_manager->KeyPress(code == SDL_SCANCODE_MINUS ? KeyVolumeDown : KeyVolumeUp);
    return true;
  }

  // Passed on by what's typed, and where the keys aren't notes (Uploads,
  // Progress), as it plays a note otherwise
  if (event.keysym.sym == SDLK_TAB && (TextInput::IsActive() || !state_manager->TypesNotes())) {
    state_manager->KeyPress((event.keysym.mod & KMOD_SHIFT) ? KeyBackTab : KeyTab);
    return true;
  }

  // R repeats the song, unless the computer's keyboard plays notes, where
  // it's one
  if (event.keysym.sym == SDLK_r && !(event.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) &&
      !TextInput::IsActive() && !state_manager->TypesNotes()) {
    if (!event.repeat)
      state_manager->KeyPress(KeyRepeatSong);
    return true;
  }

  // if is a note...
  int note = keyToNote(event);
  if (note >= 0) {

    // if first press, send Note-On
    ConnectMap::iterator it = pressed.find(note);
    if (it == pressed.end())
    {
      sendNote(note, true);
      pressed.insert(note);
    }
    // otherwise, cancel emission of Note-off

    return true;
  }

  switch (event.keysym.sym) 
  {
  case SDLK_UP:       state_manager->KeyPress(KeyUp);      break;
  case SDLK_DOWN:     state_manager->KeyPress(KeyDown);    break;
  case SDLK_LEFT:     state_manager->KeyPress(KeyLeft);    break;
  case SDLK_RIGHT:    state_manager->KeyPress(KeyRight);   break;

  // These start and stop things, so holding them down counts once
  case SDLK_SPACE:
    if (!event.repeat)
      state_manager->KeyPress((event.keysym.mod & KMOD_SHIFT) ? KeyRestart : KeySpace);
    break;
  case SDLK_RETURN:
    if (!event.repeat)
      state_manager->KeyPress(KeyEnter);
    break;

  // Holding it down goes back only one step
  case SDLK_ESCAPE:
#ifdef __ANDROID__
  case SDLK_AC_BACK:
#endif
    if (!event.repeat)
      state_manager->KeyPress(KeyEscape);
    break;

  case SDLK_HOME:     state_manager->KeyPress(KeyHome);    break;

  case SDLK_F11:
    if (!event.repeat)
      Compatible::SetFullscreen(!Compatible::IsFullscreen());
    break;

  // section of a song. Function keys, since letters play notes.
  case SDLK_F2:       state_manager->KeyPress(KeySectionStart); break;
  case SDLK_F3:       state_manager->KeyPress(KeySectionEnd);   break;
  case SDLK_F4:
    if (!event.repeat)
      state_manager->KeyPress(KeySectionRepeat);
    break;
  case SDLK_F5:       state_manager->KeyPress(KeySectionClear); break;

  // show FPS
  case SDLK_F7:       state_manager->KeyPress(KeySheet);   break;
  case SDLK_F8:
    if (!event.repeat)
      state_manager->KeyPress(KeyMode);
    break;
  case SDLK_F9:
    if (!event.repeat)
      state_manager->KeyPress(KeyHands);
    break;
  case SDLK_F6:       state_manager->KeyPress(KeyF6);      break;
  case SDLK_F10:
    if (!event.repeat)
      state_manager->KeyPress(KeyControls);
    break;

  // These letters don't play notes. With Ctrl and such they're something else.
  case SDLK_a: case SDLK_k: case SDLK_l: case SDLK_z: case SDLK_x: case SDLK_c: case SDLK_m:
    if (!event.repeat && !(event.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)))
      switch (event.keysym.sym) {
      case SDLK_a: state_manager->KeyPress(KeyAuto);      break;
      case SDLK_k: state_manager->KeyPress(KeyYouPlay);   break;
      case SDLK_l: state_manager->KeyPress(KeyLearn);     break;
      case SDLK_z: state_manager->KeyPress(KeyHandLeft);  break;
      case SDLK_x: state_manager->KeyPress(KeyHandBoth);  break;
      case SDLK_c: state_manager->KeyPress(KeyHandRight); break;
      default:     state_manager->KeyPress(KeyRemember);  break;
      }
    break;

  // The question mark is elsewhere on some keyboards
  case SDLK_F1:
  case SDLK_QUESTION:
    if (!event.repeat)
      state_manager->KeyPress(KeyBindings);
    break;
  case SDLK_SLASH:
    if (!event.repeat && (event.keysym.mod & KMOD_SHIFT))
      state_manager->KeyPress(KeyBindings);
    break;

  // increase/decrease octave
  case SDLK_PERIOD:    state_manager->KeyPress(KeyGreater); break;
  case SDLK_COMMA:     state_manager->KeyPress(KeyLess);    break;

  // +/- 5 seconds
  case SDLK_PAGEDOWN: state_manager->KeyPress(KeyForward);  break;
  case SDLK_PAGEUP:   state_manager->KeyPress(KeyBackward); break;

  case SDLK_KP_PLUS:  state_manager->KeyPress(KeyVolumeUp);   break;
  case SDLK_KP_MINUS: state_manager->KeyPress(KeyVolumeDown); break;

  default:
    return false;
  }

  return true;
}

bool DrawingArea::on_key_release(SDL_KeyboardEvent& event) {

  // if is a note...
  int note = keyToNote(event);
  if (note >= 0) 
  {
    ConnectMap::iterator it = pressed.find(note);
    if (it != pressed.end())
    {
      sendNote(note, false);
      pressed.erase(it);
    }
    return true;
  }

  return false;
}

void DrawingArea::on_configure_event() {
  Compatible::UpdateUIScale();
  const double scale = Compatible::GetUIScale();
  const int logical_width = static_cast<int>(get_width() / scale);
  const int logical_height = static_cast<int>(get_height() / scale);

  int drawable_w, drawable_h;
  get_drawable_size(&drawable_w, &drawable_h);
  Renderer::SetScale(static_cast<float>(drawable_w) / logical_width,
                     static_cast<float>(drawable_h) / logical_height);

  state_manager->SetStateDimensions(logical_width, logical_height);
  state_manager->Update(window_state.JustActivated());
}

void DrawingArea::on_expose_event(SDL_WindowEvent& /* event */) {
  if (!window_state.IsActive())
    window_state.Activate();
}

void DrawingArea::on_hide_event(SDL_WindowEvent& /* event */) {
  if (window_state.IsActive())
    window_state.Deactivate();
}

bool DrawingArea::GameLoop() {

  Appearance::Update();

  if (!m_focused || !window_state.IsActive())
    SDL_Delay(2);

  if (window_state.IsActive()) {

    state_manager->Update(window_state.JustActivated());

    // Nothing else limits it in the background
    const Uint32 now = SDL_GetTicks();
    if (!m_focused && now - m_last_draw < 16)
      return true;
    m_last_draw = now;

    Renderer rend(m_sdl_window);
    rend.SetVSyncInterval(vsync_interval);

    state_manager->Draw(rend);
  }
  else if (state_manager->RunsHidden())
    state_manager->Update(false);

  return true;
}

char* getCmdOption(char ** begin, char ** end, const std::string & option)
{
    char ** itr = std::find(begin, end, option);
    if (itr != end && ++itr != end)
    {
        return *itr;
    }
    return 0;
}

bool cmdOptionExists(char** begin, char** end, const std::string & option)
{
    return std::find(begin, end, option) != end;
}

std::string getExePath()
{
  char result[PATH_MAX] = "";
#ifdef __APPLE__
  uint32_t size = sizeof(result);
  if (_NSGetExecutablePath(result, &size) != 0)
    return ".";
#else
  const ssize_t count = readlink("/proc/self/exe", result, sizeof(result) - 1);
  if (count <= 0)
    return ".";
  result[count] = 0;
#endif
  return dirname(result);
}

void print_version() {
  cout << friendly_app_name << endl;
}

void show_help() {
  print_version();
  cout << endl << _("Options: ") << endl << endl
     << "\t" << "-f" << " " << _("to load files") << endl
     << "\t" << "-w" << " " << _("to start in window mode") << endl
     << "\t" << "-W" << " " << _("to start full screem") << endl
     << "\t" << "--min-key" << " " << _("to define min key") << endl
     << "\t" << "--max-key" << " " << _("to define max key") << endl
     << "\t" << "--lib-path" << " " << _("to define directory for music library") << endl
     << "\t" << "--reset-lib-path" << " " << _("reset directory for music library to ") << DataPaths::Music() << endl
#ifdef __APPLE__
     << "\t" << "--scale" << " " << _("to set the interface and text scale, from 1 to 4 (default 1), unless a size was chosen in the font picker") << endl
#else
     << "\t" << "--scale" << " " << _("to set the interface and text scale, from 1 to 4 (default 2), unless a size was chosen in the font picker") << endl
#endif
     << "\t" << "-h, --help" << " " << _("show this help") << endl
     << "\t" << "-v, --version" << " " << _("show linthesia version") << endl
     << endl;
}

bool has_invalid_options(int /* argc */, char *argv[]) {
  for (char **pargv = argv; *pargv != NULL; pargv++) {
    char i = *pargv[0];
    char* j = *pargv+1;
    if ((i == '-') && (strcmp(j, "f") != 0 &&
                       strcmp(j, "w") != 0 &&
                       strcmp(j, "W") != 0 &&
                       strcmp(j, "h") != 0 &&
                       strcmp(j, "v") != 0 &&
                       strcmp(j, "-min-key") != 0 &&
                       strcmp(j, "-max-key") != 0 &&
                       strcmp(j, "-help") != 0 &&
                       strcmp(j, "-scale") != 0 &&
                       strcmp(j, "-lib-path") != 0 &&
                       strcmp(j, "-reset-lib-path") != 0 &&
                       strcmp(j, "-version") != 0)) {
      cout << _("Invalid option: ") << *pargv << endl << endl;
      return true;
    }
  }
  return false;
}

int main(int argc, char *argv[]) {
#ifdef __ANDROID__
  AndroidFiles::LogOutput();
  AndroidFiles::AppFolders();
  AndroidFiles::Unpack();
#endif
  setlocale (LC_ALL, "");
  textdomain("linthesia");

  try {

#ifdef __ANDROID__
    // Deliver the back button (and the back gesture) as an AC_BACK key event,
    // handled as Escape to go back a screen, instead of letting Android quit the app
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
#endif

    if (SDL_Init(SDL_INIT_VIDEO) != 0)
      throw LinthesiaSDLError(_("error initializing SDL"));

    string file_opt("");

    UserSetting::Initialize();

    int show_help_exit_status = 0;
    bool invalid_options = has_invalid_options(argc, argv);
    if (invalid_options) {
      show_help_exit_status = 1;
    }

    if (invalid_options || cmdOptionExists(argv, argv+argc, "--help")
        || cmdOptionExists(argv, argv+argc, "-h")) {
      show_help();
      return show_help_exit_status;
    }

    if (cmdOptionExists(argv, argv+argc, "--version") || cmdOptionExists(argv, argv+argc, "-v")) {
      print_version();
      return 0;
    }

    if (cmdOptionExists(argv, argv+argc, "-f"))
      file_opt = string(getCmdOption(argv, argv + argc, "-f"));

    bool windowed = cmdOptionExists(argv, argv+argc, "-w");
    bool fullscreen = cmdOptionExists(argv, argv+argc, "-W");
    if (cmdOptionExists(argv, argv+argc, "--lib-path")) {
      // Absolute, since we change directory later
      const char *option = getCmdOption(argv, argv + argc, "--lib-path");
      char *real = option ? realpath(option, NULL) : NULL;
      const string path = real ? real : "";
      free(real);

      if (path.empty() || !MyMusic::IsDirectory(path)) {
        cout << _("--lib-path needs an existing directory") << endl;
        return 1;
      }

      UserSetting::Set(SONG_LIB_PATH_KEY, path);
      UserSetting::Set(SONG_LIB_DIR_SETTINGS_KEY, path);
    }
    if (cmdOptionExists(argv, argv+argc, "--reset-lib-path")) {
      UserSetting::Set(SONG_LIB_PATH_KEY, DataPaths::Music());
      UserSetting::Set(SONG_LIB_DIR_SETTINGS_KEY, DataPaths::Music());
    }

    // strip any leading or trailing quotes from the filename
    // argument (to match the format returned by the open-file
    // dialog later).
    if (file_opt.length() > 0 &&
        file_opt[0] == '\"')
      file_opt = file_opt.substr(1, file_opt.length() - 1);

    if (file_opt.length() > 0 &&
        file_opt[file_opt.length()-1] == '\"')
      file_opt = file_opt.substr(0, file_opt.length() - 1);
    
    // The whole path, since we change directory later
    char *real_song = realpath(file_opt.c_str(), NULL);
    const string song_path = real_song ? real_song : file_opt;
    free(real_song);

    Midi *midi = 0;

    // attempt to open the midi file given on the command line first
    if (file_opt != "") {
      try {
        midi = new Midi(Midi::ReadFromFile(file_opt));
        SongInstrument::ApplyRemembered(*midi);
      }

      catch (const MidiError &e) {
        string wrapped_description = STRING(_("Problem while loading file: ") <<
                                            file_opt <<
                                            "\n") + e.GetErrorDescription();
        Compatible::ShowError(wrapped_description);

        file_opt = "";
        midi = 0;
      }
    }

    /* Loading the Sqlite Library
    */
    string sqlite_db = UserSetting::Get(SQLITE_DB_KEY, "");

    if (sqlite_db.empty()) {
      // no user pref : let's create one ! In the home folder's .local,
      // made if it isn't there yet
      const string folder = string(g_get_home_dir()) + "/.local/linthesia";
      if (g_mkdir_with_parents(folder.c_str(), 0755) != 0) {
        fprintf(stderr, _("Error creating directory : %s\n"), folder.c_str());
        return 1;
      }
      sqlite_db = folder + "/music.sqlite";
      UserSetting::Set(SQLITE_DB_KEY, sqlite_db);
    }
    const char *sqlite_db_str = sqlite_db.c_str();

    if (sqlite3_open(sqlite_db_str, &db)) {
      fprintf(stderr, _("Can't open database: %s\n"), sqlite3_errmsg(db));
      return(0);
    } else {
      // fprintf(stderr, _("Opened database successfully\n"));
      sqlite3_close(db);
    }

    Progress::Open(UserSetting::Get(SQLITE_DB_KEY, ""));

#ifdef __APPLE__
    // macOS already enlarges everything on a Retina screen
    double scale = 1.0;
#elif defined(__ANDROID__)
    // As Android sizes its own: a point is a 160th of an inch, in quarter steps
    double scale = 1.0;
    float dpi = 0;
    if (SDL_GetDisplayDPI(0, &dpi, nullptr, nullptr) == 0 && dpi > 0)
      scale = max(1.0, floor(dpi / 160.0 * 4.0) / 4.0);
#else
    double scale = 2.0;
#endif
    if (cmdOptionExists(argv, argv+argc, "--scale")) {
      const char *scale_opt = getCmdOption(argv, argv+argc, "--scale");
      istringstream iss(scale_opt ? scale_opt : "");
      iss.imbue(locale::classic());
      if (!(iss >> scale) || !(scale >= 1.0 && scale <= 4.0)) {
        cout << _("--scale needs a number from 1 to 4") << endl;
        return 1;
      }
    }
    Compatible::SetRequestedUIScale(scale);

    // A size chosen in the font picker wins
    Appearance::LoadScale();
    scale = Compatible::GetRequestedUIScale();

    // Grow the window along with the interface, as far as the screen allows
    int default_sw = static_cast<int>(1280 * scale);
    int default_sh = static_cast<int>(720 * scale);
    SDL_Rect usable;
    if (SDL_GetDisplayUsableBounds(0, &usable) == 0) {
      default_sw = min(default_sw, usable.w);
      default_sh = min(default_sh, usable.h);
    }
    Uint32 flags = 0;

    // Lauch fullscreen if asked for it OR if neither fullllscreen and windowed is asked AND we are not in jail.
    bool injail = true; // FIXME : how to detect we are injail without doing something nasty ?
                        // Jail is launched by AppImage, within :
                        //   firejail --quiet --noprofile --net=none --appimage ./"$FILENAME" &

    // Otherwise, like the last time.
    if (fullscreen || (!windowed && (!injail || Compatible::WasFullscreen())))
      flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;

    // For when full screen is left
    flags |= SDL_WINDOW_RESIZABLE;

#ifdef __APPLE__
    // Every pixel of a Retina screen, so text is sharp
    flags |= SDL_WINDOW_ALLOW_HIGHDPI;
#endif
#ifdef __ANDROID__
    // The whole screen, as other games: Android's bars come back with a swipe
    flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
#endif

    sdl_window = SDL_CreateWindow(
        friendly_app_name.c_str(),         // window title
        SDL_WINDOWPOS_UNDEFINED,           // initial x position
        SDL_WINDOWPOS_UNDEFINED,           // initial y position
        default_sw,                        // width, in pixels
        default_sh,                        // height, in pixels
        flags                              // flags - see below
    );

    // Check that the window was successfully created
    if (sdl_window == NULL)
      throw LinthesiaSDLError(_("Could not create window"));


    if (!Renderer::Create(sdl_window))
      throw LinthesiaSDLError(_("Could not create GL Context"));

    {
      int w,h;
      SDL_GetWindowSize(sdl_window, &w, &h);
      Compatible::UpdateUIScale();
      const double ui_scale = Compatible::GetUIScale();
      state_manager = new GameStateManager(static_cast<int>(w / ui_scale),
                                           static_cast<int>(h / ui_scale));
    }
    struct stat st;
    if (chdir(getExePath().c_str()) != 0)
      cerr << "Could not change to the directory of the program" << endl;

    
    if (stat((DataPaths::Graphics() + "/linthesia.png").c_str(), &st) != 0) {
      throw LinthesiaError(_("FATAL : File not found : make install not done ?") +
                            DataPaths::Graphics() + "/linthesia.png");
    }

    int imgFlags = IMG_INIT_PNG;
    if( !( IMG_Init( imgFlags ) & imgFlags ) )
      throw LinthesiaSDLImageError(_("SDL_image could not initialize! SDL_image Error"));

    if (TTF_Init() == -1)
      throw LinthesiaSDLTTFError(_("error in TTF_Init"));

    Appearance::Load();

    std::string path = DataPaths::Graphics() + "/linthesia.png";
    SDL_Surface* image = IMG_Load(path.c_str());
    if (image == nullptr)
      throw LinthesiaSDLImageError(_("Unable to load image ") + path + _("! SDL_image Error"));

#ifndef __APPLE__
    // On macOS this would replace the Dock's rounded .icns with the raw square
    SDL_SetWindowIcon(sdl_window, image);
#endif

    // Init DHMS thread once for the whole program
    DpmsThread* dpms_thread = new DpmsThread();

    // do this after gl context is created (ie. after da realized)
    SharedState state;
    state.dpms_thread = dpms_thread;
    state.base_volume = VolumeSlider::Load();
    if (midi) {
      state.song_title = FileSelector::TrimFilename(file_opt);
      state.song_drill = Progress::DrillType(song_path);
      state.midi = midi;
      state_manager->SetInitialState(new TrackSelectionState(state));
    }
    else {
      // if midi couldn't be opened from command line filename or there
      // simply was no command line filename, use a song-lib.
      state_manager->SetInitialState(new SongLibState(state));
    }

    // get refresh rate from user settings
    int default_rate = 300;

    string user_rate = UserSetting::Get(REFRESH_RATE_KEY, "");

    if (user_rate.empty()) {
      user_rate = STRING(default_rate);
      UserSetting::Set(REFRESH_RATE_KEY, user_rate);
    }
    else {
      istringstream iss(user_rate);
      if (not (iss >> default_rate)) {
        Compatible::ShowError(_("Invalid setting for 'refresh_rate' key.\n\nReset to default value when reload."));
        UserSetting::Set(REFRESH_RATE_KEY, "");
      }
    }

    UserSetting::Set(MIN_KEY_KEY, "");
    UserSetting::Set(MAX_KEY_KEY, "");

    if (cmdOptionExists(argv, argv+argc, "--min-key")) {
      string min_key = STRING(getCmdOption(argv, argv + argc, "--min-key"));
      UserSetting::Set(MIN_KEY_KEY, min_key);
    }

    if (cmdOptionExists(argv, argv+argc, "--max-key")) {
      string max_key = STRING(getCmdOption(argv, argv + argc, "--max-key"));
      UserSetting::Set(MAX_KEY_KEY, max_key);
    }

    // Other Linthesias on the network: only when turned on (the Network
    // button in the header), since it tells the device's name
    Net::Discovery &discovery = Net::Local();
    Net::Session &session = Net::LocalSession();
    if (Net::Enabled())
      Net::StartLocal();

    DrawingArea da(sdl_window);
    da.on_configure_event();
    while (main_loop_running)
    {
      if (discovery.Update()) {
        cout << "Network: " << discovery.Peers().size() << " other Linthesia" << endl;
        for (const Net::Peer &peer : discovery.Peers())
          cout << "  " << peer.name << " (" << peer.platform << ") at " << peer.address << endl;
      }
      Invite::Update();
      NetworkPanel::TurnOffIfIdle(g_get_monotonic_time());
      if (session.Update()) {
        if (session.GetRole() == Net::Session::Joined)
          cout << "Session: joined " << session.HostName() << (session.Connected() ? "" : " (connecting)")
               << (session.Synced() ? ", clock within " + to_string(session.Uncertainty() / 1000) + " ms" : "") << endl;
        else
          cout << "Session: " << session.Members().size() << " joined this one" << endl;
      }
      Ensemble::Update();
      // Asleep, it would leave the others
      dpms_thread->keepAwake(session.Active());

      SDL_Event Event;
      while (SDL_PollEvent(&Event))
      {
        if (Event.type == SDL_QUIT)
        {
          main_loop_running = false;
        } else 
        {
          da.PollEvent(Event);
        }
      }
      da.GameLoop();
    }
    // Closing the window in the middle of a song still saves it
    PlayingState::SaveActive();
    Progress::Close();
    // Its library has threads of its own, to end before the program does
    Invite::Local().Cancel();
    session.Close();
    discovery.Stop();

    midiStop();
    window_state.Deactivate();

    Renderer::Destroy();
    SDL_DestroyWindow(sdl_window);
    delete dpms_thread;
    SDL_Quit();

    return 0;
  }
  catch (const LinthesiaError &e) {
    string wrapped_description = STRING(error_header1 <<
                                        error_header2 <<
                                        e.GetErrorDescription() <<
                                        error_footer);
    Compatible::ShowError(wrapped_description);
  }

  catch (const MidiError &e) {
    string wrapped_description = STRING(error_header1 <<
                                        " MIDI" <<
                                        error_header2 <<
                                        e.GetErrorDescription() <<
                                        error_footer);
    Compatible::ShowError(wrapped_description);
  }
  catch (const exception &e) {
    string wrapped_description = STRING(_("Linthesia detected an unknown "
                                        "problem and must close!  '") <<
                                        e.what() << "'" << error_footer);
    Compatible::ShowError(wrapped_description);
  }

  catch (...) {
    string wrapped_description = STRING(_("Linthesia detected an unknown "
                                        "problem and must close!") <<
                                        error_footer);
    Compatible::ShowError(wrapped_description);
  }

  return 1;
}

