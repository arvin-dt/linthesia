// Free Play, without MIDI: notes come the way Listen gives them

#include "harness.h"
#include "SongInstrument.h"
#include <dirent.h>

static FreePlayState *s_free;
static Tape &T() { return FreePlayState::s_tape; }

// Time passes only here, so positions are exact
static void Run(microseconds_t time) {
  for (; time > 0; time -= 10000)
    s_free->Advance(10000);
}

static void Key(GameKey key) {
  state_manager->KeyPress(key);
  s_free->UpdateButtons();
  state_manager->m_key_presses = 0;
}

static microseconds_t Bar() { return s_free->m_metronome.BarLength(); }

static void OpenFreePlay() {
  REQUIRE(Is<SongLibState>());
  Is<SongLibState>()->GoHome();
  Frame();
  auto &tile = Is<SongLibState>()->m_song_tiles[0];
  REQUIRE(tile.GetPath().empty());
  Click(tile.GetX() + 200, tile.GetY() + 40);
  REQUIRE(Is<FreePlayState>());
  s_free = Is<FreePlayState>();
}

static void TestRecord() {
  CHECK(!s_free->m_state.midi_in);

  // Waits for the first note
  s_free->Record();
  Run(1000000);
  CHECK(s_free->m_mode == FreePlayState::Armed && s_free->m_position == 0);
  s_free->NotePressed(60, 80);
  CHECK(s_free->m_mode == FreePlayState::Recording);
  Run(500000);
  s_free->NoteReleased(60);
  Run(500000);
  s_free->NotePressed(64, 90);
  Run(500000);
  Screenshot("freeplay-recording");
  s_free->Stop();
  REQUIRE(T().Notes().size() == 2);
  CHECK(T().Notes()[0].start == 0 && T().Notes()[0].end == 500000);
  CHECK(T().Notes()[1].start == 1000000 && T().Notes()[1].end == 1500000 && T().Length() == 1500000);

  s_free->Seek(0);
  s_free->Play();
  CHECK(s_free->m_mode == FreePlayState::Playing);
  Run(300000);
  CHECK(s_free->m_sounding.count(60));
  Run(300000);
  CHECK(!s_free->m_sounding.count(60));
  Run(2000000);
  CHECK(s_free->m_mode == FreePlayState::Stopped && s_free->m_position == T().Length());

  s_free->m_speed = 50;
  s_free->Play();
  Run(1000000);
  CHECK(s_free->m_position == 500000);
  s_free->Stop();
  s_free->m_speed = 100;

  // More at the end
  s_free->Seek(T().Length());
  s_free->Record();
  s_free->NotePressed(67, 70);
  Run(500000);
  s_free->Stop();
  CHECK(T().Length() == 2000000 && T().Notes().size() == 3);

  // Only a part
  s_free->m_selection_start = 900000;
  s_free->m_selection_end = 1600000;
  s_free->Record();
  CHECK(s_free->m_position == 900000);
  s_free->NotePressed(72, 99);
  Run(700000);
  CHECK(s_free->m_position >= s_free->m_record_end);
  s_free->Stop();
  REQUIRE(T().Notes().size() == 2);
  CHECK(T().Length() == 2000000 && T().Notes()[0].note == 60 && T().Notes()[1].note == 72);
  CHECK(T().Notes()[1].start == 900000 && T().Notes()[1].end == 1600000);
  s_free->Undo();
  CHECK(T().Notes().size() == 3 && !s_free->HasSelection());

  // Nothing played replaces nothing
  s_free->Record();
  s_free->Stop();
  CHECK(T().Notes().size() == 3);
}

static void TestErase() {
  s_free->m_selection_start = 900000;
  s_free->m_selection_end = 1400000;
  s_free->Erase();
  CHECK(T().Notes().size() == 2 && T().Length() == 2000000);
  s_free->Undo();
  CHECK(T().Notes().size() == 3);

  s_free->Seek(1200000);
  s_free->Erase();
  CHECK(T().Length() == 1200000 && T().Notes().size() == 2);
  s_free->Undo();

  s_free->Clear();
  CHECK(T().Empty());
  s_free->Undo();
  CHECK(T().Notes().size() == 3);
}

