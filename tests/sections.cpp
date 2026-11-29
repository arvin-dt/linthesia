// Practicing a section of a song, and remembering it

#include "harness.h"

static PlayingState *s_play;

// A frame of a fixed length, only for the song
static void Step(int microseconds = 16000) {
  s_play->m_last_delta_microseconds = microseconds;
  s_play->m_state_microseconds += microseconds;
  state_manager->m_inside_update = true;
  s_play->Update();
  state_manager->m_inside_update = false;
  state_manager->m_key_presses = 0;
  state_manager->m_mouse.newPress = state_manager->m_mouse.released = MouseButtons();
}

static void Key(GameKey key) { state_manager->KeyPress(key); Step(); }
static void Move(int x, int y) { state_manager->MouseMove(x, y); Step(); }
static void Down() { state_manager->MousePress(MouseLeft); Step(); }
static void Up() { state_manager->MouseRelease(MouseLeft); Step(); }
static microseconds_t Position() { return s_play->m_state.midi->GetSongPositionInMicroseconds(); }
static Section &Current() { return s_play->m_state.section; }
static int BarY() { return s_play->CalcKeyboardHeight() + 30; }

static void SetModes(Track::Mode mode) {
  for (auto &p : s_play->m_state.track_properties)
    p.mode = mode;
}

static void Open(const SharedState &state) {
  s_play = new PlayingState(state);
  s_play->m_manager = state_manager;
  s_play->Init();
  state_manager->m_current_state = s_play;
  Step();
  Step();
}

// How many times it starts over
static int CountJumps(int steps, microseconds_t *highest = 0) {
  int jumps = 0;
  microseconds_t last = Position();
  for (int i = 0; i < steps; ++i) {
    Step();
    jumps += (Position() < last);
    last = Position();
    if (highest)
      *highest = max(*highest, last);
  }
  return jumps;
}

static void TestSelect() {
  Move(300, 300);
  Move(s_play->timeToX(s_play->barStart(4)) + 3, BarY());
  Down();
  Move(s_play->timeToX(s_play->barStart(7)) + 3, BarY());
  Up();
  CHECK(Current().active && Current().first == 4 && Current().last == 7);
  CHECK(Position() < s_play->barStart(4) && Position() > s_play->barStart(4) - 2100000);

  bool inside = true;
  for (const auto &n : s_play->m_notes)
    inside &= (n.start >= s_play->barStart(4) && n.start < s_play->barEnd(7));
  CHECK(inside);

  for (int i = 0; i < 200; ++i)
    Step();
  Screenshot("section");

  microseconds_t highest = 0;
  CHECK(CountJumps(8000, &highest) >= 3);
  CHECK(highest < s_play->barEnd(7) + 200000);
}

static void TestOnce() {
  Key(KeySectionRepeat);
  CHECK(!Current().repeat);
  for (int i = 0; i < 8000 && !s_play->m_paused; ++i)
    Step();
  CHECK(s_play->m_paused && s_play->m_section_done && Position() < s_play->barStart(4));

  Move(310, 310);
  Key(KeySpace);
  const microseconds_t last = Position();
  Step();
  CHECK(!s_play->m_paused && Position() > last);
}

static void TestKeys() {
  Key(KeySectionEnd);
  CHECK(Current().first == 4 && Current().last == 4);
  Key(KeySectionStart);
  CHECK(Current().first == 4 && Current().last == 4);
  Key(KeyForward);
  CHECK(Position() < s_play->barEnd(4) + 200000);
  Key(KeyBackward);
  CHECK(Position() >= s_play->barStart(4) - 2000001);

  for (int i = 0; i < 4000 && Position() < s_play->barStart(4) + 100000; ++i)
    Step();
  const microseconds_t last = Position();
  Key(KeySectionClear);
  CHECK(!Current().active && Position() >= last);
  CHECK(s_play->m_notes.rbegin()->start > s_play->barEnd(4));

  // The last bar never reaches the end of the song
  Current().repeat = true;
  s_play->selectSection(s_play->m_bars.size() - 1, s_play->m_bars.size() - 1);
  CHECK(CountJumps(4000) >= 2 && !state_manager->m_next_state);
}

// Everything in the section is waited for, and nothing else
static void TestLearning() {
  SetModes(Track::ModeLearning);
  s_play->selectSection(4, 5);

  set<int> wanted, required;
  for (const auto &n : s_play->m_notes)
    wanted.insert(n.note_id);

  bool early = false, jumped = false;
  microseconds_t last = Position();
  for (int i = 0; i < 20000 && !jumped; ++i) {
    Step();
    jumped = (Position() < last);
    last = Position();

    const set<int> notes = jumped ? set<int>() : s_play->m_required_notes;
    for (int n : notes) {
      early |= (Position() < s_play->barStart(4) - 1);
      required.insert(n);
      s_play->userPressedKey(n, true);
      s_play->userPressedKey(n, false);
      s_play->m_required_notes.clear();
    }
  }
  CHECK(!early && jumped);
  CHECK(required == wanted);
}

