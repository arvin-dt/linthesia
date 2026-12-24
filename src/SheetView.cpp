// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "SheetView.h"
#include "SheetMusic.h"
#include "Appearance.h"
#include "OSGraphics.h"
#include "Renderer.h"
#include "ProfileSettings.h"
#include "SheetTracks.h"
#include "Progress.h"
#include "TextWriter.h"

#include <algorithm>
#include <cmath>

using namespace std;

const static char *FileName = "sheet.ini";
const static char *Group = "sheet";

// Parts of the space that it may take, with two lines or one
const static double TwoLines = 0.55, OneLine = 0.5;

// Smaller than this (of 200 points per inch), it can't be read
const static double SmallestScale = 0.36;

const static int Gap = 8;

// Of a beat, like for Notation
const static double Early = 0.1;

SheetView::~SheetView() {
  for (const auto &t : m_textures)
    SDL_DestroyTexture(t.second);
}

// Each song has a group of its own, by its notes, beside the one for any song
const static char *ModeNames[SheetView::ModeCount] = { "off", "above", "full", "only" };

static SheetView::Mode AnySong(GKeyFile *file) {
  if (!g_key_file_get_boolean(file, Group, "on", nullptr))
    return SheetView::Off;
  return g_key_file_get_boolean(file, Group, "only", nullptr) ? SheetView::Only :
         g_key_file_get_boolean(file, Group, "full", nullptr) ? SheetView::Full : SheetView::Above;
}

void SheetView::Load() {
  GKeyFile *file = g_key_file_new();
  m_mode = ProfileSettings::ReadOwn(file, FileName) ? AnySong(file) : Off;
  g_key_file_free(file);
}

SheetView::Mode SheetView::Chosen(const Midi &midi) {
  GKeyFile *file = g_key_file_new();
  Mode mode = Off;
  if (ProfileSettings::ReadOwn(file, FileName)) {
    mode = AnySong(file);
    gchar *name = g_key_file_get_string(file, Progress::SongId(midi.Notes()).c_str(), "mode", nullptr);
    for (int m = 0; name && m < ModeCount; ++m)
      if (string(name) == ModeNames[m])
        mode = static_cast<Mode>(m);
    g_free(name);
  }
  g_key_file_free(file);
  return mode;
}

void SheetView::Choose(const Midi &midi, Mode mode) {
  GKeyFile *file = g_key_file_new();
  if (ProfileSettings::ReadOwn(file, FileName)) {
    g_key_file_set_boolean(file, Group, "on", mode != Off);
    g_key_file_set_boolean(file, Group, "full", mode == Full || mode == Only);
    g_key_file_set_boolean(file, Group, "only", mode == Only);
    g_key_file_set_string(file, Progress::SongId(midi.Notes()).c_str(), "mode", ModeNames[mode]);
    ProfileSettings::WriteOwn(file, FileName);
  }
  g_key_file_free(file);
}

void SheetView::Toggle(const Midi &midi, const vector<Track::Properties> &tracks) {
  m_mode = static_cast<Mode>((m_mode + 1) % ModeCount);
  m_scrolled = false;
  Choose(midi, m_mode);
  Open(midi, tracks);
}

string SheetView::ModeName() const {
  return m_mode == Full ? "Full sheet" : m_mode == Only ? "Sheet only" : "Sheet";
}

void SheetView::Forget() {
  for (const auto &t : m_textures)
    SDL_DestroyTexture(t.second);
  m_textures.clear();
  m_job.reset();
  m_ready = false;
  m_starts.clear();
  m_midi = 0;
  m_measure = 0;
}

Notation::Score SheetView::ScoreOf(const Midi &midi, const vector<Track::Properties> &tracks) {
  return Notation::FromMidi(midi, "", SheetTracks::Choose(midi, tracks, SheetTracks::All()));
}

bool SheetView::IsBundled(const Midi &midi, const vector<Track::Properties> &tracks) {
  return SheetJob::IsBundled(ScoreOf(midi, tracks));
}

bool SheetView::IsThere(const Midi &midi, const vector<Track::Properties> &tracks) {
  const Notation::Score score = ScoreOf(midi, tracks);
  return SheetJob::IsBundled(score) || SheetJob::IsKept(score);
}

void SheetView::Open(const Midi &midi, const vector<Track::Properties> &tracks) {
  if (!IsOn() || m_job)
    return;

  m_midi = &midi;
  const Notation::Score score = ScoreOf(midi, tracks);
  m_free = score.free;
  m_job = SheetJob::Start(score);
}

