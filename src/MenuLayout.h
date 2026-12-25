// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __MENU_LAYOUT_H
#define __MENU_LAYOUT_H

#include "GameState.h"

#include <iostream>
using namespace std;

struct ButtonState {

  ButtonState() :
    hovering(false),
    depressed(false),
    hit(false),
    x(0), y(0), w(0), h(0) {
  }

  ButtonState(int x, int y, int w, int h) :
    hovering(false),
    depressed(false),
    hit(false),
    x(x), y(y), w(w), h(h) {
  }

  void Update(const MouseInfo &mouse) {
    hovering = mouse.x > x && mouse.x < x+w && mouse.y > y && mouse.y < y+h;
    depressed = hovering && mouse.held.left;
    hit = hovering && mouse.released.left;
  }

  void SetX(int _x) {
    x = _x;
  }

  void SetY(int _y) {
    y = _y;
  }

  // Simple mouse over
  bool hovering;

  // Mouse over while (left) button is held down
  bool depressed;

  // Mouse over just as the (left) button is released
  bool hit;

  int x, y;
  int w, h;
};

// Macro to turn replace Renderer::DrawTga()'s 4 parameters with one
#define BUTTON_RECT(button) ((button).x), ((button).y), ((button).w), ((button).h)

namespace Layout {

  void DrawTitle(Renderer &renderer, const std::string &title);

  // An orange line around what's chosen with the keys, as around a song in
  // the library
  void DrawFocus(Renderer &renderer, int x, int y, int w, int h, int line = 2);
  void DrawSubTitle(Renderer &renderer, const std::string &title);

  // Places in the row at the bottom, counted from either side. On the left,
  // after the house (HomeButton), the first one is for going back and the
  // second one for leaving the game.
  ButtonState BottomLeft(int index, int state_height);

  // A row of as many buttons, between left and right, none wider than widest
  std::vector<ButtonState> ChoiceRow(size_t count, int left, int right, int y, int height, int widest);
  // One of them, the chosen one lit, with its words as large as fit
  void DrawChoice(Renderer &renderer, const ButtonState &b, const std::string &text, bool chosen);
  ButtonState BottomRight(int index, int state_width, int state_height);

  // Text drawn as large as fits there, up to a size
  // on_color: on a track's color, which is the same in either look, so
  // it's always white
  void DrawFitted(Renderer &renderer, const std::string &text, int left, int right, int middle_y, int size,
                  bool on_color = false);

  // Text in a box, at the top of where the notes fall. They look
  // the same in every theme, so the box is what makes it readable.
  const static int LabelPadding = 8;
  void DrawLabel(Renderer &renderer, const std::string &text, int x, int text_y, int size);

  // Makes the size smaller, down to a smallest one, and then the text shorter
  std::string Fit(const std::string &text, int width, int &size, int smallest = 10);

  // Only the background of a button
  void DrawButtonBox(Renderer &renderer, const ButtonState &button, bool selected = false, bool enabled = true);

  // Disabled ones are dimmed
  void DrawTextButton(Renderer &renderer, const ButtonState &button, const std::string &text,
                      bool selected = false, bool enabled = true);

  // Drawn in front of the words of buttons that lead somewhere, or are special
  enum Icon { NoIcon, IconBack, IconExit, IconHelp, IconProgress, IconSong, IconSearch,
              IconPrevious, IconNext, IconPlay, IconRetry, IconTheme, IconProfile,
              IconTracks, IconKeys, IconLearn, IconPlaylist, IconNetwork, IconTogether, IconShare, IconLinked, IconUnlinked };

  // Like DrawTextButton, with the icon at the left. Only the icon, if there are no words.
  void DrawIconButton(Renderer &renderer, const ButtonState &button, Icon icon, const std::string &text,
                      bool selected = false, bool enabled = true);

  // Around its middle, without a button
  void DrawSmallIcon(Renderer &renderer, Icon icon, int middle_x, int middle_y);

  // Only the icon, lit: something is going on there. Green, brighter than
  // the rest in the dark look and darker in the light one. Blue instead
  // while it's only waiting for that.
  void DrawLitButton(Renderer &renderer, const ButtonState &button, Icon icon, bool waiting = false);

  // A name on a color of its own, 18 high. Returns its width.
  int DrawTag(Renderer &renderer, int x, int y, const std::string &text, SDL_Color color, int widest);

  // Of those that play together, see Ensemble::Player
  SDL_Color PlayerColor(int color);

  // A button with a triangle, pointing to the left or to the right
  void DrawArrowButton(Renderer &renderer, const ButtonState &button, bool right);

  void DrawHorizontalRule(Renderer &renderer, int state_width, int y);

  // The version and the commit it was built from, small, at the bottom right
  // below the buttons
  void DrawVersion(Renderer &renderer, int state_width, int state_height);
  void DrawButton(Renderer &renderer,
                  const ButtonState &button,
                  const Tga *tga);

  // Pixel margin forced at edges of screen
  const static int ScreenMarginX = 16;
  const static int ScreenMarginY = 86;

  // Extra bottom margin to clear Android's gesture navigation zone (0 elsewhere)
  int BottomInset();
  void SetBottomInset(int px);

  const static int TitleFontSize = 20;
  const static int ScoreFontSize = 30;
  const static int ButtonFontSize = 16;
  const static int SmallFontSize = 12;
  const static int TimeFontSize = 13;

  const static int BottomButtonWidth = 104;
  const static int BottomButtonHeight = 34;
  const static int BottomButtonGap = 6;
  const static int HomeButtonWidth = 46;

  const static int ButtonWidth = 176;
  const static int ButtonHeight = 46;

  const static int NoteNameSize = 12;
  const static int BarFontSize = 12;

};

#endif // __MENU_LAYOUT_H