// Every key can be found by its place, in order
static void TestKeyPlaces() {
  const KeyboardDisplay &k = *s_free->m_keyboard;
  const int top = k.KeysTop(0), bottom = top + k.GetKeySizes().white_height - 2;

  set<int> all, white;
  int last = -1;
  bool ordered = true;
  for (int x = 0; x < state_manager->GetStateWidth(); ++x) {
    const int note = k.NoteAt(Layout::ScreenMarginX, 0, x, top + 2);
    if (note >= 0) {
      ordered &= (note >= last);
      last = note;
      all.insert(note);
    }
    const int low = k.NoteAt(Layout::ScreenMarginX, 0, x, bottom);
    if (low >= 0)
      white.insert(low);
  }
  CHECK(ordered && all.size() == 88 && *all.begin() == 21 && *all.rbegin() == 108);
  CHECK(white.size() == 52 && *white.begin() == 21 && *white.rbegin() == 108);
}

static void TestPointers() {
  const int y = s_free->m_keyboard->KeysTop(0) + 2;
  const auto x = [](int note) { return s_free->m_keyboard->KeyLeft(Layout::ScreenMarginX, note) + 1; };

  MoveMouse(x(60), y);
  MouseDown();
  REQUIRE(s_free->m_held.size() == 1);
  CHECK(s_free->m_held.begin()->second == 60);
  MoveMouse(x(61), y);
  REQUIRE(s_free->m_held.size() == 1);
  CHECK(s_free->m_held.begin()->second == 61);
  MoveMouse(x(61), 100);
  CHECK(s_free->m_held.empty());
  MouseUp();

  // Pressed somewhere else
  MoveMouse(300, 100);
  MouseDown();
  MoveMouse(x(60), y);
  CHECK(s_free->m_held.empty());
  MouseUp();

  for (int note : { 60, 64, 67 })
    state_manager->SetTouch(note, x(note), y);
  Frame();
  CHECK(s_free->m_held.size() == 3);
  state_manager->EndTouch(64);
  Frame();
  CHECK(s_free->m_held.size() == 2);
  state_manager->ClearTouches();
  Frame();
  CHECK(s_free->m_held.empty());
  LeaveMouse();
}

// Space pauses and resumes, Enter ends
static void TestPause(bool metronome) {
  s_free->m_metronome.on = metronome;
  s_free->m_metronome.bpm = 100;
  s_free->m_metronome.beats = 4;
  const auto start = [&] {
    s_free->Clear();
    s_free->Record();
    if (metronome)
      Run(Bar() + 10000);
    s_free->NotePressed(60, 80);
  };

  start();
  Run(500000);
  const microseconds_t at = s_free->m_position;
  Key(KeySpace);
  CHECK(s_free->m_mode == FreePlayState::Paused && s_free->m_open.empty());
  Screenshot(metronome ? "freeplay-paused-metronome" : "freeplay-paused");
  Run(3000000);
  CHECK(s_free->m_position == at);
  Key(KeySpace);
  CHECK(s_free->m_mode == (metronome ? FreePlayState::CountIn : FreePlayState::Recording));
  CHECK(s_free->IsResuming() == metronome);

  if (metronome) {
    Key(KeySpace);
    CHECK(s_free->m_mode == FreePlayState::Paused && s_free->m_position == at);
    Key(KeySpace);
    for (int i = 0; i < 1000 && s_free->m_mode == FreePlayState::CountIn; ++i)
      Run(10000);
    CHECK(s_free->m_position >= at && s_free->m_position < at + 10000);
  }

  s_free->NotePressed(62, 80);
  Run(300000);
  s_free->NoteReleased(62);
  Key(KeyEnter);
  REQUIRE(T().Notes().size() == 2);
  CHECK(s_free->m_mode == FreePlayState::Stopped && T().Notes()[0].end <= at);
  CHECK(T().Notes()[1].start >= at && T().Notes()[1].start < at + 10000);

  // Ended while paused, and while counting
  for (bool resume : { false, true }) {
    start();
    Run(200000);
    s_free->PauseRecording();
    if (resume)
      s_free->ResumeRecording();
    s_free->Stop();
    CHECK(T().Notes().size() == 1 && s_free->m_position > 0);
  }
}

