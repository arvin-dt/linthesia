// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "HelpState.h"
#include "SongLibState.h"
#include "Header.h"
#include "MyMusic.h"
#include "Renderer.h"
#include "TextWriter.h"
#include "Textures.h"

#include <algorithm>
#include <sstream>

using namespace std;

struct HelpEntry {
  const char *name, *text;
};

struct HelpTopic {
  const char *name;
  vector<HelpEntry> entries;
};

static const vector<HelpTopic> &Topics() {
  static const vector<HelpTopic> topics = {
    { "Start", {
      { "Choose a song", "Open a folder in the library and click on a song. The time beside it is how long it lasts, and Sample plays its first few seconds." },
      { "Choose devices", "Pick where sound goes (output) and what you play on (input), and the size of your keyboard. "
                          "Play sample and Test keys let you try them." },
      { "No piano?", "Choose \"Linthesia Keyboard\" as the input to play with the computer's keyboard. "
                     "The Q and number rows are the keys of a piano." },
      { "Choose tracks", "Decide who plays each track, or hand, then press Play Song." },
      { "Play", "Press each key when its note reaches the keyboard. Afterwards you see your grade, "
                "your timing and the wrong notes." } } },

    { "Tracks", {
      { "You Play", "You play this track, and the song doesn't wait for you." },
      { "Learning", "The song waits until you press the right keys. It needs an input device." },
      { "Automatic", "The game plays the track and shows its notes. Hidden tracks are heard, but not shown." },
      { "Silently", "You Play and Learning can leave out the sound of the notes you press." },
      { "One hand", "Set the hand to practice to Learning, and leave the other one automatic." },
      { "Retry", "When it's on for a track, a bar with missed notes is repeated." },
      { "All tracks", "The buttons at the top set every track at once." } } },

    { "Library", {
      { "Drills", "Scales, arpeggios, chords, progressions and five finger exercises, in every key." },
      { "Learning", "Songs sorted from first steps to harder ones." },
      { "My Music", "Drop MIDI files or folders onto the window to add your own songs." },
      { "Your drills", "Songs in a folder called Drills count as drills. A folder inside of it names their type." },
      { "Moving around", "Back, at the bottom left, leads to the folder above, and the house (or the Home key) to the top." } } },

    { "Progress", {
      { "Profiles", "The button with your name, at the top right. Each profile has its own progress, "
                    "colors, font, size and volume." },
      { "Overview", "How long you have practiced, how accurately, and how many days in a row." },
      { "Sessions", "A session starts when you play, and ends with a break of 30 minutes. "
                    "Click on one to see what songs and drills were done." },
      { "Songs, drills", "Your tries, best result and practice time for each. "
                         "One is learned once it's completed with 90 % good notes." },
      { "Practice time", "Leaves out pauses, and anything after a minute without pressing a key." } } },

    { "Looks", {
      { "Theme, color", "Choose dark or light, and one of the colors. Drag on the rainbow for any other color." },
      { "Font, size", "The button with the name of the font opens the list of fonts. The size is at its top right." },
      { "Full screen", "Press F11, or the button with four corners." },
      { "Volume", "Drag the slider when choosing tracks, or while playing." } } },

    { "Keys", {
      { "Space", "Pause, while playing." },
      { "Left, Right", "Slower or faster, while playing. In lists, they turn the page." },
      { "Up, Down", "Show less or more of the song at once." },
      { "Page Up, Down", "Go back or forward 5 seconds." },
      { ", and .", "Move what you play an octave down or up." },
      { "Keypad - and +", "Quieter or louder." },
      { "Esc", "Same as Back. Only the Exit button leaves the game." },
      { "Home", "Song library." },
      { "F11", "Full screen." } } }
  };
  return topics;
}

static vector<string> Wrap(const string &text, int size, int width) {
  vector<string> lines(1);
  istringstream in(text);
  for (string word; in >> word;) {
    const string longer = lines.back().empty() ? word : lines.back() + " " + word;
    if (lines.back().empty() || TextWriter::Width(longer, size) <= width)
      lines.back() = longer;
    else
      lines.push_back(word);
  }
  return lines;
}

void HelpState::Init() {
  m_tabs.resize(Topics().size());
  Resize();
}

void HelpState::Resize() {
  for (size_t i = 0; i < m_tabs.size(); ++i)
    m_tabs[i] = ButtonState(Layout::ScreenMarginX + static_cast<int>(i) * 128, Layout::ScreenMarginY + 10, 120, 34);

  m_back = Layout::BottomLeft(0, GetStateHeight());
}

void HelpState::Update() {
  const MouseInfo mouse = Mouse();

  m_fullscreen.PlaceInHeader(GetStateWidth());
  m_fullscreen.Update(mouse);
  m_home_button.Update(mouse);
  m_back.Update(mouse);

  if (IsKeyPressed(KeyHome) || m_home_button.Hit()) {
    ChangeState(new SongLibState(m_state, true));
    return;
  }

  // The library imports what's dropped
  if (MyMusic::HasDrops() || IsKeyPressed(KeyEscape) || m_back.hit) {
    ChangeState(new SongLibState(m_state));
    return;
  }

  const int last = static_cast<int>(m_tabs.size()) - 1;
  if (IsKeyPressed(KeyLeft)) m_topic = max(0, m_topic - 1);
  if (IsKeyPressed(KeyRight)) m_topic = min(last, m_topic + 1);

  for (int i = 0; i <= last; ++i) {
    m_tabs[i].Update(mouse);
    if (m_tabs[i].hit)
      m_topic = i;
  }
}

void HelpState::Draw(Renderer &renderer) const {
  renderer.ForceTexture(0);
  renderer.SetColor(White);

  Header::Draw(renderer, GetTexture(TitleLogo, true), GetStateWidth());
  m_home_button.Draw(renderer);
  m_fullscreen.Draw(renderer);
  Layout::DrawTitle(renderer, "Help");
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), Layout::ScreenMarginY);
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), GetStateHeight() - Layout::ScreenMarginY);

  for (size_t i = 0; i < m_tabs.size(); ++i)
    Layout::DrawTextButton(renderer, m_tabs[i], Topics()[i].name, static_cast<int>(i) == m_topic);
  Layout::DrawTextButton(renderer, m_back, "Back");

  const vector<HelpEntry> &entries = Topics()[m_topic].entries;
  const int top = Layout::ScreenMarginY + 64;
  const int available = GetStateHeight() - Layout::ScreenMarginY - 8 - top;
  const int left = Layout::ScreenMarginX + 12;

  // As large as fits
  vector<vector<string> > texts;
  int size = 18, line = 0, gap = 0, text_x = 0;
  for (;; --size) {
    line = size * 3 / 2;
    gap = size;
    text_x = left + size * 9;

    int height = 0;
    texts.clear();
    for (size_t i = 0; i < entries.size(); ++i) {
      texts.push_back(Wrap(entries[i].text, size, GetStateWidth() - left - text_x));
      height += static_cast<int>(texts.back().size()) * line + gap;
    }

    if (height - gap <= available || size <= 9)
      break;
  }

  int y = top;
  for (size_t i = 0; i < entries.size(); ++i) {
    TextWriter name(left, y, renderer, false, size);
    name << Text(entries[i].name, Gray);

    for (size_t j = 0; j < texts[i].size(); ++j) {
      TextWriter text(text_x, y, renderer, false, size);
      text << texts[i][j];
      y += line;
    }
    y += gap;
  }
}
