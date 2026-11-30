// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "HelpState.h"
#include "SongLibState.h"
#include "Header.h"
#include "MyMusic.h"
#include "Renderer.h"
#include "SheetMusic.h"
#include "TextWriter.h"
#include "Textures.h"

#include <algorithm>
#include <sstream>

using namespace std;

// Without a text, it's what is known about MuseScore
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
      { "Play at once", "Play, beside a song, skips the next steps. It uses your last devices, and the tracks you chose "
                        "for that song or, if it's new, for each hand the last time." },
      { "Choose devices", "Pick where sound goes (output) and what you play on (input), and the size of your keyboard. "
                          "Play sample and Test keys let you try them." },
      { "No piano?", "Choose \"Linthesia Keyboard\" as the input to play with the computer's keyboard. "
                     "The Q and number rows are the keys of a piano." },
      { "Choose tracks", "Decide who plays each track, or hand, then press Play Song." },
      { "Play", "Press each key when its note reaches the keyboard. Afterwards you see your grade, "
                "your timing and the wrong notes." },
      { "Bottom line", "While playing, shows how each hand or track is played, next to the color of its notes." } } },

    { "Tracks", {
      { "You Play", "You play this track, and the song doesn't wait for you." },
      { "Learning", "The song waits until you press the right keys. It needs an input device." },
      { "Automatic", "The game plays the track and shows its notes. Hidden tracks are heard, but not shown." },
      { "Silently", "You Play and Learning can leave out the sound of the notes you press." },
      { "At first", "Songs open with the tracks you last chose for them. A new song uses what you last chose for each hand. "
                    "If that leaves you nothing to play, the hands (or the only track) are Learning if there's an input "
                    "device, and automatic if not. Other tracks are automatic, and drums are hidden." },
      { "No input", "If a track is Learning but there's no input device, Play stays in the library and tells you." },
      { "One hand", "Set the hand to practice to Learning, and leave the other one automatic." },
      { "Split hands", "On a piano track with both hands, makes a track for each. The arrows move the lowest note of the "
                       "right hand, and Join undoes it. Kept for the song once you play it. A note beyond the split goes to the other hand." },
      { "Retry", "When it's on for a track, a bar with missed notes is repeated." },
      { "All tracks", "The buttons at the top set every track at once." } } },

    { "Sections", {
      { "What for", "Practice a hard part, or chunk, of a song by itself. Works whoever plays the tracks." },
      { "Select", "While playing, move the mouse and drag over the bar below the keyboard, or click on it for a single measure. "
                  "The numbers on it are measures. F2 and F3 start or end the section at the current one." },
      { "Lead-in", "About two silent seconds come first, to get your hands ready. Page Up and Down stay in the section." },
      { "Repeat", "On, the section plays over and over. Off, it plays once and pauses, and Space plays it again. Also F4." },
      { "Start again", "Enter goes back to the start of the section." },
      { "Whole song", "Leaves the section, and the song goes on from there. Also F5, a right click on the bar, or Esc (if Remember isn't checked)." },
      { "Back", "Leaves the song but not the section, which is still there if you open the song again "
                "before another one. The house does the same, and so does Esc if Remember is checked." },
      { "Remember", "Checked, the song opens with this section next time. Only unchecking it forgets the section, "
                    "playing the whole song doesn't." },
      { "Score", "The first time through each note counts. Repeats are kept apart." } } },

    { "Free Play", {
      { "Start", "The first tile of the library. Play on your piano, or click or touch the keys on the screen. "
                 "The computer's keyboard works too if there's no other input." },
      { "Record", "Enter starts and ends it. With the metronome on, a bar is counted first. Otherwise it starts with your first note. "
                  "It records from the marker on, over what is there." },
      { "Pause", "Space pauses the recording, and resumes it at the same place, after a bar if the metronome is on. "
                 "While waiting for it to start, Space cancels it. Esc ends it, like Enter." },
      { "Play", "Space plays or pauses the tape, when not recording. Rewind goes to the start, Page Up and Down move 5 seconds, and a click on the tape goes there." },
      { "Part", "Drag over the tape to select a part. Play, Record and Erase then only use that part. Right click to deselect." },
      { "Split", "Drag the handle above the keys to where the hands meet, or use F2 and F3. The left hand is orange, and Save "
                 "makes a track for each. The button at the top turns it off, without forgetting the hands." },
      { "Shifting split", "While recording, moving it counts from then on. Otherwise it changes the selected part, or the whole tape "
                          "if there's none. It follows the tape, also when a part is recorded again." },
      { "Crossed hands", "Right click or double click (or tap) a falling note, when not recording, to give it to the other hand. "
                         "Moving the split there later sorts its notes again." },
      { "Erase", "Erase rest ends the tape at the marker, Erase part leaves silence, and Clear tape removes everything. "
                 "Undo takes back each of these, recordings, and changes of hands." },
      { "Save", "Asks for a name, and adds a MIDI file to My Music, in Recordings. Practice, in its place, then opens it "
                "like any song, with sections to repeat. The tape stays until you close the game." },
      { "Sheet music", "Writes the tape as a PDF in My Music, Sheet Music, and opens it. Record to the "
                       "metronome for the right rhythm. The tape isn't changed. See Sheet." },
      { "Metronome", "Left and Right change its tempo, and the button beside it the beats of a bar. It keeps the beat in the background." },
      { "Speed", "At the bottom right. How fast the tape plays. It doesn't change the recording." } } },

    { "Library", {
      { "Drills", "Scales, arpeggios, chords, progressions and five finger exercises, in every key." },
      { "Learning", "Songs sorted from first steps to harder ones." },
      { "My Music", "Drop MIDI files or folders onto the window to add your own songs." },
      { "Your drills", "Songs in a folder called Drills count as drills. A folder inside of it names their type." },
      { "Sheet music", "The page beside a song's Sample makes a PDF of it. See Sheet. "
                       "Songs that were played freely may have the wrong rhythm or key." },
      { "Moving around", "Back, at the bottom left, leads to the folder above, and the house (or the Home key) to the top." } } },

    { "Sheet", {
      { "MuseScore", "" },
      { "Optional", "Sheet music is written by MuseScore 4, a free program of its own. The rest of the game doesn't need it. "
                    "Without it, the buttons for sheet music are hidden." },
      { "Install it", "On Ubuntu: sudo snap install musescore. Or from musescore.org. Opening this page looks for it again." },
      { "Not with apt", "Ubuntu's own packages are versions 2 and 3, which are too old." },
      { "AppImage", "Start the game with LINTHESIA_MUSESCORE set to the whole path of the file, which has to be executable." },
      { "While playing", "F7, or Sheet at the top, shows it above the falling notes, then instead of them, then not at all. "
                         "The measure being played is marked. The song has to keep the beat." },
      { "Paused", "Scroll the sheet with the wheel, by dragging it up or down, or with Up and Down. Click on a measure to go there: "
                  "its first keys light up, and what is skipped doesn't count as missed." },
      { "Select", "Paused, drag along the measures to practice only those: a section, like on the progress bar, "
                  "but exact in any meter. Right click, F5 or Whole song ends it." },
      { "PDF files", "The page beside a song in the library, and Sheet music in Free Play, make them in My Music, Sheet Music." } } },

    { "Progress", {
      { "Profiles", "The button with your name, at the top right. Each profile has its own progress, "
                    "colors, font, size and volume." },
      { "Overview", "How long you have practiced, how accurately, and how many days in a row." },
      { "Sessions", "A session starts when you play, and ends with a break of 30 minutes. "
                    "Click on one to see what songs and drills were done." },
      { "Songs, drills", "Your tries, best result and practice time for each. "
                         "One is learned once it's completed with 90 % good notes." },
      { "Score", "While playing, the points of both hands together, and of each if you play both as tracks of their own." },
      { "Streaks", "Playing 5 notes or chords in a row without a mistake starts fireworks, then 7 more, 9 more and so on. "
                   "Beating your best in the song makes them bigger. In Learning, 3 seconds of waiting end a streak." },
      { "Practice time", "Leaves out pauses, and anything after a minute without pressing a key." } } },

    { "Looks", {
      { "Theme, color", "The Theme button at the top right has dark, light, and auto to be like the desktop. "
                        "Drag on the rainbow for any color." },
      { "Lightness", "Also there: pick a shade from black to white, or drag the slider. Dark and light each keep their own." },
      { "Font, size", "Also there. The button with the name of the font opens the list of fonts. The size is at its top right." },
      { "Full screen", "Press F11, or the button with four corners." },
      { "Volume", "Drag the slider when choosing tracks, or while playing." } } },

    { "Keys", {
      { "Space", "Pause, while playing. In Free Play, pause or resume the recording, or play the tape." },
      { "Left, Right", "Slower or faster, while playing. In Free Play, the metronome. In lists, they turn the page." },
      { "Up, Down", "Show less or more of the song at once. Paused, they scroll the sheet music if it's shown." },
      { "Page Up, Down", "Go back or forward 5 seconds." },
      { "F2, F3", "Start or end a section at the bar being played. In Free Play, move the split a key down or up." },
      { "F4, F5", "Repeat the section or play it once, and go back to the whole song." },
      { "F7", "Show the sheet music above the falling notes, instead of them, or not at all." },
      { "Enter", "Start the section again. In Free Play, start or end recording." },
      { ", and .", "Move what you play an octave down or up." },
      { "- and +", "Quieter or louder. If you play on the computer's keyboard they're notes, so use Ctrl or the keypad." },
      { "Esc", "Same as Back, but while playing it first goes from a section that isn't remembered to the whole song. "
               "In Free Play it first stops, then deselects. Only the Exit button leaves the game." },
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

  // It may have been installed after reading how to
  SheetMusic::SearchAgain();
  Resize();
}

void HelpState::Resize() {
  // As wide as fits, up to a size
  const int Gap = 8;
  const int count = static_cast<int>(m_tabs.size());
  const int width = min(120, (GetStateWidth() - 2 * Layout::ScreenMarginX + Gap) / count - Gap);
  for (int i = 0; i < count; ++i)
    m_tabs[i] = ButtonState(Layout::ScreenMarginX + i * (width + Gap), Layout::ScreenMarginY + 10, width, 34);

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
      texts.push_back(Wrap(*entries[i].text ? entries[i].text : SheetMusic::Status(), size, GetStateWidth() - left - text_x));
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