// Space shouldn't play what Enter, or the end of a part, just recorded
static void TestSpaceConflicts() {
  s_free->m_metronome.on = false;
  s_free->Clear();
  s_free->Record();
  s_free->NotePressed(60, 80);
  Run(200000);
  state_manager->KeyPress(KeySpace);
  Key(KeyEnter);
  CHECK(s_free->m_mode == FreePlayState::Stopped && T().Notes().size() == 1);

  s_free->m_since_end = 0;
  Key(KeySpace);
  CHECK(s_free->m_mode == FreePlayState::Stopped);
  s_free->m_since_end = 1000000;
  Key(KeySpace);
  CHECK(s_free->m_mode == FreePlayState::Playing);
  s_free->Stop();
}

static void TestCountIn() {
  s_free->m_metronome.on = true;
  s_free->Seek(0);
  s_free->Record();
  CHECK(s_free->m_mode == FreePlayState::CountIn);
  Run(1000000);
  s_free->NotePressed(50, 50);
  CHECK(s_free->m_recorded.empty());

  // A little early still counts
  Run(1300000);
  CHECK(s_free->m_mode == FreePlayState::CountIn);
  s_free->NotePressed(52, 60);
  CHECK(s_free->m_recorded.size() == 1);
  Screenshot("freeplay-count-in");
  Run(400000);
  CHECK(s_free->m_mode == FreePlayState::Recording);
  s_free->NoteReleased(52);
  s_free->Stop();
  REQUIRE(!T().Notes().empty());
  CHECK(T().Notes()[0].note == 52 && T().Notes()[0].start == 0);
}

static void TestTapeBar() {
  const int y = s_free->m_bar.y + 8;
  Click(s_free->XAt(1000000), y);
  CHECK(llabs(s_free->m_position - 1000000) < 10000 && !s_free->HasSelection());

  MoveMouse(s_free->XAt(500000), y);
  MouseDown();
  MoveMouse(s_free->XAt(1500000), y);
  MouseUp();
  CHECK(s_free->HasSelection());
  CHECK(llabs(s_free->m_selection_start - 500000) < 10000 && llabs(s_free->m_selection_end - 1500000) < 10000);
  Screenshot("freeplay");
  Press(KeyEscape);
  CHECK(Is<FreePlayState>() && !s_free->HasSelection());
}

static void TestButtons() {
  const int bpm = s_free->m_metronome.bpm;
  Click(s_free->m_faster);
  CHECK(s_free->m_metronome.bpm == bpm + 5);
  Click(s_free->m_beats);
  CHECK(s_free->m_metronome.beats == 6);
  Click(s_free->m_speed_down);
  CHECK(s_free->m_speed == 90);

  Metronome saved;
  saved.Load();
  CHECK(saved.on && saved.bpm == bpm + 5 && saved.beats == 6);

  const size_t notes = T().Notes().size();
  const string folder = MyMusic::Path() + "/Recordings";
  REQUIRE(folder.find(getenv("HOME")) == 0);
  Click(s_free->m_save);
  CHECK(s_free->m_naming && !FreePlayState::s_saved);
  Screenshot("freeplay-name");
  Press(KeyEnter);
  CHECK(!s_free->m_naming && FreePlayState::s_saved);

  int files = 0;
  DIR *dir = opendir(folder.c_str());
  REQUIRE(dir);
  while (const dirent *entry = readdir(dir)) {
    if (!MyMusic::IsMidiName(entry->d_name))
      continue;
    ++files;
    CHECK(Midi::ReadFromFile(folder + "/" + entry->d_name).Notes().size() == notes);
  }
  closedir(dir);
  CHECK(files == 1);

  Click(s_free->m_clear);
  CHECK(T().Empty());
  Click(s_free->m_undo);
  CHECK(T().Notes().size() == notes);

  for (const ButtonState *b : { &s_free->m_record, &s_free->m_play, &s_free->m_rewind, &s_free->m_erase, &s_free->m_clear,
                                &s_free->m_undo, &s_free->m_save, &s_free->m_speed_up, &s_free->m_split_button })
    CHECK(b->x + b->w <= state_manager->GetStateWidth() && b->y + b->h <= state_manager->GetStateHeight());

  // Beside each other, up to the right corner
  CHECK(s_free->m_beats.x + s_free->m_beats.w + 12 + 6 * 18 <= s_free->m_speed_down.x - 18 - VolumeSlider::Width);
  CHECK(s_free->m_speed_up.x + s_free->m_speed_up.w == state_manager->GetStateWidth() - Layout::ScreenMarginX);
}

