// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __RENDERER_H
#define __RENDERER_H

#include <utility>
#include <vector>
#include "OSGraphics.h"
#include "Tga.h"
#include "SDL.h"

// Draws with SDL_Renderer: OpenGL on Linux, Metal on macOS and iOS, GLES on
// Android. Coordinates are logical, from the top left; the scale to pixels
// is set by SetScale.
class Renderer {
public:

  Renderer(SDL_Window* sdl_window);

  // The one SDL_Renderer of the window, made before any texture. Like the
  // color, it's shared by every Renderer, as OpenGL's state was.
  static bool Create(SDL_Window *window);
  static void Destroy();
  static SDL_Renderer *Sdl() { return s_renderer; }

  // How many pixels a logical unit is
  static void SetScale(float x, float y);
  static void GetOutputSize(int *w, int *h);

  static void Clear(SDL_Color c);

  // What has been drawn, from the top, as RGBA bytes
  static bool ReadPixels(int w, int h, std::vector<unsigned char> &pixels);

  static SDL_Color ToColor(int r, int g, int b, int a = 0xFF);

  void SwapBuffers();

  // 0 will disable vsync, 1 will enable.
  static void SetVSync(int interval);
  static int GetVSync() { return s_vsync; }

  // Kept for the callers; vsync is set by SetVSync
  void SetVSyncInterval(int interval = 1);

  void SetOffset(int x, int y) {
    m_xoffset = x; m_yoffset = y;
  }

  void ResetOffset() {
    SetOffset(0,0);
  }

  // Nothing is bound in SDL_Renderer: every draw names its texture
  void ForceTexture(unsigned int) { }

  void SetColor(SDL_Color c);
  void SetColor(int r, int g, int b, int a = 0xFF);
  SDL_Color GetColor() const { return s_color; }
  void DrawQuad(int x, int y, int w, int h);

  // Convex
  void DrawPolygon(const std::vector<std::pair<float, float> > &points);

  void DrawTga(const Tga *tga, int x, int y) const;
  void DrawTga(const Tga *tga, int x, int y, int width, int height,
               int src_x, int src_y) const;

  void DrawStretchedTga(const Tga *tga, int x, int y, int w, int h) const;
  void DrawStretchedTga(const Tga *tga, int x, int y, int w, int h,
                        int src_x, int src_y, int src_w, int src_h) const;


  /// @brief draws the tga centered limits to the width and height and keeping the aspect ratio of the tga
  /// @param tga the image to draw
  /// @param cx the center x of the tga to draw
  /// @param cy the center y of the tga to draw
  /// @param max_w the maximum width of the image
  /// @param max_h the maximum height of the image
  void DrawCenteredTga(const Tga *tga, int cx, int cy, int max_w, int max_h) const;

  // Part of a texture, tinted by the color: u and v are of its width and
  // height, from its top left. Without the offset, which callers add.
  static void DrawTexture(SDL_Texture *texture, float x1, float y1, float x2, float y2,
                          float u1, float v1, float u2, float v2);

private:

  // NOTE: These are used externally by the friend
  // class TextWriter (along with the context)
  int m_xoffset;
  int m_yoffset;

  SDL_Window* m_sdl_window;

  static SDL_Renderer *s_renderer;
  static SDL_Color s_color;
  static int s_vsync;

  friend class Text;
  friend class TextWriter;
};

#endif // __RENDERER_H
