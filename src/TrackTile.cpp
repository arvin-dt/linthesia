// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "libmidi/Midi.h"

#include "TrackTile.h"
#include "TrackStore.h"
#include "InstrumentIcon.h"
#include "Appearance.h"
#include "Renderer.h"
#include "Tga.h"
#include "TileIcons.h"

const static int GraphicWidth = 36;
const static int GraphicHeight = 36;

// The box in its picture, stretched to any size. Its left and top keep
// their size, as Instrument, Notes and the line below them are in them.
static void DrawBox(Renderer &renderer, const Tga *box, int w, int h) {
  const int sx = 5, sy = 4, sw = 346, sh = 119;
  const int left = 95, right = 20, top = 66, bottom = 20;
  // Where it goes: it reaches a little beyond the tile, with its shadow
  const int x = -5, y = -2, dw = w + 9, dh = h + 8;
  const int xs[4] = { x, x + left, x + dw - right, x + dw };
  const int ys[4] = { y, y + top, y + dh - bottom, y + dh };
  const int sxs[4] = { sx, sx + left, sx + sw - right, sx + sw };
  const int sys[4] = { sy, sy + top, sy + sh - bottom, sy + sh };
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c)
      renderer.DrawStretchedTga(box, xs[c], ys[r], xs[c + 1] - xs[c], ys[r + 1] - ys[r],
                                sxs[c], sys[r], sxs[c + 1] - sxs[c], sys[r + 1] - sys[r]);
}

// Only used here
// The buttons of the modes, left of the color
const static int ModesLeft = 10, ModeButtonGap = 3;

TrackTile::TrackTile(int x, int y, size_t track_id, Track::TrackColor color, Track::Mode mode,
                     bool is_retry_on, int width) :
  m_x(x),
  m_y(y),
  m_w(width),
  m_mode(mode),
  m_color(color),
  m_preview_on(false),
  m_retry_on(is_retry_on),
  m_track_id(track_id) {

  // From the right edge, which moves as it's wider
  const int w = m_w;
  whole_tile = ButtonState(0, 0, w, TrackTileHeight);
  button_color      = ButtonState(w - 72, 68, GraphicWidth, GraphicHeight);
  button_preview    = ButtonState(w - 78,  8, 68, 24);
  button_instrument = ButtonState(89, 8, w - 78 - 6 - 89, 24);
  button_retry      = ButtonState(w - 36, 68, GraphicWidth, GraphicHeight);
  button_hand       = ButtonState(w - 136, 34, 126, 22);

  const int modes_right = w - 82;
  const int mode_width = (modes_right - ModesLeft - (Track::ModeCount - 1) * ModeButtonGap) / Track::ModeCount;
  for (int i = 0; i < Track::ModeCount; ++i)
    button_modes[i] = ButtonState(ModesLeft + i * (mode_width + ModeButtonGap), 68, mode_width, 28);
}

void TrackTile::SetSplit(bool can_split, bool is_split) {
  m_can_split = can_split;
  m_is_split = is_split;

  const int width = is_split ? 44 : 100;
  button_split = ButtonState(m_w - 10 - width, 38, width, 24);
  button_split_lower = ButtonState(m_w - 130, 38, 20, 24);
  button_split_higher = ButtonState(m_w - 78, 38, 20, 24);
}

void TrackTile::SetLink(bool shown, bool linked) {
  m_link_shown = shown;
  m_linked = linked;
  const int width = m_w - 78 - 6 - 89 - (shown ? 30 : 0);
  button_instrument = ButtonState(89, 8, width, 24);
  button_link = ButtonState(89 + width + 6, 8, 24, 24);
}

int TrackTile::SplitStep() const {
  return !m_is_split ? 0 : button_split_lower.hit ? -1 : button_split_higher.hit ? 1 : 0;
}

void TrackTile::Update(const MouseInfo &translated_mouse) {

  // Update the mouse state of each button
  whole_tile.Update(translated_mouse);
  button_hand.Update(translated_mouse);
  button_preview.Update(translated_mouse);
  if (m_instrument_changeable)
    button_instrument.Update(translated_mouse);
  if (m_link_shown)
    button_link.Update(translated_mouse);
  button_retry.Update(translated_mouse);
  button_color.Update(translated_mouse);
  button_split.Update(translated_mouse);
  button_split_lower.Update(translated_mouse);
  button_split_higher.Update(translated_mouse);
  for (int i = 0; i < Track::ModeCount; ++i) {
    button_modes[i].Update(translated_mouse);
    if (button_modes[i].hit && (m_learning || !TrackStore::IsLearning(static_cast<Track::Mode>(i))))
      m_mode = static_cast<Track::Mode>(i);
  }

  if (button_preview.hit)
    m_preview_on = !m_preview_on;

  if (button_retry.hit)
    m_retry_on = !m_retry_on;

  if (button_color.hit && m_mode != Track::ModeNotPlayed && m_mode != Track::ModePlayedButHidden) {
    int color = static_cast<int>(m_color) + 1;
    if (color >= Track::UserSelectableColorCount)
      color = 0;

    m_color = static_cast<Track::TrackColor>(color);
  }

}

int TrackTile::LookupGraphic(TrackTileGraphic graphic, bool button_hovering) const {

  // There are three sets of graphics
  // set 0: window lit, hovering
  // set 1: window lit, not-hovering
  // set 2: window unlit, (implied not-hovering)
  int graphic_set = 2;
  if (whole_tile.hovering)
    graphic_set--;

  if (button_hovering)
    graphic_set--;

  const int set_offset = GraphicWidth * Graphic_COUNT;
  const int graphic_offset = GraphicWidth * graphic;

  return (set_offset * graphic_set) + graphic_offset;
}