// Like the window gives them
static void Type(const char *text) {
  SDL_Event event;
  SDL_zero(event);
  event.type = SDL_TEXTINPUT;
  SDL_strlcpy(event.text.text, text, sizeof(event.text.text));
  CHECK(TextInput::HandleEvent(event));
}

static bool TypeKey(SDL_Keycode key) {
  SDL_Event event;
  SDL_zero(event);
  event.type = SDL_KEYDOWN;
  event.key.keysym.sym = key;
  return TextInput::HandleEvent(event);
}

static void TestNaming() {
  const string folder = MyMusic::Path() + "/Recordings/";
  const auto exists = [&](const string &name) { return ifstream(folder + name).good(); };
  const Tape tape = T();
  REQUIRE(!tape.Notes().empty());
  FreePlayState::s_saved = false;
  Frame();

  // Canceling, in both ways
  Click(s_free->m_save);
  REQUIRE(s_free->m_naming);
  Press(KeyEscape);
  CHECK(!s_free->m_naming && !FreePlayState::s_saved && Is<FreePlayState>());
  CHECK(!TypeKey(SDLK_a));
  Click(s_free->m_save);
  Click(s_free->m_name_cancel);
  CHECK(!s_free->m_naming && !FreePlayState::s_saved);

  // Nothing below reacts, and the first letter replaces the suggestion
  Click(s_free->m_save);
  CHECK(TextInput::IsSelected());
  Press(KeySpace);
  Click(s_free->m_play);
  Click(s_free->m_back);
  CHECK(Is<FreePlayState>() && s_free->m_naming && s_free->m_mode == FreePlayState::Stopped);
  CHECK(TypeKey(SDLK_q) && TypeKey(SDLK_SPACE));
  Type("M");
  Type("y take");
  CHECK(TextInput::Text() == "My take");
  CHECK(TypeKey(SDLK_BACKSPACE) && TextInput::Text() == "My tak");
  Type("e 1.mid ");
  Click(s_free->m_name_ok);
  CHECK(!s_free->m_naming && FreePlayState::s_saved && exists("My take 1.mid"));
  CHECK(FreePlayState::s_saved_path == folder + "My take 1.mid");

  // What can't be used
  FreePlayState::s_saved = false;
  Click(s_free->m_save);
  for (const char *name : { "My take 1", " ", ".hidden", "../outside", "a/b" }) {
    TextInput::Begin(name, 50, false);
    Press(KeyEnter);
    CHECK(s_free->m_naming && !s_free->m_name_error.empty() && !FreePlayState::s_saved);
  }
  Screenshot("freeplay-name-error");
  CHECK(!exists(".hidden.mid") && !exists("../outside.mid"));
  TextInput::Begin("Caf\xC3\xA9", 50, false);
  Press(KeyEnter);
  CHECK(FreePlayState::s_saved && exists("Caf\xC3\xA9.mid"));

  // Not if the file is gone
  Frame();
  CHECK(s_free->CanPractice());
  Screenshot("freeplay-practice");
  const string path = FreePlayState::s_saved_path;
  remove(path.c_str());
  Click(s_free->m_save);
  CHECK(Is<FreePlayState>() && !s_free->CanPractice() && !FreePlayState::s_saved);

  Click(s_free->m_save);
  TextInput::Begin("Practice", 50, false);
  Press(KeyEnter);
  Click(s_free->m_save);
  REQUIRE(Is<TrackSelectionState>());
  CHECK(Is<TrackSelectionState>()->m_state.song_title == "Practice");
  CHECK(Is<TrackSelectionState>()->m_state.midi->Notes().size() == tape.Notes().size());
  Press(KeyEscape);

  // Another tape isn't what was saved
  OpenFreePlay();
  CHECK(T().Notes().size() == tape.Notes().size() && s_free->CanPractice());
  s_free->Clear();
  CHECK(!s_free->CanPractice());
  s_free->Undo();
  CHECK(!s_free->CanPractice() && T().Notes().size() == tape.Notes().size());
}

