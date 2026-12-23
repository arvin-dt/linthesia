// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "KeyboardDisplay.h"
#include "TrackProperties.h"
#include "TrackStore.h"
#include "KeyArt.h"
#include "Backdrop.h"
#include "Appearance.h"
#include "CompatibleSystem.h"
#include "LinthesiaError.h"
#include "StringUtil.h"

#include "Renderer.h"
#include "Textures.h"
#include "Tga.h"

using namespace std;

const KeyboardDisplay::NoteTexDimensions KeyboardDisplay::WhiteNoteDimensions = { 32, 128, 4, 25, 22, 28, 93, 100, 0 };
const KeyboardDisplay::NoteTexDimensions KeyboardDisplay::BlackNoteDimensions = { 32,  64, 8, 20,  3,  8, 49,  55, 0 };

struct KeyTexDimensions {
  int tex_width;
  int tex_height;

  int left;
  int right;

  int top;
  int bottom;
};

const KeyboardDisplay::KeyTexDimensions KeyboardDisplay::BlackKeyDimensions = { 32, 128, 8, 20, 15, 109 };

KeyboardDisplay::KeyboardDisplay(const Keyboard& keyboard, int pixelWidth, int pixelHeight) :
  m_keyboard(keyboard),
  m_width(pixelWidth),
  m_height(pixelHeight) {
  }

KeyboardDisplay::KeySizes KeyboardDisplay::GetKeySizes() const {

  // Source: Measured from Yamaha P-70
  const static double WhiteWidthHeightRatio = 6.8181818;
  const static double BlackWidthHeightRatio = 7.9166666;
  const static double WhiteBlackWidthRatio = 0.5454545;
  constexpr double MaxKeyboardRatio = 0.25; // the keyboard cannot take more than 25% of the height of the screen

  const int white_key_count = m_keyboard.GetWhiteKeyCount();

  // Calculate the largest white key size we can, and then
  // leave room for a single pixel space between each key
  int white_width = (m_width / white_key_count) - 1;
  int white_space = 1;

  int white_height = static_cast<int>(white_width * WhiteWidthHeightRatio);
  double white_height_ratio = white_height * 1.0 / m_height;
  double height_scale = 1.0;
  if (white_height_ratio > MaxKeyboardRatio)
  {
    height_scale = MaxKeyboardRatio / white_height_ratio;
    white_height = static_cast<int>(white_width * WhiteWidthHeightRatio * height_scale);
  }

  const int black_width = static_cast<int>(white_width * WhiteBlackWidthRatio);
  const int black_height = static_cast<int>(black_width * BlackWidthHeightRatio * height_scale);
  const int black_offset = white_width - (black_width / 2);

  // The dimensions given to the keyboard object are bounds.  Because of pixel
  // rounding, the keyboard will usually occupy less than the maximum in
  // either direction.
  //
  // So, we just try to center the keyboard inside the bounds.
  const int final_width = (white_width + white_space) * white_key_count;
  const int x_offset = (m_width - final_width) / 2;
  const int y_offset = (m_height - white_height);

  return { white_width, white_space, white_height, black_width, black_height, black_offset, x_offset, y_offset };
}

int KeyboardDisplay::NoteAt(int x, int y, int point_x, int point_y) const {
  // From A to G, above the C of its octave
  const static int Semitones[] = { 9, 11, 0, 2, 4, 5, 7 };

  const KeySizes s = GetKeySizes();
  const int count = m_keyboard.GetWhiteKeyCount();
  const int step = s.white_width + s.white_space;
  const int key_x = point_x - x - s.x_offset;
  const int key_y = point_y - y - s.y_offset;
  if (step <= 0 || key_x < 0 || key_x >= step * count || key_y < 0 || key_y >= s.white_height)
    return -1;

  // C begins the octave, two letters after A
  const int first_letter = m_keyboard.GetStartingNote() - 'A';
  const auto note = [&](int key) {
    const int letters = first_letter + key;
    const int octave = m_keyboard.GetStartingOctave() + (letters + 5) / 7 - (first_letter + 5) / 7;
    return (octave + 1) * 12 + Semitones[letters % 7];
  };

  const int white = key_x / step;
  if (key_y < s.black_height) {
    // The black keys on both sides
    for (int key = max(0, white - 1); key <= white && key < count - 1; ++key) {
      const int letter = (first_letter + key) % 7;
      const bool has_black = (letter != 1 && letter != 4);
      const int left = key * step + s.black_offset;
      if (has_black && key_x >= left && key_x < left + s.black_width)
        return note(key) + 1;
    }
  }

  return note(white);
}

