// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include <sys/time.h>

#include <algorithm>
#include <cmath>

#include "MidiComm.h"
#include "CompatibleSystem.h"
#include "StringUtil.h"
#include "Version.h"

#include <SDL.h>

using namespace std;

extern SDL_Window* sdl_window;
extern bool main_loop_running;

namespace Compatible {

  unsigned long GetMilliseconds() {

    timeval tv;
    gettimeofday(&tv, 0);
    return (tv.tv_sec * 1000) + (tv.tv_usec / 1000);
  }

  unsigned long GetMicroseconds() {

    timeval tv;
    gettimeofday(&tv, 0);
    return (tv.tv_sec * 1000000) + tv.tv_usec;
  }


  void ShowError(const string &err) {

    const static string friendly_app_name =
      STRING("Linthesia " << LinthesiaVersionString);
    const static string message_box_title =
      STRING(friendly_app_name << " Error");

    printf("%s\n", err.c_str());
    if (sdl_window)
    {
      SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,
                               message_box_title.c_str(),
                               err.c_str(),
                               sdl_window);
    } 
  }

  void HideMouseCursor() {
    SDL_ShowCursor(SDL_DISABLE);
  }

  void ShowMouseCursor() {
    SDL_ShowCursor(SDL_ENABLE);
  }

  int GetWindowHeight() 
  {
    int h;
    SDL_GetWindowSize(sdl_window, nullptr, &h);
    return static_cast<int>(h / GetUIScale());
  }

  // Smallest logical area the layouts are designed for
  const static double MinLogicalWidth = 800.0;
  const static double MinLogicalHeight = 600.0;

  static double requested_ui_scale = 2.0;
  static double ui_scale = 1.0;
  static double ui_scale_override = 0.0;
  static double largest_ui_scale = 1.0;

  void SetRequestedUIScale(double scale) {
    requested_ui_scale = scale;
  }

  double GetRequestedUIScale() {
    return ui_scale_override > 0 ? ui_scale_override : requested_ui_scale;
  }

  void SetUIScaleOverride(double scale) {
    ui_scale_override = scale;
  }

  double GetUIScaleOverride() {
    return ui_scale_override;
  }

  void RequestLayout() {
    int w, h;
    SDL_GetWindowSize(sdl_window, &w, &h);
    SDL_Event event;
    SDL_zero(event);
    event.type = SDL_WINDOWEVENT;
    event.window.windowID = SDL_GetWindowID(sdl_window);
    event.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
    event.window.data1 = w;
    event.window.data2 = h;
    SDL_PushEvent(&event);
  }

  double GetLargestUIScale() {
    return largest_ui_scale;
  }

  double GetUIScale() {
    return ui_scale;
  }

  void UpdateUIScale() {
    int w, h;
    SDL_GetWindowSize(sdl_window, &w, &h);

    // Quarter steps, so resizing doesn't load a new font for every pixel
    double fit = min(w / MinLogicalWidth, h / MinLogicalHeight);
    fit = max(1.0, floor(fit * 4.0) / 4.0);
    largest_ui_scale = fit;
    ui_scale = min(GetRequestedUIScale(), fit);
  }


  void GracefulShutdown() {
    main_loop_running = false;
  }

}; // End namespace
