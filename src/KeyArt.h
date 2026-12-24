// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __KEY_ART_H
#define __KEY_ART_H

#include <string>

class Tga;


// The falling notes and black keys, drawn at the size they're shown: with
// few keys, a picture of one size would be stretched and blurred. Corners,
// rims and shadows stop growing with the width, so wide keys' notes are only
// wider.
namespace KeyArt {

  // In pixels before the UI scale
  extern const int WidestDetail;

  // A column for each Track::TrackColor,
  // of a cell that's cell_w by cell_h with the note between left and right,
  // and between top and bottom. Kept, so it's only drawn once.
  // The style is that of Appearance::GetNoteStyle. Other than "classic", what's
  // between middle_top and middle_bottom repeats without a seam.
  const Tga *Notes(const std::string &style, bool black_key, int cell_w, int cell_h, int left, int right,
                   int top, int bottom, int middle_top, int middle_bottom);

  // The same of the black keys: the column of MissedNote is one not pressed
  const Tga *BlackKeys(int cell_w, int cell_h, int left, int right, int top, int bottom);
}

#endif // __KEY_ART_H