static void TestPlayPart() {
  const Tape kept = T();
  Tape tape;
  tape.Overwrite(0, 4000000, { { 0, 500000, 60, 80 }, { 1000000, 1500000, 62, 80 }, { 2500000, 3000000, 64, 80 } });
  T() = tape;
  s_free->m_speed = 100;
  s_free->Stop();

  const auto select = [](microseconds_t start, microseconds_t end) {
    s_free->m_selection_start = start;
    s_free->m_selection_end = end;
  };

  // Begins and ends with the part, again and again
  select(1000000, 2000000);
  s_free->Seek(0);
  for (int i = 0; i < 2; ++i) {
    s_free->Play();
    CHECK(s_free->m_position == 1000000);
    Run(300000);
    CHECK(s_free->m_sounding.size() == 1 && s_free->m_sounding.count(62));
    Run(5000000);
    CHECK(s_free->m_mode == FreePlayState::Stopped && s_free->m_position == 2000000 && s_free->m_sounding.empty());
  }

  // Goes on from inside of it
  s_free->Seek(1400000);
  s_free->Play();
  CHECK(s_free->m_position == 1400000);

  // Without it, or beyond it, up to the end
  s_free->Seek(2200000);
  Run(1000000);
  CHECK(s_free->m_mode == FreePlayState::Playing && s_free->m_position == 3200000);
  Run(5000000);
  CHECK(s_free->m_mode == FreePlayState::Stopped && s_free->m_position == 4000000);
  select(0, 0);
  s_free->Play();
  CHECK(s_free->m_position == 0);
  Run(5000000);
  CHECK(s_free->m_position == 4000000);

  // A part that was erased is as good as none
  select(3500000, 4000000);
  T().EraseFrom(3000000);
  s_free->Seek(0);
  s_free->Play();
  CHECK(s_free->m_position == 0);
  Run(5000000);
  CHECK(s_free->m_mode == FreePlayState::Stopped && s_free->m_position == 3000000);

  select(0, 0);
  T() = kept;
  s_free->Seek(0);
}

