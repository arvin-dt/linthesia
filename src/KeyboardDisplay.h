// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __KEYBOARDDISPLAY_H
#define __KEYBOARDDISPLAY_H

#include <map>
#include <vector>
#include <string>

#include "TrackTile.h"
#include "TrackProperties.h"
#include "Keyboard.h"

#include "libmidi/Note.h"
#include "libmidi/MidiTypes.h"

typedef std::map<std::string, Track::TrackColor> KeyNames;

class KeyboardDisplay {
public:

  const static microseconds_t NoteWindowLength = 330000;

  KeyboardDisplay(const Keyboard& keyboard, int pixelWidth, int pixelHeight);

  void Draw(Renderer &renderer, const Tga *key_tex[2],
            int x, int y, const TranslatedNoteSet &notes, microseconds_t show_duration,
            microseconds_t current_time, const std::vector<Track::Properties> &track_properties,
            const MidiEventMicrosecondList &bar_line_usecs);

  // Note of the key at a point, or -1. Takes the position given to Draw.
  int NoteAt(int x, int y, int point_x, int point_y) const;

  // The falling note at a point, or 0. Takes what was given to Draw.
  const TranslatedNote *FallingNoteAt(int x, int y, const TranslatedNoteSet &notes, microseconds_t show_duration,
                                      microseconds_t current_time, int point_x, int point_y) const;

  // Left edge of a key, or the end of the keyboard on its side. And the top of all keys.
  int KeyLeft(int x, int note) const;
  int KeysTop(int y) const;

  // Middle and width of the notes falling on a key. False if it isn't shown.
  bool NoteColumn(int x, int note, int &middle, int &width) const;

  void SetKeyActive(const std::string &key_name, bool active, Track::TrackColor color);

  // A dot on each of those keys, near its front, in that color. Takes the
  // position given to Draw.
  void DrawMarks(Renderer &renderer, int x, int y, const std::map<int, Track::TrackColor> &marks) const;

  // The keys stay as they are
  void SetHeight(int height) { m_height = height; }

  void ResetActiveKeys() {
    m_active_keys.clear();
  }

private:

  struct KeySizes {
    int white_width, white_space, white_height;
    int black_width, black_height, black_offset;
    int x_offset, y_offset;
  };

  KeySizes GetKeySizes() const;

  struct NoteTexDimensions {

    int tex_width;
    int tex_height;

    int left;
    int right;

    int crown_start;
    int crown_end;

    int heel_start;
    int heel_end;

    // Of one made for its size: how much of the screen a row of it covers.
    // 0 if the same as across.
    double down;
  };

  const static NoteTexDimensions WhiteNoteDimensions;
  const static NoteTexDimensions BlackNoteDimensions;

  struct KeyTexDimensions {

    int tex_width;
    int tex_height;

    int left;
    int right;

    int top;
    int bottom;
  };

  const static KeyTexDimensions BlackKeyDimensions;

  void DrawWhiteKeys(Renderer &renderer, bool active_only, int key_count, int key_width,
                     int key_height, int key_space, int x_offset, int y_offset) const;

  void DrawBlackKeys(Renderer &renderer, bool active_only, int white_key_count,
                     int white_width, int black_width, int black_height, int key_space,
                     int x_offset, int y_offset, int black_offset) const;

  void DrawRail(Renderer &renderer, const Tga *tex, int x, int y, int width) const;
  void DrawShadow(Renderer &renderer, const Tga *tex, int x, int y, int width) const;

  void DrawGuides(Renderer &renderer, int key_count, int key_width, int key_space,
                  int x_offset, int y, int y_offset) const;
  void DrawBars(Renderer &renderer, int x, int y, int y_offset,       
                int y_roll_under, int final_width,
                microseconds_t show_duration, microseconds_t current_time,
                const MidiEventMicrosecondList &bar_line_usecs) const;

  // Where a falling note is drawn, if it is
  struct NoteBox { int x, y, w, h; bool black; };
  bool GetNoteBox(const TranslatedNote &note, const KeySizes &sizes, int x_offset, int y,
                  microseconds_t show_duration, microseconds_t current_time, NoteBox &box) const;

  void DrawNotePass(Renderer &renderer, const Tga *tex_white, const Tga *tex_black, int x_offset, int y,
                    const TranslatedNoteSet &notes, microseconds_t show_duration,
                    microseconds_t current_time, const std::vector<Track::Properties> &track_properties,
                    const NoteTexDimensions &white_dimensions, const NoteTexDimensions &black_dimensions) const;

  // This takes the rectangle where the actual note block should appear and transforms
  // it to the multi-quad (with relatively complicated texture coordinates) using the
  // passed-in texture descriptor, and then draws the result
  void DrawNote(Renderer &renderer, const Tga *tex, const NoteTexDimensions &tex_dimensions,
                int x, int y, int w, int h, int color_id) const;

  // This works very much like DrawNote
  void DrawBlackKey(Renderer &renderer, const Tga *tex, const KeyTexDimensions &tex_dimensions,
                    int x, int y, int w, int h, Track::TrackColor color) const;

  int GetNoteNameFontSize(int key_width) const;

  const Keyboard& m_keyboard;
  KeyNames m_active_keys;

  int m_width;
  int m_height;
};

#endif // __KEYBOARDDISPLAY_H
