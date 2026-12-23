// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __TGA_H
#define __TGA_H

#include <string>
#include <vector>

struct SDL_Texture;
typedef SDL_Texture *TextureId;

class Tga {
public:

  // name.tga, or name.png, in the folder of the graphics
  static Tga *Load(const std::string &resource_name);
  // A PNG anywhere, as it is, whatever the theme. 0 if it can't be read.
  static Tga *LoadPicture(const std::string &path);
  // RGBA, rows from the bottom up
  static Tga *FromPixels(const unsigned char *bottom_up_rgba, unsigned int width, unsigned int height);
  static void Release(Tga *tga);

  TextureId GetId() const {
    return m_texture_id;
  }

  unsigned int GetWidth() const {
    return m_width;
  }

  unsigned int GetHeight() const {
    return m_height;
  }

  void SetSmooth(bool smooth);

  // Re-colors every loaded interface texture to match the current appearance
  static void RecolorAll();

private:

  TextureId m_texture_id;
  unsigned int m_width;
  unsigned int m_height;
  unsigned int m_bytes_per_pixel;

  // Original pixels, so they can be re-colored
  std::vector<unsigned char> m_pixels;

  void Recolor() const;

  Tga() { }
  ~Tga() { }

  Tga(const Tga& rhs);
  Tga &operator=(const Tga& rhs);


  static Tga *LoadFromData(const unsigned char *bytes);

  static Tga *LoadCompressed(const unsigned char *src, unsigned char *dest,
                             unsigned int width, unsigned int height, unsigned int bpp);

  static Tga *LoadUncompressed(const unsigned char *src, unsigned char *dest,
                               unsigned int size, unsigned int width, unsigned int height,
                               unsigned int bpp);

  static Tga *BuildFromParameters(const unsigned char *data, unsigned int width,
                                  unsigned int height, unsigned int bpp);
};

#endif // __TGA_H