// Each hand with its instrument, kept for the profile and in the file
static void TestSound() {
  LeaveMouse();
  s_free->Stop();
  REQUIRE(s_free->m_split_on);
  CHECK(s_free->m_linked && s_free->Program(false) == 0 && s_free->Program(true) == 0);
  Click(s_free->m_sound);
  REQUIRE(s_free->m_sound_open && s_free->m_sound_hand == 0);

  const vector<int> &choices = SongInstrument::Choices();
  const auto choose = [&](int program) {
    const size_t i = find(choices.begin(), choices.end(), program) - choices.begin();
    CHECK(i < choices.size());
    if (i < choices.size())
      Click(s_free->m_instrument_choices[i]);
  };

  // Both at once, then the left hand alone
  choose(4);
  CHECK(s_free->m_linked && s_free->Program(false) == 4 && s_free->Program(true) == 4);
  Click(s_free->m_hand_choices[1]);
  CHECK(!s_free->m_linked && s_free->m_sound_hand == 2);
  choose(48);
  CHECK(s_free->Program(false) == 4 && s_free->Program(true) == 48);
  CHECK(s_free->SoundName() == "String Ensemble 1 / Electric Piano 1");
  LeaveMouse();
  Screenshot("freeplay-sound");

  // Nothing below gets the click that closes it
  Click(s_free->m_back);
  CHECK(!s_free->m_sound_open && Is<FreePlayState>());

  // Each key on the channel of its hand, until it's let go
  const int split = s_free->m_split;
  const FreePlayState::KeyId low(FreePlayState::Piano, split - 5), high(FreePlayState::Piano, split + 5);
  s_free->HoldKey(low, split - 5, 80);
  s_free->HoldKey(high, split + 5, 80);
  CHECK(s_free->m_key_channel[split - 5] == 1 && s_free->m_key_channel[split + 5] == 0);
  s_free->ReleaseKey(low);
  s_free->ReleaseKey(high);
  CHECK(s_free->m_key_channel.empty());

  // Saved with them
  const Tape kept = T();
  const bool click = s_free->m_metronome.on;
  T() = Tape();
  s_free->m_selection_start = s_free->m_selection_end = 0;
  s_free->m_metronome.on = false;
  s_free->Seek(0);
  s_free->Record();
  s_free->NotePressed(split + 4, 80);
  Run(300000);
  s_free->NoteReleased(split + 4);
  s_free->NotePressed(split - 8, 80);
  Run(300000);
  s_free->NoteReleased(split - 8);
  s_free->Stop();
  REQUIRE(T().Notes().size() == 2);
  FreePlayState::s_saved = false;
  Click(s_free->m_save);
  REQUIRE(s_free->m_naming);
  TextInput::Begin("Two instruments", 50, false);
  Press(KeyEnter);
  REQUIRE(FreePlayState::s_saved);
  const Midi midi = Midi::ReadFromFile(FreePlayState::s_saved_path);
  int right = -1, left = -1;
  for (const MidiTrack &track : midi.Tracks()) {
    if (track.HandLabel() == "Right Hand")
      right = track.InstrumentId();
    if (track.HandLabel() == "Left Hand")
      left = track.InstrumentId();
  }
  CHECK(right == 4 && left == 48);
  T() = kept;
  s_free->m_metronome.on = click;

  // Back again, they're the same
  Press(KeyEscape);
  OpenFreePlay();
  CHECK(!s_free->m_linked && s_free->Program(false) == 4 && s_free->Program(true) == 48);

  // Linked, the left hand gets the right one's
  Click(s_free->m_sound);
  Click(s_free->m_hand_choices[0]);
  CHECK(s_free->m_linked && s_free->Program(true) == 4);
  choose(0);
  Press(KeyEscape);
  CHECK(!s_free->m_sound_open && Is<FreePlayState>());
  CHECK(s_free->Program(false) == 0 && s_free->Program(true) == 0);
}

// The notes of the keys shown
static set<int> ShownKeys() {
  const KeyboardDisplay &k = *s_free->m_keyboard;
  set<int> all;
  for (int x = 0; x < state_manager->GetStateWidth(); ++x) {
    const int note = k.NoteAt(Layout::ScreenMarginX, 0, x, k.KeysTop(0) + 2);
    if (note >= 0)
      all.insert(note);
  }
  return all;
}

