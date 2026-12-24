// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "VolumeSlider.h"
#include "Appearance.h"
#include "ProfileSettings.h"
#include "Renderer.h"
#include "TextWriter.h"

#include <glib.h>
#include <algorithm>
#include <cmath>

using namespace std;

const static double MaxVolume = 2.0;
const static char *Group = "sound";

const int VolumeSlider::Width;

static SDL_Color Shade(int v) {
  return Appearance::Map(Renderer::ToColor(v, v, v));
}

const static char *FileName = "sound.ini";

double VolumeSlider::Load() {
  double volume = 1.0;

  GKeyFile *file = g_key_file_new();
  if (g_key_file_load_from_file(file, ProfileSettings::ReadPath(FileName).c_str(), G_KEY_FILE_NONE, nullptr)) {
    GError *error = nullptr;
    const int percent = g_key_file_get_integer(file, Group, "volume", &error);
    if (!error && percent >= 0 && percent <= MaxVolume * 100)
      volume = percent / 100.0;
    g_clear_error(&error);
  }
  g_key_file_free(file);

  return volume;
}

void VolumeSlider::Save(double volume) {
  GKeyFile *file = g_key_file_new();
  g_key_file_set_integer(file, Group, "volume", static_cast<int>(lround(volume * 100)));

  GError *error = nullptr;
  if (!g_key_file_save_to_file(file, ProfileSettings::WritePath(FileName).c_str(), &error))
    cerr << "Could not save the volume: " << error->message << endl;

  g_clear_error(&error);
  g_key_file_free(file);
}

void VolumeSlider::Change(double &volume, int steps) {
  // In whole steps of the slider, so nothing is lost to rounding
  volume = max(0.0, min(MaxVolume, (lround(volume * 20) + steps * 2) / 20.0));
  Save(volume);
}

int VolumeSlider::Velocity(int velocity, double volume) {
  return max(0, min(127, static_cast<int>(lround(velocity * volume))));
}

void VolumeSlider::Place(int x, int y) {
  m_bar = ButtonState(x, y, Width, 20);
  m_bar.hit = false;
}

void VolumeSlider::Update(const MouseInfo &mouse, double &volume) {
  m_bar.Update(mouse);

  // A drag starts on the bar, but may wander off it
  if (m_bar.hovering && mouse.newPress.left)
    m_dragging = true;

  if (!m_dragging)
    return;

  const double position = max(0.0, min(1.0, (mouse.x - m_bar.x) / static_cast<double>(m_bar.w)));
  volume = lround(position * MaxVolume * 20) / 20.0;

  if (!mouse.held.left) {
    m_dragging = false;
    Save(volume);
  }
}

void VolumeSlider::Draw(Renderer &renderer, double volume) const {
  const int middle = m_bar.y + m_bar.h / 2;
  const int knob = m_bar.x + static_cast<int>(lround(m_bar.w * min(volume / MaxVolume, 1.0)));

  renderer.ForceTexture(0);
  renderer.SetColor(Shade(0x70));
  renderer.DrawQuad(m_bar.x, middle - 2, m_bar.w, 4);

  // Normal volume
  renderer.DrawQuad(m_bar.x + m_bar.w / 2 - 1, middle - 6, 2, 12);

  renderer.SetColor(Renderer::ToColor(114, 207, 159));
  renderer.DrawQuad(m_bar.x, middle - 2, knob - m_bar.x, 4);

  renderer.SetColor(Shade(Hovering() ? 0xFF : 0xD0));
  renderer.DrawQuad(knob - 4, middle - 8, 8, 16);
  renderer.SetColor(White);
}
