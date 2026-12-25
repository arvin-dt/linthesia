// -*- mode: c++; coding: utf-8 -*-

// Linthesia

#ifndef __SONG_TILE_H
#define __SONG_TILE_H

#include "GameState.h"
#include "MenuLayout.h"
#include "TileIcons.h"
#include <string>

const int SongTileWidth = 510;
const int SongTileHeight = 80;

class SongTile {
public:

  SongTile(int x, int y, string path, string title, bool dir, Tga *frame_graphics);

  void Update(const MouseInfo &translated_mouse);
  // Chosen is with the keys
  void Draw(Renderer &renderer, bool sample_playing, bool chosen = false) const;

  int GetX() const {
    return m_x;
  }

  int GetY() const {
    return m_y;
  }

  bool IsVisible() const {
     return m_visible;
  }

  void SetX(const int x) {
    m_x = x;
  }

  void SetY(const int y) {
    m_y = y;
  }

  void SetVisible(const bool visible) {
    m_visible = visible;
  }

  // Those that aren't files
  enum Action { OpensFile, FreePlay, AddMusic, ShowUploads, RecordAudio, AddLink, Search, Playlists, Playlist };
  void SetAction(Action action) { m_action = action; }
  Action GetAction() const { return m_action; }

  // An action that needs programs that aren't there: shown dimmed, with what
  // it needs below its name, and opening it only tells why. Empty: it's there.
  void SetUnavailable(const string &needs, const string &why) {
    m_unavailable = why;
    m_grade = needs;
  }
  bool IsUnavailable() const { return !m_unavailable.empty(); }
  const string &WhyUnavailable() const { return m_unavailable; }

  // Asks for another name, for what is the user's
  void SetRename(bool rename) { m_rename = rename; }
  const ButtonState ButtonRename() const { return button_rename; }

  // Of a folder, or the one a song is in. Folders can also be shown by the file manager.
  void SetColor(int color) { m_color = color; }
  void SetMyMusic() { m_my_music = true; }
  bool HasOutside() const { return m_dir && !m_path.empty(); }
  const ButtonState ButtonOutside() const { return button_outside; }

  bool IsDir() const {
      return m_dir;
  }

  // Running time at 100% speed
  void SetDuration(const string &duration) {
    m_duration = duration;
    m_duration_known = true;
  }

  // How hard it is, or that there's no piano in it
  void SetGrade(const string &grade) { m_grade = grade; }

  // The folder it's in, before that, when it's found among songs of other folders
  void SetWhere(const string &where) { m_where = where; }

  // Below Play: adds a song to a playlist, takes it out of one, or deletes a playlist (asking first)
  enum List { NoList, ListAdd, ListRemove, ListDelete, ListSure };
  void SetList(List list) { m_list = list; }
  List GetList() const { return m_list; }
  const ButtonState ButtonList() const { return button_list; }

  const string &GetName() const { return m_name; }

  // Of a playlist: plays its songs one after the other
  void SetPlayAll(bool playall) { m_playall = playall; }

  // Of a playlist: copies its songs out of the game
  void SetExport(bool exports) { m_export = exports; }
  const ButtonState ButtonExport() const { return button_export; }

  // Makes another version: simpler of hard songs, fuller of others (see Versions). Below 0 for none.
  void SetVersion(int kind) { m_version = kind; }
  int VersionKind() const { return m_version; }
  const ButtonState ButtonVersion() const { return button_version; }

  // Matches the user's song to a recording of it
  void SetMatch(bool match) { m_match = match; }
  const ButtonState ButtonMatch() const { return button_match; }

  bool NeedsDuration() const {
    return m_visible && !m_dir && !m_duration_known;
  }

  // Of a folder: how many songs there are in it and those in it, in gray below its name
  bool NeedsCount() const {
    return m_visible && m_dir && !m_path.empty() && !m_count_known;
  }
  void SetCount(const string &count) {
    m_grade = count;
    m_count_known = true;
  }

  // Plays the first few seconds. Only songs have it.
  const ButtonState ButtonSample() const {
    return button_sample;
  }

  // Starts the song right away
  const ButtonState ButtonPlay() const {
    return button_play;
  }

  // Makes sheet music, if that's possible
  const ButtonState ButtonSheet() const {
    return button_sheet;
  }

  // Can be sent to another device: a small button left of the others
  void SetShare(bool share) {
    m_share = share;
    // Beside the sheet music's, or else Sample. A playlist's: beside its Play.
    button_share.x = (m_playall ? button_play : m_sheet ? button_sheet : button_sample).x - 6 - button_share.w;
  }
  const ButtonState ButtonShare() const { return button_share; }

  void SetSheet(bool sheet) {
    m_sheet = sheet;
    if (!sheet)
      button_sheet.hit = button_sheet.hovering = false;
  }

  string GetPath() const {
      return m_path;
  }

  const ButtonState WholeTile() const {
    return whole_tile;
  }

  string GetSortPath() const {
    // to sort strings, we need to have string to sort
    // directories "first", right ?
    if (m_dir)
      return ("first" + m_path); 
    else
      return ("second" + m_path);
  }

private:

  int m_x;
  int m_y;

  bool m_dir;
  bool m_visible = false;

  string m_path;
  string m_name;
  string m_duration;
  string m_grade;
  string m_where;
  bool m_duration_known = false;
  bool m_count_known = false;
  string m_current_path;

  Tga *m_frame_graphics;

  ButtonState whole_tile;
  ButtonState button_sample;
  ButtonState button_sheet;
  bool m_sheet = false;
  bool m_share = false;
  ButtonState button_share;
  string m_unavailable;
  ButtonState button_play;
  ButtonState button_rename;
  ButtonState button_list;
  List m_list = NoList;
  ButtonState button_export;
  bool m_export = false;
  bool m_playall = false;
  bool m_rename = false;
  ButtonState button_version;
  int m_version = -1;
  ButtonState button_match;
  bool m_match = false;
  ButtonState button_outside;
  int m_color = TileIcons::NoColor;
  bool m_my_music = false;
  Action m_action = OpensFile;

};

#endif // __SONG_TILE_H