void SheetView::Update(microseconds_t time, microseconds_t frame_time) {
  if (m_job && m_job->IsDone() && !m_ready && !m_job->Pages().measures.empty()) {
    // By the song's own tempo, which may change
    for (const SheetPages::Measure &m : m_job->Pages().measures) {
      microseconds_t start = m_midi->TimeOfBeat(m.beat);

      // With its first notes, which may be a little early
      const microseconds_t early = m.beat > Early ? m_midi->TimeOfBeat(m.beat - Early) : start;
      TranslatedNote from = TranslatedNote();
      from.start = early + 1;
      const auto note = m_midi->Notes().lower_bound(from);
      if (note != m_midi->Notes().end())
        start = min(start, note->start);
      m_starts.push_back(start);
    }
    m_ready = true;
    m_measure = MeasureAt(time);
    m_line = m_job->Pages().measures[m_measure].line;
  }
  if (!m_ready)
    return;

  m_measure = MeasureAt(time);
  if (time != m_time)
    m_scrolled = false;
  m_time = time;
  if (m_scrolled)
    return;

  const double line = m_job->Pages().measures[m_measure].line;
  const double step = frame_time / 200000.0;

  // Far away, such as after going back, there's nothing to follow
  if (fabs(line - m_line) > 1.01)
    m_line = line;
  else
    m_line += max(-step, min(step, line - m_line));
}

string SheetView::Message() const {
  if (!IsOn() || m_ready)
    return "";
  if (m_free)
    return "This song was played freely, so its sheet can't be followed";
  if (m_job && m_job->IsDone())
    return SheetMusic::Available() ? "The sheet music couldn't be made"
                                   : "Without MuseScore, only the tracks a song starts with have sheet music";
  return "Making the sheet music...";
}

size_t SheetView::MeasureAt(microseconds_t time) const {
  // The position is one less than it should be at the start of a bar
  const size_t after = upper_bound(m_starts.begin(), m_starts.end(), time + 1) - m_starts.begin();
  return after > 0 ? after - 1 : 0;
}

SheetView::Layout SheetView::Place() const {
  const int count = static_cast<int>(m_job->Pages().lines.size());
  int width = 1, height = 1;
  for (const SheetPages::Line &l : m_job->Pages().lines) {
    width = max(width, l.right - l.left);
    height = max(height, l.bottom - l.top);
  }

  // As wide as it can be, but two lines are better than one
  const double widest = min(1.0, static_cast<double>(m_w) / width);
  const double part = IsFull() ? 1.0 : TwoLines;
  Layout l;
  l.rows = min(2, count);
  l.scale = min(widest, (m_h * part / l.rows - Gap) / height);
  if (l.rows == 2 && l.scale < SmallestScale) {
    l.rows = 1;
    l.scale = min(widest, (m_h * (IsFull() ? 1.0 : OneLine) - Gap) / height);
  }
  l.scale = max(0.05, l.scale);
  l.row = static_cast<int>(height * l.scale) + Gap;

  // All the space, for as many as there's room for
  if (IsFull()) {
    l.rows = max(1, min(count, m_h / l.row));
    l.row = max(l.row, m_h / l.rows);
  }
  return l;
}

// Never past the end, so the last line isn't alone
double SheetView::LastTop() const {
  return max(0.0, static_cast<double>(m_job->Pages().lines.size()) - Place().rows);
}

int SheetView::Height() const {
  if (!IsShown())
    return 0;
  if (IsFull())
    return m_h;

  const Layout l = Place();
  return l.rows * l.row;
}

void SheetView::Scroll(double lines) {
  if (!IsShown())
    return;

  m_line = max(0.0, min(LastTop(), min(LastTop(), m_line) + lines));
  m_scrolled = true;
}

void SheetView::Stay(microseconds_t time) {
  Scroll(0);
  m_time = time;
  if (m_ready)
    m_measure = MeasureAt(time);
}

bool SheetView::IsSelected(size_t measure) const {
  return m_to > m_from && m_starts[measure] < m_to &&
         (measure + 1 >= m_starts.size() || m_starts[measure + 1] > m_from);
}

int SheetView::MeasureFrom(int x, int y) const {
  if (!IsShown() || x < 0 || x >= m_w || y < 0 || y >= Height())
    return -1;

  const SheetPages &pages = m_job->Pages();
  const Layout l = Place();
  const size_t index = static_cast<size_t>(min(LastTop(), m_line) + static_cast<double>(y) / l.row);
  if (index >= pages.lines.size())
    return -1;

  // The same as where it's drawn
  const SheetPages::Line &line = pages.lines[index];
  const double left = (m_w - (line.right - line.left) * l.scale) / 2;
  const double page_x = line.left + (x - left) / l.scale;
  for (size_t i = 0; i < pages.measures.size(); ++i) {
    const SheetPages::Measure &m = pages.measures[i];
    if (static_cast<size_t>(m.line) == index && page_x >= m.x && page_x < m.x + m.w)
      return static_cast<int>(i);
  }
  return -1;
}

