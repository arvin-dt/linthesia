// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __GAMESTATE_H
#define __GAMESTATE_H

#include <exception>
#include <string>
#include <map>

#include "Textures.h"
#include "CompatibleSystem.h"
#include "FrameCounter.h"
#include "FrameAverage.h"
#include "Renderer.h"

class GameStateError : public std::exception {
public:

  GameStateError(const std::string &error) throw() :
    m_error(error) {
  }

  virtual const char *what() const throw() {
    return m_error.c_str();
  }

  ~GameStateError() throw() {
  }

private:

  const std::string m_error;

  GameStateError operator=(const GameStateError&);
};

class GameStateManager;

enum GameKey {

  // Magic numbers (used in this app only)
  // Key combinations are packed into "unsigned integer"
  // So, each key should set its own bit
  KeySpace =   0x0001, //   0
  KeyEscape =  0x0002, //  10
  KeyUp =      0x0004, // 100 and so on
  KeyDown =    0x0008,
  KeyLeft =    0x0010,
  KeyRight =   0x0020,
  KeyEnter =   0x0040,

  KeyF6 =      0x0080,

  KeyGreater = 0x0100,
  KeyLess =    0x0200,

  KeyForward  = 0x0400,
  KeyBackward = 0x0800,

  KeyVolumeUp    = 0x1000,
  KeyVolumeDown  = 0x2000,

  KeyHome = 0x4000,

  KeySectionStart  = 0x8000,
  KeySectionEnd    = 0x10000,
  KeySectionRepeat = 0x20000,
  KeySectionClear  = 0x40000,

  KeySheet = 0x80000,
  KeyHands = 0x100000,
  KeyMode  = 0x200000,

  KeyBindings  = 0x400000,
  KeyLearn     = 0x800000,
  KeyYouPlay   = 0x1000000,
  KeyAuto      = 0x2000000,
  KeyHandLeft  = 0x4000000,
  KeyHandBoth  = 0x8000000,
  KeyHandRight = 0x10000000,
  KeyRemember  = 0x20000000,
  KeyRestart   = 0x40000000,
  KeySearch    = 0x80000000,
  KeyProgress  = 0x100000000,
  KeySong      = 0x200000000,

  // Only while something is typed, as Tab plays a note otherwise
  KeyTab       = 0x400000000,
  KeyBackTab   = 0x800000000,

  // Fewer or all controls below the keys, while playing
  KeyControls  = 0x1000000000,

  // The whole song as a section, repeated, or the section's repeat (R),
  // unless R is a note
  KeyRepeatSong = 0x2000000000,

  // Ctrl+N: the network's panel. Ctrl+M: Free Play's metronome.
  KeyNetwork = 0x4000000000,
  KeyClick = 0x8000000000
};

enum MouseButton {

  MouseLeft,
  MouseRight
};

struct MouseButtons {

  MouseButtons() :
    left(false), right(false) {
  }

  bool left;
  bool right;
};

struct MouseInfo {

  MouseInfo() :
    x(0), y(0) {
  }

  int x;
  int y;

  // Steps of the wheel, up if positive
  int wheel = 0;

  MouseButtons held;
  MouseButtons newPress;
  MouseButtons released;
};

// Fingers on a touch screen, and where they are
typedef std::map<long long, std::pair<int, int> > TouchMap;

class GameState {
public:

  // Don't initialize anything that is dependent
  // on the protected functions (GetStateWidth,
  // GetStateMicroseconds, etc) here.  Wait until
  // Init() to do that.
  GameState() :
    m_manager(0),
    m_state_microseconds(0),
    m_last_delta_microseconds(0) {
  }

  virtual ~GameState() {
  }

protected:

  // This is called just after the state's manager
  // is set for the first time
  virtual void Init() = 0;

  // Called every frame
  virtual void Update() = 0;

  // Call when state dimesnsions changed
  virtual void Resize() = 0;

  // Called when the game state is finished
  virtual void Finish() {};

  // Should it go on while the window is hidden?
  virtual bool RunsHidden() const { return false; }

  // The app went to the background (the screen locked, the cover closed):
  // what plays should pause, and wait to be resumed
  virtual void Interrupt() {}

  // Whether - and + on the computer's keyboard are notes, or change the volume
  virtual bool TypesNotes() const { return true; }

