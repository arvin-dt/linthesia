// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __PROFILE_PANEL_H
#define __PROFILE_PANEL_H

#include <string>
#include <vector>

#include "GameState.h"
#include "MenuLayout.h"
#include "Progress.h"

union SDL_Event;

// Typing a name. While active, letters don't play notes.
namespace TextInput {
  const static size_t ProfileLength = 20;

  // Selected text is replaced by the first thing typed
  void Begin(const std::string &text, size_t max_length = ProfileLength, bool selected = false);
  const std::string &Text();
  bool IsSelected();
  bool IsActive();
  void End();

  // Up, Down, Page Up and Page Down then go to the game, to choose among what's found.
  // Until the next Begin.
  void PassNavigation();

  // Returns true if the event was used up
  bool HandleEvent(const SDL_Event &event);
};

// Profile button (below the font one) and the list it opens
class ProfilePanel {
public:
  // In a row at the top right, without headings
  void SetCompact() { m_compact = true; }

  void Resize(int width, int height);
  void Update(const MouseInfo &mouse);
  void Draw(Renderer &renderer) const;

  // The list covers the screen, like the font list
  bool IsOpen() const { return m_open; }
  bool IsChoosingPicture() const { return m_choosing; }
  void DrawList(Renderer &renderer) const;

  void Close();

  // True once after the profile, and so the settings, changed
  bool TakeChanged() {
    const bool changed = m_changed;
    m_changed = false;
    return changed;
  }

  void OnEnter();
  void OnEscape();
  void TurnPage(int delta);

  const std::string &Tooltip() const { return m_tooltip; }

private:
  enum Editing { NotEditing, Creating, SavingAs, Renaming };

  void Refresh();
  void Edit(Editing editing);
  int PageCount() const;
  void UpdatePictures(const MouseInfo &mouse);
  void DrawPictures(Renderer &renderer) const;
  void ChoosePicture(const std::string &picture);

  ButtonState m_button, m_new, m_save_as, m_rename, m_close, m_prev, m_next, m_ok, m_cancel;
  std::vector<ButtonState> m_rows;
  ButtonState m_picture, m_from_file, m_back;
  std::vector<ButtonState> m_faces;
  std::vector<std::string> m_pictures;  // of m_profiles
  std::string m_current_picture;
  bool m_choosing = false;
  std::vector<Progress::Profile> m_profiles;
  Progress::Profile m_current;

  int m_width = 0, m_height = 0, m_page = 0;
  bool m_open = false;
  bool m_changed = false;
  bool m_compact = false;
  Editing m_editing = NotEditing;
  std::string m_error, m_tooltip;
};

#endif // __PROFILE_PANEL_H