void KeyboardDisplay::DrawMarks(Renderer &renderer, int x, int y, const map<int, Track::TrackColor> &marks) const {
  const static bool Black[12] = { false, true, false, true, false, false, true, false, true, false, true, false };
  const KeySizes s = GetKeySizes();
  const int start = x + s.x_offset, end = start + (s.white_width + s.white_space) * m_keyboard.GetWhiteKeyCount();
  for (const auto &mark : marks) {
    const int note = mark.first;
    if (note < m_keyboard.GetMinPlayableNote() || note > m_keyboard.GetMaxPlayableNote())
      continue;
    const bool black = Black[note % 12];
    // Across the key where only it is: the front of a white one
    const int scan_y = y + s.y_offset + (black ? s.black_height / 2 : s.white_height - 6);
    int left = -1, right = -1;
    for (int kx = start; kx < end; ++kx) {
      if (NoteAt(x, y, kx, scan_y) == note) {
        if (left < 0)
          left = kx;
        right = kx;
      }
      else if (left >= 0)
        break;
    }
    if (left < 0)
      continue;
    // A white key's above its name, and below the black keys if there's room
    const int keys_top = y + s.y_offset;
    const int name_top = keys_top + s.white_height - GetNoteNameFontSize(s.white_width) - 12;
    const int bottom = black ? keys_top + s.black_height - 6 : name_top - 4;
    const int room = black ? s.black_height - 8 : bottom - (keys_top + s.black_height + 4);
    const int size = max(4, min(min(16, right - left - 3), room > 4 ? room : 16));
    const int dot_x = (left + right + 1 - size) / 2, dot_y = bottom - size;
    renderer.ForceTexture(0);
    renderer.SetColor(Renderer::ToColor(0x18, 0x18, 0x18));
    renderer.DrawQuad(dot_x - 2, dot_y - 2, size + 4, size + 4);
    renderer.SetColor(Track::ColorNoteWhite[mark.second]);
    renderer.DrawQuad(dot_x, dot_y, size, size);
  }
  renderer.SetColor(White);
}

bool KeyboardDisplay::NoteColumn(int x, int note, int &middle, int &width) const {
  const KeySizes sizes = GetKeySizes();
  TranslatedNote probe;
  probe.note_id = note;
  probe.start = 0;
  probe.end = 1;
  NoteBox box;
  if (!GetNoteBox(probe, sizes, x + sizes.x_offset, 0, 1000000, 0, box))
    return false;
  middle = box.x + box.w / 2;
  width = box.w;
  return true;
}

int KeyboardDisplay::KeysTop(int y) const {
  return y + GetKeySizes().y_offset;
}

int KeyboardDisplay::KeyLeft(int x, int note) const {
  const KeySizes s = GetKeySizes();
  const int left = x + s.x_offset;
  const int right = left + (s.white_width + s.white_space) * m_keyboard.GetWhiteKeyCount();

  for (int key_x = left; key_x < right; ++key_x)
    if (NoteAt(x, 0, key_x, s.y_offset) >= note)
      return key_x;

  return right;
}

