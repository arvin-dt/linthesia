// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#ifndef __KEY_ART_H
#define __KEY_ART_H

class Tga;

// The falling notes and black keys, drawn at the size they're shown: with
// few keys, a picture of one size would be stretched and blurred.
namespace KeyArt {

  // A column for each Track::TrackColor,
  // of a cell that's cell_w by cell_h with the note between left and right,
  // and between top and bottom. Kept, so it's only drawn once.
  const Tga *Notes(bool black_key, int cell_w, int cell_h, int left, int right, int top, int bottom);

  // The same of the black keys: the column of MissedNote is one not pressed
  const Tga *BlackKeys(int cell_w, int cell_h, int left, int right, int top, int bottom);
}

#endif // __KEY_ART_H