double SheetView::LinesIn(int pixels) const {
  return IsShown() ? static_cast<double>(pixels) / Place().row : 0;
}

SDL_Color SheetView::PaperColor() {
  return Appearance::IsLight() ? Renderer::ToColor(0xFA, 0xFA, 0xF6) : Renderer::ToColor(0x20, 0x20, 0x20);
}

SDL_Texture *SheetView::Texture(int page) {
  const auto found = m_textures.find(page);
  if (found != m_textures.end())
    return found->second;

  // The one before, and the next one
  if (m_textures.size() >= 3) {
    auto far = m_textures.begin();
    for (auto i = m_textures.begin(); i != m_textures.end(); ++i)
      if (abs(i->first - page) > abs(far->first - page))
        far = i;
    SDL_DestroyTexture(far->second);
    m_textures.erase(far);
  }

  const SheetPages::Page &p = m_job->Pages().pages[page];
  // White, as much as there's ink: tinted by the color of the ink when drawn
  vector<Uint32> pixels(static_cast<size_t>(p.width) * p.height);
  for (size_t i = 0; i < pixels.size(); ++i)
    pixels[i] = (static_cast<Uint32>(p.ink[i]) << 24) | 0xFFFFFF;
  SDL_Texture *texture = SDL_CreateTexture(Renderer::Sdl(), SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC,
                                           p.width, p.height);
  if (texture) {
    SDL_UpdateTexture(texture, nullptr, pixels.data(), p.width * 4);
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
  }
  return m_textures[page] = texture;
}

// Only what is between top and bottom
void SheetView::DrawLine(Renderer &renderer, size_t index, int x, double y, double scale, int top, int bottom) {
  const SheetPages &pages = m_job->Pages();
  const SheetPages::Line &line = pages.lines[index];

  const auto clip = [&](double v) { return max<double>(top, min<double>(bottom, v)); };
  SDL_Color color = Renderer::ToColor(252, 175, 62);
  const auto mark = [&](const SheetPages::Measure &m, int alpha) {
    if (static_cast<size_t>(m.line) != index)
      return;
    const int from = static_cast<int>(clip(y)), to = static_cast<int>(clip(y + (line.bottom - line.top) * scale));
    renderer.ForceTexture(0);
    renderer.SetColor(color.r, color.g, color.b, alpha);
    renderer.DrawQuad(x + static_cast<int>((m.x - line.left) * scale), from, static_cast<int>(m.w * scale), to - from);
  };
  for (size_t i = 0; i < pages.measures.size(); ++i)
    if (IsSelected(i))
      mark(pages.measures[i], 0x38);

  color = Renderer::ToColor(114, 159, 207);
  mark(pages.measures[m_measure], 0x60);
  if (m_hover >= 0 && m_hover < static_cast<int>(pages.measures.size()) && m_hover != static_cast<int>(m_measure))
    mark(pages.measures[m_hover], 0x28);

  const SheetPages::Page &page = pages.pages[line.page];
  const double y1 = clip(y), y2 = clip(y + (line.bottom - line.top) * scale);
  if (y2 <= y1)
    return;

  const double u1 = static_cast<double>(line.left) / page.width, u2 = static_cast<double>(line.right) / page.width;
  const double v1 = (line.top + (y1 - y) / scale) / page.height, v2 = (line.top + (y2 - y) / scale) / page.height;
  const double x2 = x + (line.right - line.left) * scale;

  renderer.SetColor(Appearance::IsLight() ? Renderer::ToColor(0x10, 0x10, 0x10) : Renderer::ToColor(0xF0, 0xF0, 0xF0));
  Renderer::DrawTexture(Texture(line.page), x, y1, x2, y2, u1, v1, u2, v2);
}

void SheetView::Draw(Renderer &renderer, int x, int y) {
  const SheetPages &pages = m_job->Pages();
  const Layout l = Place();
  const int height = Height();

  renderer.ForceTexture(0);
  renderer.SetColor(PaperColor());
  renderer.DrawQuad(x, y, m_w, height);

  const double at = min(LastTop(), m_line);
  for (size_t i = static_cast<size_t>(at); i < pages.lines.size() && i < at + l.rows; ++i) {
    const SheetPages::Line &line = pages.lines[i];
    const double line_height = (line.bottom - line.top) * l.scale;
    const int left = x + static_cast<int>((m_w - (line.right - line.left) * l.scale) / 2);
    DrawLine(renderer, i, left, y + (i - at) * l.row + (l.row - line_height) / 2, l.scale, y, y + height);
  }
  renderer.SetColor(White);
}
