// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "Renderer.h"
#include "Tga.h"
#include "OSGraphics.h"

using namespace std;

SDL_Renderer *Renderer::s_renderer = nullptr;
SDL_Color Renderer::s_color = { 0xFF, 0xFF, 0xFF, 0xFF };
int Renderer::s_vsync = 1;

Renderer::Renderer(SDL_Window* sdl_window) :
  m_xoffset(0),
  m_yoffset(0),
  m_sdl_window(sdl_window) {
}

bool Renderer::Create(SDL_Window *window) {
  Destroy();
  s_renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  // Without a GPU, such as for the tests
  if (!s_renderer)
    s_renderer = SDL_CreateRenderer(window, -1, 0);
  if (!s_renderer)
    return false;

  SDL_SetRenderDrawBlendMode(s_renderer, SDL_BLENDMODE_BLEND);
  s_vsync = 1;
  return true;
}

void Renderer::Destroy() {
  if (s_renderer)
    SDL_DestroyRenderer(s_renderer);
  s_renderer = nullptr;
}

void Renderer::SetScale(float x, float y) {
  SDL_RenderSetScale(s_renderer, x, y);
}

void Renderer::GetOutputSize(int *w, int *h) {
  SDL_GetRendererOutputSize(s_renderer, w, h);
}

void Renderer::Clear(SDL_Color c) {
  SDL_SetRenderDrawColor(s_renderer, c.r, c.g, c.b, 0xFF);
  SDL_RenderClear(s_renderer);
}

bool Renderer::ReadPixels(int w, int h, vector<unsigned char> &pixels) {
  pixels.resize(static_cast<size_t>(w) * h * 4);
  return SDL_RenderReadPixels(s_renderer, nullptr, SDL_PIXELFORMAT_RGBA32, pixels.data(), w * 4) == 0;
}

SDL_Color Renderer::ToColor(int r, int g, int b, int a) {

  SDL_Color c;
  c.r = r;
  c.g = g;
  c.b = b;
  c.a = a;

  return c;
}

void Renderer::SetVSync(int interval) {
  if (interval == s_vsync)
    return;
  if (SDL_RenderSetVSync(s_renderer, interval) == 0)
    s_vsync = interval;
}

void Renderer::SetVSyncInterval(int /* interval */) {
}

void Renderer::SwapBuffers() {
  SDL_RenderPresent(s_renderer);
}

void Renderer::SetColor(SDL_Color c) {
  s_color = c;
}

void Renderer::SetColor(int r, int g, int b, int a) {
  s_color = ToColor(r, g, b, a);
}

void Renderer::DrawQuad(int x, int y, int w, int h) {
  SDL_SetRenderDrawColor(s_renderer, s_color.r, s_color.g, s_color.b, s_color.a);
  const SDL_FRect r = { static_cast<float>(x + m_xoffset), static_cast<float>(y + m_yoffset),
                        static_cast<float>(w), static_cast<float>(h) };
  SDL_RenderFillRectF(s_renderer, &r);
}

void Renderer::DrawPolygon(const std::vector<std::pair<float, float> > &points) {
  if (points.size() < 3)
    return;

  // A fan of triangles, from the first point
  vector<SDL_Vertex> vertices;
  vertices.reserve(points.size());
  for (const auto &p : points) {
    SDL_Vertex v;
    v.position = { p.first + m_xoffset, p.second + m_yoffset };
    v.color = s_color;
    v.tex_coord = { 0, 0 };
    vertices.push_back(v);
  }
  vector<int> indices;
  indices.reserve((points.size() - 2) * 3);
  for (int i = 1; i + 1 < static_cast<int>(points.size()); ++i) {
    indices.push_back(0);
    indices.push_back(i);
    indices.push_back(i + 1);
  }
  SDL_RenderGeometry(s_renderer, nullptr, vertices.data(), static_cast<int>(vertices.size()),
                     indices.data(), static_cast<int>(indices.size()));
}

void Renderer::DrawTexture(SDL_Texture *texture, float x1, float y1, float x2, float y2,
                           float u1, float v1, float u2, float v2) {
  if (!texture)
    return;

  const SDL_Color c = s_color;
  const SDL_Vertex vertices[4] = {
    { { x1, y1 }, c, { u1, v1 } },
    { { x2, y1 }, c, { u2, v1 } },
    { { x2, y2 }, c, { u2, v2 } },
    { { x1, y2 }, c, { u1, v2 } },
  };
  const int indices[6] = { 0, 1, 2, 0, 2, 3 };
  SDL_RenderGeometry(s_renderer, texture, vertices, 4, indices, 6);
}

void Renderer::DrawTga(const Tga *tga, int x, int y) const {
  DrawTga(tga, x, y, (int)tga->GetWidth(), (int)tga->GetHeight(), 0, 0);
}

void Renderer::DrawTga(const Tga *tga, int in_x, int in_y, int width, int height,
                       int src_x, int src_y) const {
  DrawStretchedTga(tga, in_x, in_y, width, height, src_x, src_y, width, height);
}

void Renderer::DrawStretchedTga(const Tga *tga, int x, int y, int w, int h) const {
  DrawStretchedTga(tga, x, y, w, h, 0, 0, (int)tga->GetWidth(), (int)tga->GetHeight());
}

void Renderer::DrawStretchedTga(const Tga *tga, int x, int y, int w, int h,
                                int src_x, int src_y, int src_w, int src_h) const {
  const float sx = static_cast<float>(x + m_xoffset);
  const float sy = static_cast<float>(y + m_yoffset);

  const float tw = static_cast<float>(tga->GetWidth());
  const float th = static_cast<float>(tga->GetHeight());

  DrawTexture(tga->GetId(), sx, sy, sx + w, sy + h,
              src_x / tw, src_y / th, (src_x + src_w) / tw, (src_y + src_h) / th);
}

void Renderer::DrawCenteredTga(const Tga *tga, int cx, int cy, int max_w, int max_h) const {

  double source_a = static_cast<double>(tga->GetWidth()) / tga->GetHeight();
  double max_a = static_cast<double>(max_w) / max_h;
  int w, h;
  if (max_a <= source_a)
  {
    w = max_w;
    h = max_w / source_a;
  } else
  {
    h = max_h;
    w = max_h * source_a;

  }
  DrawStretchedTga(tga, cx - w / 2, cy - h / 2, w, h);
}