void TrackTile::Draw(Renderer &renderer, const Midi *midi, Tga *buttons, Tga *box, const Tga *icons) const {

  const MidiTrack &track = midi->Tracks()[m_track_id];

  bool gray_out_buttons = false;
  SDL_Color light  = Track::ColorNoteWhite[m_color];
  SDL_Color medium = Track::ColorNoteBlack[m_color];

  if (m_mode == Track::ModePlayedButHidden || m_mode == Track::ModeNotPlayed) {

    gray_out_buttons = true;
    light  = Renderer::ToColor(0xB0,0xB0,0xB0);
    medium = Renderer::ToColor(0x70,0x70,0x70);
  }

  SDL_Color color_tile = medium;
  SDL_Color color_tile_hovered = light;

  renderer.SetOffset(m_x, m_y);

  renderer.SetColor(whole_tile.hovering ? color_tile_hovered : color_tile);
  DrawBox(renderer, box, m_w, TrackTileHeight);

  renderer.SetColor(White);

  // Write song info to the tile
  int instrument_size = 14;
  // Various only: which ones is said below, when it's pointed at
  const std::string instrument_name = Layout::Fit(track.InstrumentName(), button_instrument.w - 34, instrument_size, 10);
  if (m_instrument_changeable)
    Layout::DrawButtonBox(renderer, button_instrument);
  // On its box, as a button's words are, in either look; or else on the
  // track's color, which is the same in both, in white
  InstrumentIcon::Draw(renderer, icons, track.InstrumentId(), 92, 9, 22,
                       m_instrument_changeable ? Appearance::Map(Renderer::ToColor(0xE8, 0xE8, 0xE8)) : White);
  TextWriter instrument(118, 14 + (14 - instrument_size) / 2, renderer, false, instrument_size);
  if (m_instrument_changeable)
    instrument << instrument_name;
  else
    instrument.keep_colors() << instrument_name;
  if (m_link_shown)
    Layout::DrawIconButton(renderer, button_link, m_linked ? Layout::IconLinked : Layout::IconUnlinked, "", m_linked);
  TextWriter note_count(95, 35, renderer, false, 14);
  note_count.keep_colors() << static_cast<unsigned int>(track.Notes().size());

  // Beside the number of notes, if the buttons are in its place. Marked
  // with * when it's guessed, by how high its notes are.
  std::string hand_label = track.HandLabel();
  if (!hand_label.empty() && hand_label.back() == '?')
    hand_label = hand_label.substr(0, hand_label.size() - 1) + "*";
  int hand_size = m_is_split ? 12 : 14;
  const int hand_x = m_is_split ? 134 : m_w - 136;
  const int hand_right = m_is_split ? button_split_lower.x - 4 : m_w - 10;
  hand_label = Layout::Fit(hand_label, hand_right - hand_x, hand_size, 10);
  TextWriter hand(hand_x, m_is_split ? 37 : 35 + (14 - hand_size) / 2, renderer, false, hand_size);
  hand.keep_colors() << hand_label;

  int color_offset = GraphicHeight * static_cast<int>(m_color);
  if (gray_out_buttons)
    color_offset = GraphicHeight * Track::UserSelectableColorCount;

  // The mode chosen is lit
  for (int i = 0; i < Track::ModeCount; ++i) {
    const ButtonState &b = button_modes[i];
    const bool offered = m_learning || !TrackStore::IsLearning(static_cast<Track::Mode>(i));
    Layout::DrawButtonBox(renderer, b, i == m_mode, offered);
    if (offered)
      TileIcons::DrawMode(renderer, b.x + (b.w - TileIcons::ModeWidth) / 2, b.y + (b.h - TileIcons::ModeHeight) / 2,
                          static_cast<Track::Mode>(i));
  }

  renderer.DrawTga(buttons, BUTTON_RECT(button_color),
                   LookupGraphic(GraphicColor, button_color.hovering),
                   color_offset);

  TrackTileGraphic retry_graphic = GraphicRetryOff;
  if (m_retry_on)
    retry_graphic = GraphicRetryOn;

  renderer.DrawTga(buttons, BUTTON_RECT(button_retry),
                   LookupGraphic(retry_graphic, button_retry.hovering),
                   color_offset);

  Layout::DrawTextButton(renderer, button_preview, m_preview_on ? "Stop" : "Sample", m_preview_on);

  if (m_can_split || m_is_split)
    Layout::DrawTextButton(renderer, button_split, m_is_split ? "Join" : "Split hands");

  if (m_is_split) {
    Layout::DrawArrowButton(renderer, button_split_lower, false);
    Layout::DrawArrowButton(renderer, button_split_higher, true);
    Layout::DrawFitted(renderer, MidiEvent::NoteName(midi->SplitNote()), button_split_lower.x + button_split_lower.w,
                       button_split_higher.x, button_split_lower.y + button_split_lower.h / 2, 13, true);
  }

  // What the mode chosen is, below them
  const int modes_left = button_modes[0].x;
  const int modes_right = button_modes[Track::ModeCount - 1].x + button_modes[Track::ModeCount - 1].w;
  Layout::DrawFitted(renderer, m_effect.empty() ? Track::ModeName(m_mode) : m_effect, modes_left, modes_right, 106, 13, true);

  renderer.ResetOffset();
}

int TrackTile::HoveredMode() const {
  for (int i = 0; i < Track::ModeCount; ++i)
    if (button_modes[i].hovering)
      return i;
  return -1;
}