void KeyboardDisplay::Draw(Renderer &renderer, const Tga *key_tex[2], int x, int y,
                           const TranslatedNoteSet &notes, microseconds_t show_duration, microseconds_t current_time,
                           const vector<Track::Properties> &track_properties,
                           const MidiEventMicrosecondList &bar_line_usecs) {

  const int white_key_count = m_keyboard.GetWhiteKeyCount();
  const KeySizes sizes = GetKeySizes();
  const int white_width = sizes.white_width, white_space = sizes.white_space, white_height = sizes.white_height;
  const int black_width = sizes.black_width, black_height = sizes.black_height, black_offset = sizes.black_offset;
  const int x_offset = sizes.x_offset, y_offset = sizes.y_offset;
  const int final_width = (white_width + white_space) * white_key_count;

  // Give the notes a little more room to work with so they can roll under
  // the keys without distortion
  const int y_roll_under = white_height*3/4;

  // Symbolic names for the arbitrary array passed in here
  enum { Rail, Shadow };

  // Draw background for falling notes
  DrawGuides(renderer, white_key_count, white_width, white_space, x + x_offset, y, y_offset);

  // Draw tempo bars
  DrawBars(renderer, x+x_offset, y, y_offset, y_roll_under, final_width,
           show_duration, current_time, bar_line_usecs);

  // The notes themselves and the black keys are made at the size they're
  // shown, in pixels of the screen
  const double ui_scale = Compatible::GetUIScale();
  const auto sized = [&](const NoteTexDimensions &d, int width, NoteTexDimensions &out) {
    const double k = min(8.0, max(1.0, ui_scale * width / (d.right - d.left)));
    // Top and bottom stop growing with wide keys, so a short note stays short
    const double widest = min(width, KeyArt::WidestDetail);
    const double ky = min(8.0, max(1.0, ui_scale * widest / (d.right - d.left)));
    const auto n = [k](int v) { return static_cast<int>(lround(v * k)); };
    const auto m = [ky](int v) { return static_cast<int>(lround(v * ky)); };
    out = { n(d.tex_width), m(d.tex_height), n(d.left), n(d.right),
            m(d.crown_start), m(d.crown_end), m(d.heel_start), m(d.heel_end),
            widest / (d.right - d.left) / ky };
    return KeyArt::Notes(Appearance::GetNoteStyle(), &d == &BlackNoteDimensions, out.tex_width, out.tex_height,
                         out.left, out.right, out.crown_start, out.heel_end, out.crown_end, out.heel_start);
  };
  NoteTexDimensions white_art, black_art;
  const Tga *white_tex = sized(WhiteNoteDimensions, white_width + 2, white_art);
  const Tga *black_tex = sized(BlackNoteDimensions, black_width + 2, black_art);
  renderer.SetColor(Renderer::ToColor(255, 255, 255));
  DrawNotePass(renderer, white_tex, black_tex, x + x_offset, y, notes, show_duration,
               current_time, track_properties, white_art, black_art);

  const int ActualKeyboardWidth = white_width*white_key_count + white_space*(white_key_count-1);

  // Black out the background of where the keys are about to appear
  renderer.SetColor(Renderer::ToColor(0, 0, 0));
  renderer.DrawQuad(x + x_offset, y+y_offset, ActualKeyboardWidth, white_height);

  DrawShadow(renderer, key_tex[Shadow], x+x_offset, y+y_offset+white_height - 10, ActualKeyboardWidth);
  DrawWhiteKeys(renderer, false, white_key_count, white_width, white_height, white_space, x+x_offset, y+y_offset);
  DrawBlackKeys(renderer, false, white_key_count, white_width,
                black_width, black_height, white_space, x+x_offset, y+y_offset, black_offset);
  DrawShadow(renderer, key_tex[Shadow], x+x_offset, y+y_offset, ActualKeyboardWidth);
  DrawRail(renderer, key_tex[Rail], x+x_offset, y+y_offset, ActualKeyboardWidth);

  // Top of the screen shadow and rail
   DrawShadow(renderer, key_tex[Shadow], x+x_offset, y, ActualKeyboardWidth+1);
   DrawRail(renderer, key_tex[Rail], x+x_offset, y, ActualKeyboardWidth+1);
}

