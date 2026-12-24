// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "ProfilePanel.h"
#include "Appearance.h"
#include "Avatar.h"
#include "FilePicker.h"
#include "Header.h"
#include "ProfileSettings.h"
#include "Renderer.h"
#include "StringUtil.h"
#include "TextWriter.h"

#include <SDL.h>
#include <algorithm>

using namespace std;

namespace TextInput {
  static size_t max_length = ProfileLength;
  static bool active = false;
  static bool selected = false;
  static bool pass_navigation = false;
  static string text;

  static bool IsContinuation(char c) {
    return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
  }

  static size_t Length() {
    return text.size() - count_if(text.begin(), text.end(), IsContinuation);
  }

  // "name copy", shortened to fit
  static string CopyName(const string &name) {
    const string suffix = " copy";
    string result = name;
    while (result.size() - count_if(result.begin(), result.end(), IsContinuation) + suffix.size() > ProfileLength) {
      while (result.size() > 1 && IsContinuation(result[result.size() - 1]))
        result.erase(result.size() - 1);
      result.erase(result.size() - 1);
    }
    return result + suffix;
  }

  const string &Text() { return text; }
  bool IsSelected() { return selected; }
  bool IsActive() { return active; }
  void PassNavigation() { pass_navigation = true; }

  void Begin(const string &initial, size_t length, bool select) {
    active = true;
    max_length = length;
    selected = select;
    pass_navigation = false;
    text = initial;
    SDL_StartTextInput();
  }

  void End() {
    active = false;
    SDL_StopTextInput();
  }

  bool HandleEvent(const SDL_Event &event) {
    if (!active)
      return false;

    if (event.type == SDL_TEXTINPUT) {
      if (selected)
        text.clear();
      selected = false;

      // Only what the fonts are drawn with (Latin-1)
      for (const char *c = event.text.text; *c; ++c) {
        const unsigned char b = static_cast<unsigned char>(*c);
        if (b >= 0x20 && b < 0x7F && Length() < max_length)
          text += *c;
        else if ((b == 0xC2 || b == 0xC3) && c[1]) {
          if (Length() < max_length) {
            text += c[0];
            text += c[1];
          }
          ++c;
        }
      }
      return true;
    }

    if (event.type != SDL_KEYDOWN)
      return false;

    const SDL_Keycode key = event.key.keysym.sym;
    if (key == SDLK_RETURN || key == SDLK_ESCAPE)
      return false;
    if (pass_navigation && (key == SDLK_UP || key == SDLK_DOWN || key == SDLK_PAGEUP || key == SDLK_PAGEDOWN || key == SDLK_TAB))
      return false;

    // What was copied, as far as it's text that can be typed
    if (key == SDLK_v && (event.key.keysym.mod & KMOD_CTRL)) {
      if (char *copied = SDL_GetClipboardText()) {
        if (selected)
          text.clear();
        selected = false;
        for (const char *c = copied; *c && Length() < max_length; ++c)
          if (static_cast<unsigned char>(*c) >= 0x20 && static_cast<unsigned char>(*c) < 0x7F)
            text += *c;
        SDL_free(copied);
      }
      return true;
    }

    if (key == SDLK_BACKSPACE && selected) {
      text.clear();
      selected = false;
    }

    // To change only some of it
    if (key == SDLK_RIGHT || key == SDLK_END)
      selected = false;

    if (key == SDLK_BACKSPACE && !text.empty()) {
      while (text.size() > 1 && IsContinuation(text[text.size() - 1]))
        text.erase(text.size() - 1);
      text.erase(text.size() - 1);
    }

    return true;
  }
};

// The text renderer takes Latin-1
static string ToLatin1(const string &utf8) {
  string result;
  for (size_t i = 0; i < utf8.size(); ++i) {
    const unsigned char b = static_cast<unsigned char>(utf8[i]);
    if ((b == 0xC2 || b == 0xC3) && i + 1 < utf8.size()) {
      result += static_cast<char>(((b & 0x03) << 6) | (utf8[i + 1] & 0x3F));
      ++i;
    }
    else
      result += utf8[i];
  }
  return result;
}