static void TestEscape() {
  s_play->selectSection(2, 3);
  Key(KeyEscape);
  CHECK(!Current().active && !state_manager->m_next_state);

  // While dragging
  Move(200, 200);
  Move(200, BarY());
  Down();
  CHECK(s_play->m_section_dragging);
  Key(KeyEscape);
  CHECK(!s_play->m_section_dragging && !Current().active);
  Up();
  CHECK(!Current().active && !state_manager->m_next_state);

  // After it was played
  Current().repeat = false;
  s_play->selectSection(2, 2);
  SetModes(Track::ModePlayedAutomatically);
  s_play->goToSectionStart();
  for (int i = 0; i < 4000 && !s_play->m_paused; ++i)
    Step();
  CHECK(s_play->m_section_done);
  Key(KeyEscape);
  CHECK(!Current().active && !s_play->m_section_done && !state_manager->m_next_state);

  // Holding it down counts once
  for (int repeat : { 1, 0 }) {
    SDL_KeyboardEvent e;
    memset(&e, 0, sizeof(e));
    e.keysym.sym = SDLK_ESCAPE;
    e.keysym.scancode = SDL_SCANCODE_ESCAPE;
    e.repeat = static_cast<Uint8>(repeat);
    s_area->on_key_press(e);
    CHECK(state_manager->IsKeyPressed(KeyEscape) == !repeat);
    state_manager->m_key_presses = 0;
  }

  s_play->selectSection(4, 5);
  Key(KeyEscape);
  Key(KeyEscape);
  CHECK(state_manager->m_next_state != 0);
  delete state_manager->m_next_state;
  state_manager->m_next_state = 0;
}

// Coming back from the tracks, all of the song still counts
static void TestKept(const SharedState &state) {
  s_play->selectSection(4, 5);
  SetModes(Track::ModeLearning);
  Open(s_play->m_state);
  CHECK(Current().active && Position() < s_play->barStart(4));
  CHECK(s_play->m_recorder.Get().notes_total == static_cast<int>(state.midi->Notes().size()));
}

static void ClickRemember() {
  Move(600, 300);
  Move(s_play->m_remember_button.x + 20, 20);
  Down();
  Up();
}

static void TestRemember(const SharedState &state) {
  const char *file = "sections.ini";
  const auto open = [&] {
    SharedState s = state;
    s.section = Section();
    Open(s);
  };

  RemoveSetting(file);
  open();
  CHECK(!Current().active);
  s_play->selectSection(3, 6);
  open();
  CHECK(!Current().active && !Current().remember);

  s_play->selectSection(3, 6);
  ClickRemember();
  CHECK(Current().remember);
  Screenshot("section-remember");
  open();
  CHECK(Current().active && Current().remember && Current().first == 3 && Current().last == 6 && Current().repeat);
  CHECK(Position() < s_play->barStart(3) && Position() > s_play->barStart(3) - 2100000);

  // Playing all of the song doesn't forget it
  Key(KeySectionRepeat);
  Key(KeySectionClear);
  CHECK(!Current().active && Current().remember);
  open();
  CHECK(Current().active && !Current().repeat);

  s_play->selectSection(1, 2);
  open();
  CHECK(Current().first == 1 && Current().last == 2);

  SharedState cleared = s_play->m_state;
  cleared.section.active = false;
  Open(cleared);
  CHECK(!Current().active && Current().remember);
  ClickRemember();
  CHECK(!Current().remember);
  open();
  CHECK(!Current().active && !Current().remember);

  // Not a part of this song
  Section big;
  big.active = true;
  big.last = 99999;
  SectionStore::Save(s_play->m_song_id, big);
  open();
  CHECK(!Current().active);

  // A damaged file is left alone
  WriteSetting(file, "garbage");
  open();
  CHECK(!Current().active);
  s_play->selectSection(1, 1);
  ClickRemember();
  CHECK(!Current().remember && ReadSetting(file) == "garbage");
}

int main(int argc, char **argv) {
  StartGame(argc, argv);

  SharedState state = NewState();
  state.midi = new Midi(Midi::ReadFromFile(Song(Clementi)));
  state.track_properties.resize(state.midi->Tracks().size());
  for (auto &p : state.track_properties)
    p.mode = Track::ModePlayedAutomatically;

  Open(state);
  REQUIRE(s_play->m_bars.size() > 10);
  TestSelect();
  TestOnce();
  TestKeys();
  TestLearning();
  TestEscape();
  TestKept(state);
  TestRemember(state);
  Finish();
}