void KeyboardDisplay::DrawWhiteKeys(Renderer &renderer, bool active_only, int key_count, int key_width, int key_height,
                                    int key_space, int x_offset, int y_offset) const {
  SDL_Color white = Renderer::ToColor(255, 255, 255);

  char current_white = m_keyboard.GetStartingNote();
  int current_octave = m_keyboard.GetStartingOctave();
  for (int i = 0; i < key_count; ++i) {

    // Check to see if this is one of the active notes
    const string note_name = STRING(current_white << current_octave);

    KeyNames::const_iterator find_result = m_active_keys.find(note_name);
    bool active = (find_result != m_active_keys.end());

    SDL_Color c = white;
    if (active)
      c = Track::ColorNoteWhite[find_result->second];

    if ((active_only && active) || !active_only) {
      renderer.SetColor(c);

      const int key_x = i * (key_width + key_space) + x_offset;
      renderer.DrawQuad(key_x, y_offset, key_width, key_height);
      
      const SDL_Color text_color1 (Renderer::ToColor(0x50,0x50,0x50));
      int font_size = GetNoteNameFontSize(key_width);
      TextWriter title(key_x + (key_width - font_size) / 2, y_offset + key_height - font_size - 8, renderer, false, font_size);
      title.keep_colors() << Text(note_name.c_str(), text_color1);
    }

    current_white++;

    if (current_white == 'H')
      current_white = 'A';

    if (current_white == 'C')
      current_octave++;
   }

  renderer.SetColor(white);
}

void KeyboardDisplay::DrawBlackKey(Renderer &renderer, const Tga *tex, const KeyTexDimensions &tex_dimensions,
                                   int x, int y, int w, int h, Track::TrackColor color) const {

  const KeyTexDimensions &d = tex_dimensions;

  const int tex_w = d.right - d.left;
  const double width_scale = double(w) / double(tex_w);
  const double full_tex_width = d.tex_width * width_scale;
  const double left_offset = d.left * width_scale;

  const int src_x = (int(color) * d.tex_width);
  const int dest_x = int(x - left_offset) - 1;
  const int dest_w = int(full_tex_width);

  const int tex_h = d.bottom - d.top;
  const double height_scale = double(h) / double(tex_h);
  const double full_tex_height = d.tex_height * height_scale;
  const double top_offset = d.top * height_scale;

  const int dest_y = int(y - top_offset) - 1;
  const int dest_h = int(full_tex_height);

  renderer.DrawStretchedTga(tex, dest_x, dest_y, dest_w, dest_h, src_x, 0, d.tex_width, d.tex_height);
}