static SDL_Color Shade(int v) {
  return Appearance::Map(Renderer::ToColor(v, v, v));
}

static void DrawTextButton(Renderer &renderer, const ButtonState &b, const string &text, bool selected = false) {
  renderer.SetColor(Shade(selected ? 0xF0 : 0x38));
  renderer.DrawQuad(b.x, b.y, b.w, b.h);
  renderer.SetColor(Shade(b.hovering ? 0x70 : 0x50));
  renderer.DrawQuad(b.x + 2, b.y + 2, b.w - 4, b.h - 4);
  renderer.SetColor(White);

  TextWriter writer(b.x + b.w/2, b.y + b.h/2 - 9, renderer, true, 14);
  writer << text;
}

void ProfilePanel::Refresh() {
  m_profiles = Progress::Profiles();
  m_current = Progress::Current();
  m_pictures.clear();
  for (const Progress::Profile &profile : m_profiles)
    m_pictures.push_back(Avatar::Get(profile.id));
  m_current_picture = Avatar::Get(m_current.id);
  m_page = max(0, min(m_page, PageCount() - 1));
}

int ProfilePanel::PageCount() const {
  const size_t size = max<size_t>(1, m_rows.size());
  return max(1, static_cast<int>((m_profiles.size() + size - 1) / size));
}

void ProfilePanel::TurnPage(int delta) {
  if (m_editing == NotEditing)
    m_page = max(0, min(PageCount() - 1, m_page + delta));
}

void ProfilePanel::Resize(int width, int height) {
  m_width = width;
  m_height = height;

  const int left = Layout::ScreenMarginX;
  m_button = ButtonState(width - left - 126, 88, 126, 26);

  if (m_compact)
    m_button.y = 12;

  const int y = height - 56;
  // Right of the Home button
  m_new     = ButtonState(left + 56,  y, 110, 32);
  m_save_as = ButtonState(left + 174, y, 110, 32);
  m_rename  = ButtonState(left + 292, y, 90, 32);
  m_prev   = ButtonState(left + 390, y, 90, 32);
  m_next   = ButtonState(left + 488, y, 90, 32);
  m_close  = ButtonState(width - left - 134, y, 110, 32);
  m_ok     = ButtonState(width/2 - 120, height/2 + 30, 110, 32);
  m_cancel = ButtonState(width/2 + 10,  height/2 + 30, 110, 32);

  m_picture = ButtonState(width - left - 180, 14, 180, 30);
  m_from_file = ButtonState(left + 56, y, 190, 32);
  m_back = m_close;

  // Those to choose among, and none, in rows of six or so
  const int across = width >= 1000 ? 9 : 6;
  const int down = (Avatar::Count + 1 + across - 1) / across;
  const int cell = max(48, min(104, min((width - 2*left) / across, (y - 90) / down)));
  m_faces.clear();
  for (int i = 0; i <= Avatar::Count; ++i)
    m_faces.push_back(ButtonState((width - across * cell) / 2 + i % across * cell + 4,
                                  76 + i / across * cell + 4, cell - 8, cell - 8));

  m_rows.clear();
  for (int row_y = 70; row_y + 34 < y - 10; row_y += 40)
    m_rows.push_back(ButtonState(left + 24, row_y, width - 2*left - 48, 34));

  Refresh();
}

void ProfilePanel::Edit(Editing editing) {
  m_editing = editing;
  m_error = "";

  if (editing == NotEditing)
    TextInput::End();
  else
    TextInput::Begin(editing == Renaming ? m_current.name : editing == SavingAs ? TextInput::CopyName(m_current.name) : "");
}

void ProfilePanel::ChoosePicture(const string &picture) {
  Avatar::Set(m_current.id, picture);
  m_choosing = false;
  Refresh();
}

