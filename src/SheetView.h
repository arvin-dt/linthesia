// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __SHEET_VIEW_H
#define __SHEET_VIEW_H

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Renderer.h"
#include "SheetPages.h"
#include "TrackProperties.h"
#include "libmidi/Midi.h"

// The sheet music of a song, following it while it's played
class SheetView {
public:
  ~SheetView();

  // Off, above the falling notes, instead of them, or instead of them and
  // the keys
  enum Mode { Off, Above, Full, Only, ModeCount };

  // What the current profile last chose, for any song
  void Load();
  // For this song, or if it's never been chosen for it, for any
  void Load(const Midi &midi) { m_mode = Chosen(midi); }
  static Mode Chosen(const Midi &midi);
  // For this song, and the next one that has none
  static void Choose(const Midi &midi, Mode mode);

  Mode GetMode() const { return m_mode; }
  bool IsOn() const { return m_mode != Off; }
  // Instead of the falling notes, or also of the keys
  bool IsFull() const { return m_mode == Full || m_mode == Only; }
  // Without the keys, for who reads music
  bool IsOnly() const { return m_mode == Only; }

  // What the button that changes it says
  std::string ModeName() const;

  // Off, above the falling notes, instead of them, instead of them and the
  // keys, and off again
  void Toggle(const Midi &midi, const std::vector<Track::Properties> &tracks);

  // What's written of a song, with the tracks chosen for it
  static Notation::Score ScoreOf(const Midi &midi, const std::vector<Track::Properties> &tracks);

  // Whether it came with the game for those tracks, so it needs no MuseScore
  static bool IsBundled(const Midi &midi, const std::vector<Track::Properties> &tracks);

  // Or there from before, so it can be shown without MuseScore
  static bool IsThere(const Midi &midi, const std::vector<Track::Properties> &tracks);

  // If it's on and wasn't made yet
  void Open(const Midi &midi, const std::vector<Track::Properties> &tracks);

  // Of a song that changed, or was read again: made again by the next Open
  void Forget();

  // What there is, before anything that depends on it
  void SetSpace(int w, int h) { m_w = w; m_h = h; }

  void Update(microseconds_t time, microseconds_t frame_time);

  // It's there
  bool IsShown() const { return IsOn() && m_ready; }

  // Why it isn't, if it's on
  std::string Message() const;

  // What it takes of the space
  int Height() const;

  // In lines, until the song goes on or somewhere else
  void Scroll(double lines);
  void StopScrolling() { m_scrolled = false; }
  bool IsScrolled() const { return m_scrolled; }
  double LinesIn(int pixels) const;

  // The measure at a point of the space, or -1
  int MeasureFrom(int x, int y) const;
  microseconds_t Start(size_t measure) const { return m_starts[measure]; }
  size_t Measures() const { return m_starts.size(); }

  // Shown as the one that can be clicked, unless it's -1
  void SetHover(int measure) { m_hover = measure; }

  bool Contains(int x, int y) const { return IsShown() && x >= 0 && x < m_w && y >= 0 && y < Height(); }

  // Measures that have something between two times, if the second is later
  void SetSelection(microseconds_t from, microseconds_t to) { m_from = from; m_to = to; }
  bool IsSelected(size_t measure) const;

  // The song went somewhere else, but the lines stay where they are
  void Stay(microseconds_t time);

  // The one behind it
  static SDL_Color PaperColor();

  // The measure being played
  size_t MeasureAt(microseconds_t time) const;

  void Draw(Renderer &renderer, int x, int y);

private:

  // How large the lines are, how many there are and how far apart
  struct Layout { double scale; int rows, row; };
  Layout Place() const;
  double LastTop() const;

  void DrawLine(Renderer &renderer, size_t line, int x, double y, double scale, int top, int bottom);
  SDL_Texture *Texture(int page);

  Mode m_mode = Off;
  bool m_ready = false, m_free = false, m_scrolled = false;
  int m_w = 1, m_h = 1, m_hover = -1;
  microseconds_t m_time = 0, m_from = 0, m_to = 0;
  std::shared_ptr<SheetJob> m_job;
  std::vector<microseconds_t> m_starts;  // of the measures
  const Midi *m_midi = 0;

  size_t m_measure = 0;
  double m_line = 0;  // at the top, in between while it moves
  std::map<int, SDL_Texture *> m_textures;  // page -> texture
};

#endif // __SHEET_VIEW_H