void KeyboardDisplay::DrawBlackKeys(Renderer &renderer, bool active_only, int white_key_count,
                                    int white_width, int black_width, int black_height, int key_space,
                                    int x_offset, int y_offset, int black_offset) const {

  // Made to measure, a cell for each color
  const KeyTexDimensions &base = BlackKeyDimensions;
  const double ui_scale = Compatible::GetUIScale();
  const double kx = min(8.0, max(1.0, ui_scale * black_width / (base.right - base.left)));
  const double ky = min(8.0, max(1.0, ui_scale * black_height / (base.bottom - base.top)));
  const auto nx = [kx](int v) { return static_cast<int>(lround(v * kx)); };
  const auto ny = [ky](int v) { return static_cast<int>(lround(v * ky)); };
  const KeyTexDimensions art = { nx(base.tex_width), ny(base.tex_height), nx(base.left), nx(base.right),
                                 ny(base.top), ny(base.bottom) };
  const Tga *tex = KeyArt::BlackKeys(art.tex_width, art.tex_height, art.left, art.right, art.top, art.bottom);

  char current_white = m_keyboard.GetStartingNote();
  int current_octave = m_keyboard.GetStartingOctave();
  for (int i = 0; i < white_key_count; ++i) {
    // Don't allow a very last black key
    if (i == white_key_count - 1)
      break;

    switch (current_white) {
    case 'A':
    case 'C':
    case 'D':
    case 'F':
    case 'G': {
      // Check to see if this is one of the active notes
      const string note_name = STRING(current_white << '#' << current_octave);

      KeyNames::const_iterator find_result = m_active_keys.find(note_name);
      bool active = (find_result != m_active_keys.end());

      // In this case, MissedNote isn't actually MissedNote.  In the black key
      // texture we use this value (which doesn't make any sense in this context)
      // as the default "Black" color.
      Track::TrackColor c = Track::MissedNote;
      if (active)
        c = find_result->second;

      if (!active_only || (active_only && active)) {
        const int start_x = i * (white_width + key_space) + x_offset + black_offset;
        DrawBlackKey(renderer, tex, art, start_x, y_offset, black_width, black_height, c);
      }
    }

    }

    current_white++;
    if (current_white == 'H')
      current_white = 'A';

    if (current_white == 'C')
      current_octave++;
  }
}

void DrawWidthStretched(Renderer &renderer, const Tga *tex, int x, int y, int width) {

  renderer.DrawStretchedTga(tex, x, y, width, tex->GetHeight(), 0, 0, tex->GetWidth(), tex->GetWidth());
}

void KeyboardDisplay::DrawRail(Renderer &renderer, const Tga *tex, int x, int y, int width) const {

  const static int RailOffsetY = -4;
  DrawWidthStretched(renderer, tex, x, y + RailOffsetY, width);
}

void KeyboardDisplay::DrawShadow(Renderer &renderer, const Tga *tex, int x, int y, int width) const {

  const static int ShadowOffsetY = 10;
  DrawWidthStretched(renderer, tex, x, y + ShadowOffsetY, width);
}

void KeyboardDisplay::DrawGuides(Renderer &renderer, int key_count, int key_width, int key_space,
                                 int x_offset, int y, int y_offset) const {

  const static int PixelsOffKeyboard = 2;
  int keyboard_width = key_width*key_count + key_space*(key_count-1);

  // Fill the background of the note-falling area
  renderer.ForceTexture(0);
  const bool backdrop = Backdrop::Draw(renderer, x_offset, y, keyboard_width, y_offset - PixelsOffKeyboard);
  if (!backdrop) {
    renderer.SetColor(0x60, 0x60, 0x60);
    renderer.DrawQuad(x_offset, y, keyboard_width, y_offset - PixelsOffKeyboard);
  }

  // Over a picture they're faint and light, to be seen on any of it
  const SDL_Color thick(backdrop ? Renderer::ToColor(255, 255, 255, 46) : Renderer::ToColor(0x48,0x48,0x48));
  const SDL_Color thin(backdrop ? Renderer::ToColor(255, 255, 255, 30) : Renderer::ToColor(0x50,0x50,0x50));

  char current_white = m_keyboard.GetStartingNote() - 1;
  for (int i = 0; i < key_count + 1; ++i) {

    const int key_x = i * (key_width + key_space) + x_offset - 1;

    int guide_thickness = 1;
    SDL_Color guide_color = thin;

    bool draw_guide = true;
    switch (current_white) {
    case 'C':
    case 'D':
      guide_color = thin;
    break;

    case 'F':
    case 'G':
    case 'A': {
      guide_color = thick;
      guide_thickness = 2;
      break;
    }

    default: {
      draw_guide = false;
      break;
    }
    }

    if (draw_guide) {
      renderer.SetColor(guide_color);
      renderer.DrawQuad(key_x - guide_thickness/2, y, guide_thickness, y_offset - PixelsOffKeyboard);
    }

    current_white++;
    if (current_white == 'H')
      current_white = 'A';
  }
}