void ProfilePanel::UpdatePictures(const MouseInfo &mouse) {
  const string chosen = FilePicker::TakePicture();
  if (!chosen.empty()) {
    const string round = Avatar::FromFile(chosen);
    if (!round.empty())
      ChoosePicture(round);
    else
      m_error = "That file couldn't be read as a picture.";
    return;
  }

  m_back.Update(mouse);
  if (m_back.hit) {
    m_choosing = false;
    return;
  }

  m_from_file.Update(mouse);
  if (m_from_file.hit && FilePicker::Available()) {
    const char *home = g_get_home_dir();
    m_error = FilePicker::StartPicture(home ? home : "/") ? "Choose it in the other window." : "";
  }

  // The first is none
  for (size_t i = 0; i < m_faces.size(); ++i) {
    m_faces[i].Update(mouse);
    if (m_faces[i].hit) {
      ChoosePicture(i == 0 ? "" : STRING(i));
      return;
    }
  }
}

void ProfilePanel::Close() {
  m_choosing = false;
  if (m_editing != NotEditing)
    Edit(NotEditing);
  m_open = false;
}

void ProfilePanel::OnEnter() {
  if (m_choosing) {
    m_choosing = false;
    return;
  }
  if (m_editing == NotEditing) {
    m_open = false;
    return;
  }

  const bool ok = (m_editing == Creating) ?
    ProfileSettings::CreateWithDefaults(TextInput::text) : (m_editing == SavingAs) ?
    ProfileSettings::SaveAs(TextInput::text) : Progress::Rename(m_current.id, TextInput::text);

  if (!ok) {
    m_error = "Couldn't use that name. It may be empty or already taken.";
    return;
  }

  m_changed = true;
  Edit(NotEditing);
  Refresh();
}

void ProfilePanel::OnEscape() {
  if (m_choosing)
    m_choosing = false;
  else if (m_editing != NotEditing)
    Edit(NotEditing);
  else
    m_open = false;
}

void ProfilePanel::Update(const MouseInfo &mouse) {
  m_tooltip = "";

  if (!m_open) {
    m_button.Update(mouse);

    if (m_button.hovering)
      m_tooltip = Progress::IsOpen() ? "Choose whose progress is saved." :
                                       "Progress can't be saved: the database is unavailable.";

    if (m_button.hit && Progress::IsOpen()) {
      m_page = 0;
      m_open = true;
      Refresh();
    }
    return;
  }

  if (m_editing != NotEditing) {
    m_ok.Update(mouse);
    m_cancel.Update(mouse);

    if (m_ok.hit)
      OnEnter();
    else if (m_cancel.hit)
      OnEscape();
    return;
  }

  if (m_choosing) {
    UpdatePictures(mouse);
    return;
  }

  m_picture.Update(mouse);
  if (m_picture.hit) {
    m_choosing = true;
    m_error.clear();
    for (ButtonState &b : m_faces) b.Update(mouse);
    return;
  }

  m_new.Update(mouse);
  m_save_as.Update(mouse);
  m_rename.Update(mouse);
  m_prev.Update(mouse);
  m_next.Update(mouse);
  m_close.Update(mouse);

  if (m_prev.hit) TurnPage(-1);
  if (m_next.hit) TurnPage(1);
  if (m_close.hit) m_open = false;
  if (m_new.hit) Edit(Creating);
  if (m_save_as.hit) Edit(SavingAs);
  if (m_rename.hit) Edit(Renaming);

  for (size_t i = 0; i < m_rows.size(); ++i) {
    m_rows[i].Update(mouse);

    const size_t index = m_page * m_rows.size() + i;
    if (m_rows[i].hit && index < m_profiles.size()) {
      if (Progress::Select(m_profiles[index].id)) {
        ProfileSettings::Apply();
        m_changed = true;
      }
      m_open = false;
      Refresh();
      return;
    }
  }
}

