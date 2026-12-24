// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __UPLOADS_STATE_H
#define __UPLOADS_STATE_H

#include "SharedState.h"
#include "GameState.h"
#include "SharePanel.h"
#include "HomeButton.h"
#include "ListFocus.h"
#include "FullscreenButton.h"
#include "MenuLayout.h"
#include "SongRemoval.h"
#include "Uploads.h"

#include <memory>
#include <string>
#include <vector>

// What was added to My Music, newest first, with the songs that came of it
class UploadsState : public GameState {
public:
  UploadsState(const SharedState &state) : m_state(state) { }

protected:
  void Init() override;
  void Update() override;
  void Resize() override;
  void Finish() override { StopSample(); }
  void Draw(Renderer &renderer) const override;
  // Tab chooses a row's button, rather than being a note
  bool TypesNotes() const override { return false; }

private:
  struct Row {
    ButtonState share, sample, open, folder, cancel, remove;
    bool there = false, can_cancel = false;
    bool song = false;   // one, that can be heard
    std::string path;    // of the song, or the folder if there are several
    std::string info;    // the size of its MIDI file, and how hard it is
  };

  // A row's buttons that are shown, left to right, for Tab and Enter
  enum Action { ActSample, ActOpen, ActFolder, ActCancel, ActRemove };
  std::vector<Action> Actions(size_t row) const;
  static ButtonState &Button(Row &row, Action action);
  static const ButtonState &Button(const Row &row, Action action);

  void Refresh();
  void StartSample(const std::string &path);
  void BeginSample(const std::string &path);
  void PlaySample(microseconds_t delta);
  void StopSample();
  void AskRemove(const Uploads::Entry &entry);
  void UpdateRemoval(const MouseInfo &mouse);
  void DrawRemoval(Renderer &renderer) const;
  static std::string Info(const std::vector<std::string> &songs);
  void PlaceRows();
  int RowsPerPage() const;
  int PageCount() const;
  void OpenSong(const std::string &path);
  void OpenFolder(const std::string &folder);

  SharedState m_state;
  FullscreenButton m_fullscreen;
  HomeButton m_home_button;
  ButtonState m_back, m_prev, m_next, m_clear;
  SharePanel m_share;

  std::vector<Uploads::Entry> m_entries;
  std::vector<Row> m_rows;   // of this page
  unsigned m_version = 0;
  int m_page = 0;
  bool m_sure = false;       // to clear it
  ListFocus m_focus;

  // What is heard, if anything is
  std::unique_ptr<Midi> m_sample;
  std::string m_sample_path;
  microseconds_t m_sample_left = 0;

  // What is asked about, if it's open
  bool m_removing = false;
  SongRemoval::Plan m_plan;
  std::string m_remove_id, m_remove_name, m_message;
  ButtonState m_remove_yes, m_remove_no;
};

#endif // __UPLOADS_STATE_H