void KeyboardDisplay::DrawBars(Renderer &renderer, int x, int y, int y_offset,
        int y_roll_under, int final_width,
        microseconds_t show_duration, microseconds_t current_time,
        const MidiEventMicrosecondList &bar_line_usecs) const {
   int i=0;
   MidiEventMicrosecondList::const_iterator j = bar_line_usecs.begin();
   const bool plain = Appearance::GetBackdrop().empty();
   const SDL_Color bar_color (plain ? Renderer::ToColor(0x50,0x50,0x50) : Renderer::ToColor(255, 255, 255, 40));
   const SDL_Color text_color (plain ? Renderer::ToColor(0x50,0x50,0x50) : Renderer::ToColor(0xC0,0xC0,0xC0));
   for (; j != bar_line_usecs.end(); ++j, ++i) {
      renderer.SetColor(bar_color);
      microseconds_t bar_usec = *j;
      // Skip previous bars
      if (bar_usec < current_time)
        continue;
      // This list is sorted by note start time.  The moment we encounter
      // a bar scrolled off the window, we're done drawing
      if (bar_usec > current_time + show_duration)
        break;

      const double scaling_factor = static_cast<double>(y_offset) / static_cast<double>(show_duration);

      const long long roll_under = static_cast<int>(y_roll_under / scaling_factor);
      const long long adjusted_offset = max(bar_usec - current_time, -roll_under);

      // Convert our times to pixel coordinates
      const int y_bar_offset = y - static_cast<int>(adjusted_offset * scaling_factor) + y_offset;
      renderer.DrawQuad(x, y_bar_offset, final_width, 2);

      // Add a label with a bar number
      TextWriter bar_writer(x+4, y_bar_offset-14, renderer, false, Layout::BarFontSize);
      bar_writer.keep_colors() << Text(STRING(i+1), text_color);
   }
}

void KeyboardDisplay::DrawNote(Renderer &renderer, const Tga *tex, const NoteTexDimensions &tex_dimensions,
                               int x, int y, int w, int h, int color_id) const {

  const NoteTexDimensions &d = tex_dimensions;

  // Width is super-easy
  const int tex_note_w = d.right - d.left;

  const double width_scale = double(w) / double(tex_note_w);
  const double full_tex_width = d.tex_width * width_scale;
  const double left_offset = d.left * width_scale;

  const double down_scale = d.down > 0 ? d.down : width_scale;

  const int src_x = (color_id * d.tex_width);
  const int dest_x = int(x - left_offset);
  const int dest_w = int(full_tex_width);

  // Now we draw the note in three sections:
  // - Crown (fixed (relative) height)
  // - Middle (variable height)
  // - Heel (fixed (relative) height)

  // Force the note to be at least as large as the crown + heel height
  const double crown_h = (d.crown_end - d.crown_start) * down_scale;
  const double heel_h = (d.heel_end - d.heel_start) * down_scale;
  const double min_height = crown_h + heel_h + 1.0;

  if (h < min_height) {
    const int diff = int(min_height - h);
    h += diff;
    y -= diff;
  }

  // Heights have a scale of their own
  const double crown_start_offset = d.crown_start * down_scale;
  const double crown_end_offset = d.crown_end * down_scale;
  const double heel_height = double(d.heel_end - d.heel_start) * down_scale;
  const double bottom_height = double(d.tex_height - d.heel_end) * down_scale;

  const int dest_y1 = int(y - crown_start_offset);
  const int dest_y2 = int(dest_y1 + crown_end_offset);
  const int dest_y3 = int((y+h) - heel_height);
  const int dest_y4 = int(dest_y3 + bottom_height);

  renderer.DrawStretchedTga(tex, dest_x, dest_y1, dest_w, dest_y2 - dest_y1, src_x, 0, d.tex_width, d.crown_end);
  // A patterned note repeats its middle, as much of it as there's room for,
  // rather than stretch or squash it
  const int middle = d.heel_start - d.crown_end;
  const int natural = max(1, static_cast<int>(lround(middle * down_scale)));
  const bool patterned = Appearance::GetNoteStyle() != "classic";
  for (int from = dest_y2; from < dest_y3; from += natural) {
    const int to = patterned ? min(dest_y3, from + natural) : dest_y3;
    const int source = patterned ? max(1, min(middle, static_cast<int>(lround((to - from) / down_scale)))) : middle;
    renderer.DrawStretchedTga(tex, dest_x, from, dest_w, to - from, src_x, d.crown_end, d.tex_width, source);
    if (!patterned)
      break;
  }

  renderer.DrawStretchedTga(tex, dest_x, dest_y3, dest_w, dest_y4 - dest_y3, src_x, d.heel_start,
                            d.tex_width, d.tex_height - d.heel_start);
}