// A smaller keyboard, shown where it's played
static void TestKeys() {
  Click(s_free->m_sound);
  REQUIRE(s_free->m_sound_open);
  Click(s_free->m_size_choices[0]);
  CHECK(s_free->m_state.keyboard.GetSize() == KeyboardSize::Size25);
  CHECK_SAME(UserSetting::Get(KEYBOARD_SIZE_KEY, ""), KeyboardSize(KeyboardSize::Size25).GetValue());
  set<int> keys = ShownKeys();
  CHECK(keys.size() == 25 && *keys.begin() == 48 && *keys.rbegin() == 72);

  // An octave higher, from the panel or the keys
  Click(s_free->m_octave_up);
  CHECK(s_free->m_note_offset == 12);
  LeaveMouse();
  Screenshot("freeplay-keys");
  Press(KeyEscape);
  keys = ShownKeys();
  CHECK(keys.size() == 25 && *keys.begin() == 60 && *keys.rbegin() == 84);
  LeaveMouse();
  Screenshot("freeplay-25-keys");
  Press(KeyLess);
  keys = ShownKeys();
  CHECK(s_free->m_note_offset == 0 && *keys.begin() == 48);

  // All of them again: they don't move
  Press(KeyGreater);
  Click(s_free->m_sound);
  Click(s_free->m_size_choices.back());
  Press(KeyEscape);
  keys = ShownKeys();
  CHECK(s_free->m_state.keyboard.GetSize() == KeyboardSize::Size88 && keys.size() == 88 && *keys.begin() == 21);
  Press(KeyLess);
  CHECK(s_free->m_note_offset == 0);
}

static void TestEffects() {
  const FreePlayState::KeyId key(FreePlayState::Piano, 60);
  s_free->m_effects = HitEffects();
  s_free->HoldKey(key, 60, 80);
  const size_t burst = s_free->m_effects.Count();
  CHECK(burst > 0);
  // Held, it goes on sending them up
  s_free->AdvanceEffects(100000);
  CHECK(s_free->m_effects.Count() > burst);
  Screenshot("freeplay-effects");
  s_free->ReleaseKey(key);
  for (int i = 0; i < 30; ++i)
    s_free->AdvanceEffects(100000);
  CHECK(s_free->m_effects.Count() == 0);
}

static void TestLeaving() {
  LeaveMouse();
  s_free->m_since_end = 1000000;
  s_free->Seek(0);
  Press(KeySpace);
  CHECK(s_free->m_mode == FreePlayState::Playing);
  Press(KeyEscape);
  CHECK(Is<FreePlayState>() && s_free->m_mode == FreePlayState::Stopped);

  // The tape is still there later
  const size_t notes = T().Notes().size();
  Press(KeyEscape);
  OpenFreePlay();
  CHECK(T().Notes().size() == notes);
  Press(KeyHome);
  REQUIRE(Is<SongLibState>());
  CHECK(Is<SongLibState>()->IsHome());
}

// The metronome: Ctrl+M, or the lowest key held and the 4th white above it
static void TestClickShortcuts() {
  const bool on = s_free->m_metronome.on;
  Key(KeyClick);
  CHECK(s_free->m_metronome.on != on);
  Key(KeyClick);
  CHECK(s_free->m_metronome.on == on);

  // A0, and E1
  CHECK(!s_free->PianoCommand(21, true));
  // Struck together, a chord
  CHECK(!s_free->PianoCommand(28, true));
  s_free->m_lowest_since -= FreePlayState::CommandHold;
  CHECK(s_free->PianoCommand(28, true));
  CHECK(s_free->PianoCommand(28, false));
  s_free->UpdateButtons();
  CHECK(s_free->m_metronome.on != on);
  CHECK(!s_free->PianoCommand(26, true));
  CHECK(!s_free->PianoCommand(21, false));
  CHECK(!s_free->PianoCommand(28, true));
  Key(KeyClick);
  CHECK(s_free->m_metronome.on == on);
}

int main(int argc, char **argv) {
  StartGame(argc, argv);
  Start(new SongLibState(NewState(), true));
  Screenshot("home");
  OpenFreePlay();
  LeaveMouse();

  TestClickShortcuts();
  TestRecord();
  TestErase();
  TestKeyPlaces();
  TestPointers();

  const Tape tape = T();
  TestPause(false);
  TestPause(true);
  TestSpaceConflicts();
  s_free->Clear();
  T() = tape;

  TestCountIn();
  TestTapeBar();
  TestButtons();
  TestPlayPart();
  TestNaming();
  TestSound();
  TestKeys();
  TestEffects();
  TestLeaving();
  Finish();
}