  // Called each frame.  Drawing bounds are [0,
  // GetStateWidth()) and [0, GetStateHeight())
  virtual void Draw(Renderer &renderer) const = 0;

  // How long has this state been running
  unsigned long GetStateMicroseconds() const {
    return m_state_microseconds;
  }

  // How much time elapsed since the last update
  unsigned long GetDeltaMicroseconds() const {
    return m_last_delta_microseconds;
  }

  int GetStateWidth() const;
  int GetStateHeight() const;

  // Once finished executing, use this to change
  // state to something new.  This can only be
  // called from inside Update().  After calling
  // this function, you're guaranteed that the only
  // function that will still be called (before
  // the destructor) is Draw().  You *must* be able
  // to continue supporting Draw() after you call
  // this function.
  //
  // new_state *must* be dynamically allocated and
  // by calling this function you hand off ownership
  // of the memory to the state handling subsystem.
  void ChangeState(GameState *new_state);

  Tga *GetTexture(Texture tex_name, bool smooth = false) const;

  // These are usable inside Update()
  bool IsKeyPressed(GameKey key) const;
  const MouseInfo &Mouse() const;
  const TouchMap &Touches() const;
  bool IsMouseTouch() const;

private:

  void SetManager(GameStateManager *manager);
  GameStateManager *m_manager;

  void UpdateStateMicroseconds(unsigned long delta_us) {
    m_state_microseconds += delta_us;
    m_last_delta_microseconds = delta_us;
  }

  unsigned long m_state_microseconds;
  unsigned long m_last_delta_microseconds;

  friend class GameStateManager;
};

// Your app calls this from the top level
class GameStateManager {
public:

  GameStateManager(int screen_width, int screen_height) :
    m_next_state(0),
    m_current_state(0),
    m_last_microseconds(Compatible::GetMicroseconds()),
    m_key_presses(0),
    m_last_key_presses(0),
    m_inside_update(false),
    m_fps(500.0),
    m_frameavg(5),
    m_show_fps(false),
    m_screen_x(screen_width),
    m_screen_y(screen_height) {
  }

  ~GameStateManager();

  // first_state must be dynamically allocated.
  // GameStateManager takes ownership of the memory
  // from this point forward.
  void SetInitialState(GameState *first_state);

  void KeyPress(GameKey key);
  bool IsKeyPressed(GameKey key) const;
  bool IsKeyReleased(GameKey key) const;

  void MousePress(MouseButton button);
  void MouseRelease(MouseButton button);
  void MouseWheel(int steps) { m_mouse.wheel += steps; }
  void MouseMove(int x, int y);
  const MouseInfo &Mouse() const { return m_mouse; }

  // The first finger moves the mouse too
  void SetTouch(long long finger, int x, int y) { m_touches[finger] = std::make_pair(x, y); }
  void EndTouch(long long finger) { m_touches.erase(finger); }
  void ClearTouches() { m_touches.clear(); }
  const TouchMap &Touches() const { return m_touches; }
  void SetMouseTouch(bool touch) { m_mouse_touch = touch; }
  bool IsMouseTouch() const { return m_mouse_touch; }

  bool RunsHidden() const { return m_current_state && m_current_state->RunsHidden(); }
  void Interrupt() { if (m_current_state) m_current_state->Interrupt(); }
  bool TypesNotes() const { return !m_current_state || m_current_state->TypesNotes(); }

  void Update(bool skip_this_update);
  void Draw(Renderer &renderer);

  void ChangeState(GameState *new_state);

  Tga *GetTexture(Texture tex_name, bool smooth) const;

  int GetStateWidth() const { return m_screen_x; }
  int GetStateHeight() const { return m_screen_y; }

  void SetStateDimensions(int w, int h);

private:
  GameState *m_next_state;
  GameState *m_current_state;

  unsigned long m_last_microseconds;
  unsigned long m_key_presses;
  unsigned long m_last_key_presses;

  bool m_inside_update;

  MouseInfo m_mouse;
  TouchMap m_touches;
  bool m_mouse_touch = false;

  FrameCounter m_fps;
  FrameAverage m_frameavg;
  bool m_show_fps;

  int m_screen_x;
  int m_screen_y;

  mutable std::map<Texture, Tga*> m_textures;
};

#endif // __GAMESTATE_H