bool KeyboardDisplay::GetNoteBox(const TranslatedNote &note, const KeySizes &sizes, int x_offset, int y,
                                 microseconds_t show_duration, microseconds_t current_time, NoteBox &box) const {

  // Shiny music domain knowledge
  const static unsigned int NotesPerOctave = 12;
  const static unsigned int WhiteNotesPerOctave = 7;
  const static bool IsBlackNote[12] = { false, true,  false, true,  false, false,
                                        true,  false, true,  false, true,  false };

  // The constants used in the switch below refer to the number
  // of white keys off 'C' that type of piano starts on
  int keyboard_type_offset = m_keyboard.GetKeyboardTypeOffset();

  // This array describes how to "stack" notes in a single place.  The IsBlackNote array
  // then tells which one should be shifted slightly to the right
  const static int NoteToWhiteNoteOffset[12] = { 0, -1, -1, -2, -2, -2, -3, -3, -4, -4, -5, -5 };

  const static int MinNoteHeight = 3;

  const int y_roll_under = sizes.white_height*3/4;
  const int final_width = (sizes.white_width + sizes.white_space) * m_keyboard.GetWhiteKeyCount();

  const int octave = (note.note_id / NotesPerOctave) - m_keyboard.GetStartingOctave();
  const int octave_base = note.note_id % NotesPerOctave;
  const int stack_offset = NoteToWhiteNoteOffset[octave_base];
  const bool is_black = IsBlackNote[octave_base];

  const int octave_offset = (octave - 1) * WhiteNotesPerOctave;
  const int inner_octave_offset = (octave_base + stack_offset);
  const int generalized_black_offset = (is_black?sizes.black_offset:0);

  const double scaling_factor = static_cast<double>(sizes.y_offset) / static_cast<double>(show_duration);

  const long long roll_under = static_cast<int>(y_roll_under / scaling_factor);
  const long long adjusted_start = max(note.start - current_time, -roll_under);
  const long long adjusted_end   = max(note.end   - current_time, 0LL);

  if (adjusted_end < adjusted_start)
    return false;

  // Convert our times to pixel coordinates
  const int y_end   = y - static_cast<int>(adjusted_start * scaling_factor) + sizes.y_offset;
  const int y_start = y - static_cast<int>(adjusted_end   * scaling_factor) + sizes.y_offset;

  const int start_x = (octave_offset + inner_octave_offset + keyboard_type_offset) * (sizes.white_width + sizes.white_space)
    + generalized_black_offset + x_offset;

  const int left = start_x - 1;
  const int top = y_start;
  const int width = (is_black ? sizes.black_width : sizes.white_width) + 2;
  if ((start_x < x_offset) || (left + width > final_width + x_offset ))
    return false;
  int height = y_end - y_start;

  // Force a note to be a minimum height at all times
  // except when scrolling off underneath the keyboard and
  // coming in from the top of the screen.
  const bool hitting_bottom = (adjusted_start + current_time != note.start);
  const bool hitting_top    = (adjusted_end   + current_time != note.end);

  if (!hitting_bottom && !hitting_top) {
    while ( (height) < MinNoteHeight) height++;
  }

  box = { left, top, width, height, is_black };
  return true;
}