void ProfilePanel::Draw(Renderer &renderer) const {
  renderer.ForceTexture(0);
  renderer.SetColor(White);

  TextWriter title(m_button.x, 66, renderer, false, 14);
  if (!m_compact) title << "Profile";

  string name = Progress::IsOpen() ? ToLatin1(m_current.name) : "Unavailable";
  if (name.size() > 14)
    name = name.substr(0, 12) + "..";
  if (m_current_picture.empty()) {
    Layout::DrawIconButton(renderer, m_button, Layout::IconProfile, name);
    return;
  }

  // The picture where the icon is, with the name after it
  Layout::DrawButtonBox(renderer, m_button);
  const int face = m_button.h - 4, gap = 5;
  int size = 14;
  while (size > 9 && TextWriter::Width(name, size) > m_button.w - 8 - face - gap)
    --size;
  const int left = m_button.x + (m_button.w - face - gap - TextWriter::Width(name, size)) / 2;
  Avatar::Draw(renderer, m_current_picture, m_current.name, left, m_button.y + 2, face);
  TextWriter writer(left + face + gap, m_button.y + m_button.h/2 - size * 2 / 3, renderer, false, size);
  writer << name;
}

void ProfilePanel::DrawPictures(Renderer &renderer) const {
  TextWriter title(Header::TextX + 8, 16, renderer, false, Layout::TitleFontSize);
  title << "Picture of " + ToLatin1(m_current.name);

  for (size_t i = 0; i < m_faces.size(); ++i) {
    const ButtonState &b = m_faces[i];
    const string picture = i == 0 ? "" : STRING(i);
    if (picture == m_current_picture || b.hovering)
      Layout::DrawButtonBox(renderer, ButtonState(b.x - 4, b.y - 4, b.w + 8, b.h + 8), picture == m_current_picture);
    Avatar::Draw(renderer, picture, m_current.name, b.x, b.y, b.w);
  }

  if (FilePicker::Available())
    DrawTextButton(renderer, m_from_file, "Choose a picture...");
  DrawTextButton(renderer, m_back, "Back");

  TextWriter error(m_width / 2, m_back.y - 24, renderer, true, 14);
  error << m_error;
}

void ProfilePanel::DrawList(Renderer &renderer) const {
  renderer.ForceTexture(0);
  renderer.SetColor(Shade(0x40));
  renderer.DrawQuad(0, 0, m_width, m_height);
  renderer.SetColor(White);

  if (m_choosing) {
    DrawPictures(renderer);
    return;
  }

  if (m_editing != NotEditing) {
    TextWriter title(m_width/2, m_height/2 - 80, renderer, true, Layout::TitleFontSize);
    title << (m_editing == Creating ? "Name of the new profile" :
              m_editing == SavingAs ? "Save these settings as a new profile" : "New name for this profile");

    ButtonState box(m_width/2 - 150, m_height/2 - 30, 300, 36);
    box.hovering = false;
    DrawTextButton(renderer, box, ToLatin1(TextInput::text) + "_", true);
    DrawTextButton(renderer, m_ok, "OK");
    DrawTextButton(renderer, m_cancel, "Cancel");

    TextWriter error(m_width/2, m_height/2 + 80, renderer, true, 14);
    error << m_error;
    return;
  }

  TextWriter title(Header::TextX + 8, 16, renderer, false, Layout::TitleFontSize);
  title << "Who is playing?";

  for (size_t i = 0; i < m_rows.size(); ++i) {
    const size_t index = m_page * m_rows.size() + i;
    if (index >= m_profiles.size())
      break;

    DrawTextButton(renderer, m_rows[i], ToLatin1(m_profiles[index].name),
                   m_profiles[index].id == m_current.id);
    const int face = m_rows[i].h - 6;
    Avatar::Draw(renderer, index < m_pictures.size() ? m_pictures[index] : "", m_profiles[index].name,
                 m_rows[i].x + 6, m_rows[i].y + 3, face);
  }

  DrawTextButton(renderer, m_picture, "Change picture");
  DrawTextButton(renderer, m_new, "New profile");
  DrawTextButton(renderer, m_save_as, "Save as...");
  DrawTextButton(renderer, m_rename, "Rename");
  if (m_page > 0)
    Layout::DrawIconButton(renderer, m_prev, Layout::IconPrevious, "Previous");
  if (m_page + 1 < PageCount())
    Layout::DrawIconButton(renderer, m_next, Layout::IconNext, "Next");
  DrawTextButton(renderer, m_close, "Close");
}
