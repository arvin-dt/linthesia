// -*- mode: c++; coding: utf-8 -*-

// Linthesia

#include "SongTile.h"
#include "TileIcons.h"
#include "Renderer.h"
#include "Tga.h"
#include "TextWriter.h"
#include "Versions.h"

SongTile::SongTile(int x, int y, string path, string title, bool dir, Tga *frame_graphics) :
  m_x(x),
  m_y(y),
  m_dir(dir),
  m_path(path),
  m_name(title),
  m_frame_graphics(frame_graphics) {

  // Initialize the size and position of each button
  whole_tile = ButtonState(0, 0, SongTileWidth, SongTileHeight);
  button_play = ButtonState(SongTileWidth - 18 - 60, 26, 60, 28);
  button_sample = ButtonState(button_play.x - 6 - 60, 26, 60, 28);
  button_rename = ButtonState(button_play.x, 57, 60, 17);
  button_list = button_rename;
  button_export = ButtonState(button_sample.x, 57, 60, 17);
  button_version = ButtonState(button_sample.x, 57, 60, 17);
  button_match = ButtonState(button_sample.x - 6 - 60, 57, 60, 17);
  button_outside = ButtonState(button_play.x + 26, 22, 34, 28);
  button_sheet = ButtonState(button_sample.x - 6 - 30, 26, 30, 28);
  button_share = ButtonState(button_sheet.x - 6 - 30, 26, 30, 28);
}

void SongTile::Update(const MouseInfo &translated_mouse) {
  whole_tile.Update(translated_mouse);
  if (HasOutside())
    button_outside.Update(translated_mouse);
  if (m_rename)
    button_rename.Update(translated_mouse);
  if (m_list != NoList)
    button_list.Update(translated_mouse);
  if (m_export)
    button_export.Update(translated_mouse);
  if (m_playall)
    button_play.Update(translated_mouse);
  if (m_playall && m_share)
    button_share.Update(translated_mouse);
  if (m_version >= 0)
    button_version.Update(translated_mouse);
  if (m_match)
    button_match.Update(translated_mouse);
  if (!m_dir) {
    button_sample.Update(translated_mouse);
    button_play.Update(translated_mouse);
    if (m_sheet)
      button_sheet.Update(translated_mouse);
    if (m_share)
      button_share.Update(translated_mouse);
  }
}