// The last one drawn is on top, and black ones are drawn after white ones
const TranslatedNote *KeyboardDisplay::FallingNoteAt(int x, int y, const TranslatedNoteSet &notes,
                                                     microseconds_t show_duration, microseconds_t current_time,
                                                     int point_x, int point_y) const {
  // Short notes are hard to hit
  const static int MinHitHeight = 10;

  // Those under the keys can't be seen
  if (point_y < y || point_y >= KeysTop(y))
    return 0;

  const KeySizes sizes = GetKeySizes();
  const TranslatedNote *found = 0;
  bool found_exact = false, found_black = false;
  for (const TranslatedNote &note : notes) {
    if (note.start > current_time + show_duration)
      break;

    NoteBox box;
    if (!GetNoteBox(note, sizes, x + sizes.x_offset, y, show_duration, current_time, box))
      continue;

    const int around = max(0, MinHitHeight - box.h) / 2;
    if (point_x < box.x || point_x >= box.x + box.w || point_y < box.y - around || point_y >= box.y + box.h + around)
      continue;

    const bool exact = (point_y >= box.y && point_y < box.y + box.h);
    if (found && (found_exact != exact ? found_exact : found_black && !box.black))
      continue;

    found = &note;
    found_exact = exact;
    found_black = box.black;
  }
  return found;
}

void KeyboardDisplay::DrawNotePass(Renderer &renderer, const Tga *tex_white, const Tga *tex_black,
                                   int x_offset, int y, const TranslatedNoteSet &notes, microseconds_t show_duration,
                                   microseconds_t current_time,
                                   const vector<Track::Properties> &track_properties,
                                   const NoteTexDimensions &white_dimensions,
                                   const NoteTexDimensions &black_dimensions) const {

  const KeySizes sizes = GetKeySizes();

  // White keys' notes, then black keys', which are narrower and go over
  // them. Each the computer's first, then the user's: on the same key, the
  // later or longer note covers the other, and the one to play mustn't be
  // hidden under one that plays itself.
  for (int pass = 0; pass < 4; ++pass) {
    const bool drawing_black = pass >= 2, user = pass % 2 == 1;

    for (TranslatedNoteSet::const_iterator i = notes.begin(); i != notes.end(); ++i) {
      // This list is sorted by note start time.  The moment we encounter
      // a note scrolled off the window, we're done drawing
      if (i->start > current_time + show_duration)
        break;

      const Track::Mode mode = track_properties[i->track_id].mode;
      if (mode == Track::ModeNotPlayed || mode == Track::ModePlayedButHidden || TrackStore::IsPlayedByUser(mode) != user)
        continue;

      NoteBox box;
      if (!GetNoteBox(*i, sizes, x_offset, y, show_duration, current_time, box) || drawing_black != box.black)
        continue;

      const Track::TrackColor color = track_properties[i->track_id].color;
      const int &brush_id = (((i->state == UserMissed) || (i->retry_state == UserMissed)) ? Track::MissedNote : color);

      DrawNote(renderer, (drawing_black ? tex_black : tex_white),
               (drawing_black ? black_dimensions : white_dimensions), box.x, box.y, box.w, box.h, brush_id);

      //const SDL_Color text_color (Renderer::ToColor(0x90,0x90,0x90));
      //TextWriter note_text(left + 3, y + height - 20, renderer, false, 11);
      //note_text << Text(STRING(i->note_id), text_color);
    }
  }
}

void KeyboardDisplay::SetKeyActive(const string &key_name, bool active, Track::TrackColor color) {
  if (active)
    m_active_keys[key_name] = color;

  else
    m_active_keys.erase(key_name);
}

int KeyboardDisplay::GetNoteNameFontSize(int key_width) const
{
  return (key_width * Layout::NoteNameSize / 30);
}