void SongTile::Draw(Renderer &renderer, bool sample_playing, bool chosen) const {

  renderer.SetOffset(m_x, m_y);

  const SDL_Color hover = Renderer::ToColor(0xFF,0xFF,0xFF);
  const SDL_Color no_hover = Renderer::ToColor(0xE0,0xE0,0xE0);
  const SDL_Color dimmed = Renderer::ToColor(0x90,0x90,0x90);
  renderer.SetColor(IsUnavailable() ? dimmed : whole_tile.hovering || chosen ? hover : no_hover);
  renderer.DrawTga(m_frame_graphics, 0, 0);

  // Chosen with the keys: a line over the edge of the frame, which is drawn
  // a little right of and below the tile, and is a little larger
  if (chosen) {
    const int left = 2, top = 0, right = SongTileWidth + 7, bottom = SongTileHeight + 6, line = 3;
    renderer.ForceTexture(0);
    renderer.SetColor(0xFC, 0xAF, 0x3E);
    renderer.DrawQuad(left, top, right - left, line);
    renderer.DrawQuad(left, bottom - line, right - left, line);
    renderer.DrawQuad(left, top, line, bottom - top);
    renderer.DrawQuad(right - line, top, line, bottom - top);
    renderer.SetColor(White);
  }

  // Free Play has no path
  if (m_my_music)
    TileIcons::DrawMyMusic(renderer, 20, 23);
  else if (m_dir && !m_path.empty())
    TileIcons::DrawFolder(renderer, 20, 23, m_color);
  else if (m_action == Search)
    TileIcons::DrawSearch(renderer, 20, 23);
  else if (m_action == Playlists || m_action == Playlist)
    TileIcons::DrawPlaylist(renderer, 20, 23);
  else
    TileIcons::DrawNote(renderer, 20, 23, m_color);

  // Folders have no duration nor sample, so their names get all the space
  const int DurationWidth = 60;
  const int right = HasOutside() ? button_outside.x - 12 : m_playall ? (m_share ? button_share : button_play).x - 12 : m_dir ? SongTileWidth - 20 : (m_share ? button_share : m_sheet ? button_sheet : button_sample).x - 12;
  TileIcons::DrawName(renderer, 72, 40, right - 72 - (m_dir ? 0 : DurationWidth), m_name, IsUnavailable());
  TileIcons::DrawTextRight(renderer, right, 40, m_duration);

  const string below = m_where.empty() ? m_grade : m_grade.empty() ? m_where : m_where + "  -  " + m_grade;
  if (!below.empty()) {
    int size = 14;
    const string grade = Layout::Fit(below, (m_match ? button_match.x : m_version >= 0 || m_export ? button_version.x : m_rename || m_list != NoList ? button_rename.x : SongTileWidth - 18) - 72 - 10, size, 10);
    TextWriter writer(72, 55, renderer, false, size);
    writer << Text(grade, Gray);
  }

  if (!m_dir) {
    Layout::DrawTextButton(renderer, button_sample, sample_playing ? "Stop" : "Sample", sample_playing);
    Layout::DrawTextButton(renderer, button_play, "Play");
    if (m_sheet) {
      Layout::DrawButtonBox(renderer, button_sheet);
      TileIcons::DrawSheet(renderer, button_sheet.x + 8, button_sheet.y + 5);
    }
    if (m_share) {
      renderer.SetOffset(0, 0);
      ButtonState share = button_share;
      share.x += m_x;
      share.y += m_y;
      Layout::DrawIconButton(renderer, share, Layout::IconShare, "");
      renderer.SetOffset(m_x, m_y);
    }
  }

  if (HasOutside()) {
    Layout::DrawButtonBox(renderer, button_outside);
    TileIcons::DrawOpenOutside(renderer, button_outside.x + 8, button_outside.y + 6);
  }

  if (m_playall) {
    Layout::DrawTextButton(renderer, button_play, "Play");
    if (m_share) {
      renderer.SetOffset(0, 0);
      ButtonState share = button_share;
      share.x += m_x;
      share.y += m_y;
      Layout::DrawIconButton(renderer, share, Layout::IconShare, "");
      renderer.SetOffset(m_x, m_y);
    }
  }

  if (m_rename) {
    Layout::DrawButtonBox(renderer, button_rename);
    TextWriter rename(button_rename.x + button_rename.w / 2, button_rename.y + 3, renderer, true, 10);
    rename << "Rename";
  }

  if (m_export) {
    Layout::DrawButtonBox(renderer, button_export);
    TextWriter exports(button_export.x + button_export.w / 2, button_export.y + 3, renderer, true, 10);
    exports << "Export";
  }

  if (m_list != NoList) {
    Layout::DrawButtonBox(renderer, button_list, m_list == ListSure);
    TextWriter list(button_list.x + button_list.w / 2, button_list.y + 3, renderer, true, 10);
    list << (m_list == ListAdd ? "Add" : m_list == ListRemove ? "Remove" : m_list == ListDelete ? "Delete" : "Sure?");
  }

  if (m_match) {
    Layout::DrawButtonBox(renderer, button_match);
    TextWriter match(button_match.x + button_match.w / 2, button_match.y + 3, renderer, true, 10);
    match << "Match";
  }

  if (m_version >= 0) {
    Layout::DrawButtonBox(renderer, button_version);
    TextWriter version(button_version.x + button_version.w / 2, button_version.y + 3, renderer, true, 10);
    version << (m_version == Versions::Fuller ? "Fuller" : "Simpler");
  }

  renderer.ResetOffset();
}
