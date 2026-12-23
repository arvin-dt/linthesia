// Practicing a section of a song, and remembering it

#include "harness.h"
#include "Learn.h"
#include "LearnState.h"
#include "MyMusic.h"
#include "Uploads.h"
#include "Synths.h"

#include <algorithm>
#include <dirent.h>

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

static int BarX(size_t bar) { return s_play->timeToX(s_play->barStart(bar)) + 3; }

// A click plays from the bar, and only holding it or a double click selects it
static void TestClick() {
  // Outside the section, it's the whole song from there
  s_play->m_paused = true;
  Move(300, 300);
  Move(BarX(10), BarY());
  Down();
  CHECK(!s_play->dragShown());
  Up();
  CHECK(!Current().active && !s_play->m_paused);
  CHECK(Position() < s_play->barStart(10) && Position() > s_play->barStart(10) - 2100000);

  // Again, soon after
  Step(100000);
  Down();
  Up();
  CHECK(Current().active && Current().first == 10 && Current().last == 10);
  s_play->clearSection();

  // Held
  Step(500000);
  Move(BarX(6), BarY());
  Down();
  for (int i = 0; i < 20; ++i)
    Step(16000);
  CHECK(s_play->dragShown() && !Current().active);
  for (int i = 0; i < 30 && !Current().active; ++i)
    Step(16000);
  CHECK(Current().active && Current().first == 6 && Current().last == 6 && !s_play->m_section_dragging);
  Up();
  CHECK(Current().first == 6 && Current().last == 6);

  // Inside the section, it stays
  s_play->selectSection(4, 7);
  Step(500000);
  Move(BarX(5), BarY());
  Down();
  Up();
  CHECK(Current().active && Current().first == 4 && Current().last == 7);
  CHECK(Position() < s_play->barStart(5) && Position() >= s_play->barStart(4) - 2100000);
}

static void TestOnce() {
  Key(KeySectionRepeat);
  CHECK(!Current().repeat);
  for (int i = 0; i < 8000 && !s_play->m_paused; ++i)
    Step();
  CHECK(s_play->m_paused && s_play->m_section_done && Position() < s_play->barStart(4));

  // Again, after a bar is counted
  Move(310, 310);
  Key(KeySpace);
  const microseconds_t last = Position();
  CHECK(!s_play->m_paused && s_play->countInBeat() == 1 && Position() == last);
  for (int i = 0; i < 400 && s_play->m_resume_left > 0; ++i)
    Step();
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

  // Ctrl+Q quits, though Q may be a note
  {
    SDL_KeyboardEvent e;
    memset(&e, 0, sizeof(e));
    e.keysym.sym = SDLK_q;
    e.keysym.scancode = SDL_SCANCODE_Q;
    e.keysym.mod = KMOD_LCTRL;
    CHECK(main_loop_running);
    s_area->on_key_press(e);
    CHECK(!main_loop_running);
    main_loop_running = true;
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

// A file with a track of notes: (beat, note). The meter is like 3 for 3/4.
static string WriteSong(const string &name, int meter, const vector<pair<double, int> > &notes) {
  typedef pair<int, string> Event;
  vector<Event> events;
  for (const auto &n : notes) {
    const int on = static_cast<int>(n.first * 96);
    events.push_back(Event(on * 2 + 1, string("\x90", 1) + static_cast<char>(n.second) + "\x50"));
    events.push_back(Event((on + 12) * 2, string("\x80", 1) + static_cast<char>(n.second) + string("\0", 1)));
  }
  stable_sort(events.begin(), events.end(), [](const Event &a, const Event &b) { return a.first < b.first; });
  string track = string("\0\xff\x58\x04", 4) + static_cast<char>(meter) + string("\x02\x18\x08", 3);
  int at = 0;
  for (const Event &e : events) {
    const int delta = e.first / 2 - at;
    at += delta;
    if (delta >= 128)
      track += static_cast<char>(delta >> 7 | 0x80);
    track += static_cast<char>(delta & 0x7f);
    track += e.second;
  }
  track += string("\0\xff\x2f\0", 4);
  string file("MThd\0\0\0\x06\0\0\0\x01\0\x60MTrk\0\0", 20);
  file += static_cast<char>(track.size() >> 8);
  file += static_cast<char>(track.size() & 0xff);
  const string path = TestDir() + "/" + name;
  ofstream(path) << file << track;
  return path;
}

static void TestLearn() {
  // A waltz: A A B A, of two bars each. Bars of the game have 4 beats, these have 3.
  const int a[] = { 60, 64, 67, 62, 65, 69 }, b[] = { 72, 71, 69, 67, 65, 64 };
  vector<pair<double, int> > notes;
  for (int part = 0; part < 4; ++part)
    for (int i = 0; i < 6; ++i)
      notes.push_back(make_pair(part * 6 + i, part == 2 ? b[i] : a[i]));
  const Midi waltz = Midi::ReadFromFile(WriteSong("waltz.mid", 3, notes));
  const vector<Learn::Bar> bars = Learn::Bars(waltz);
  CHECK(bars.size() == 8 && bars[0].start == 0 && bars[1].start == waltz.TimeOfBeat(3));
  Learn::Plan plan = Learn::Find(waltz);
  REQUIRE(plan.repeated.size() == 1);
  CHECK(plan.repeated[0].first == 0 && plan.repeated[0].last == 1);
  CHECK(plan.repeated[0].places == vector<size_t>({ 0, 2, 6 }));
  CHECK(plan.bars == 8 && plan.covered == 6 && plan.to_learn == 2 && plan.hard.empty());
  CHECK(plan.repeated[0].Title() == "Bars 1 to 2" && plan.repeated[0].Detail() == "Played 3 times, also from bar 3 and 7");
  CHECK(plan.Summary() == "Learn 2 bars that come back, and you know 6 of the 8.");

  // A tiny bit early is still the same, a changed note isn't
  vector<pair<double, int> > changed = notes;
  changed[6].first -= 0.011;
  CHECK(Learn::Find(Midi::ReadFromFile(WriteSong("early.mid", 3, changed))).repeated[0].places.size() == 3);
  changed[6].second++;
  CHECK(Learn::Find(Midi::ReadFromFile(WriteSong("changed.mid", 3, changed))).repeated[0].places == vector<size_t>({ 0, 6 }));

  // Four bars with four times the notes, and only those. Nothing if it's the same everywhere.
  notes.clear();
  for (int bar = 0; bar < 20; ++bar)
    for (int i = 0; i < (bar >= 8 && bar < 12 ? 16 : 4); ++i)
      notes.push_back(make_pair(bar * 4 + i * (bar >= 8 && bar < 12 ? 0.25 : 1), 60 + (bar * 5 + i * 3) % 13));
  plan = Learn::Find(Midi::ReadFromFile(WriteSong("hard.mid", 4, notes)));
  REQUIRE(!plan.hard.empty());
  CHECK(plan.hard[0].first == 8 && plan.hard[0].last == 11 && plan.hard[0].effort > 3);
  CHECK(plan.hard[0].reasons == vector<string>({ "faster" }));
  for (size_t i = 1; i < plan.hard.size(); ++i)
    CHECK(plan.hard[i].first > 11 || plan.hard[i].last < 8);
  notes.erase(remove_if(notes.begin(), notes.end(), [](const auto &n) { return n.first != floor(n.first); }), notes.end());
  CHECK(Learn::Find(Midi::ReadFromFile(WriteSong("even.mid", 4, notes))).hard.empty());
  plan = Learn::Find(Midi::ReadFromFile(WriteSong("short.mid", 4, { make_pair(0.0, 60) })));
  CHECK(plan.hard.empty() && plan.repeated.empty() && plan.Summary().empty());

  // A song that's known: the theme comes back three times
  const Midi elise = Midi::ReadFromFile(Song("Classical/Fur_Elise-Beethoven.mid"));
  plan = Learn::Find(elise);
  REQUIRE(!plan.repeated.empty());
  CHECK(plan.repeated[0].places == vector<size_t>({ 0, 8, 22, 36 }));

  // Every song gives something sane
  vector<string> folders(1, MUSICDIR);
  int songs = 0;
  while (!folders.empty()) {
    const string folder = folders.back();
    folders.pop_back();
    if (DIR *dir = opendir(folder.c_str())) {
      while (struct dirent *ent = readdir(dir)) {
        const string path = folder + "/" + ent->d_name;
        if (ent->d_name[0] == '.')
          continue;
        if (MyMusic::IsDirectory(path))
          folders.push_back(path);
        else if (MyMusic::IsMidiName(path)) {
          const Midi m = Midi::ReadFromFile(path);
          const Learn::Plan p = Learn::Find(m);
          const size_t count = Learn::Bars(m).size();
          bool ok = p.covered <= p.bars && p.to_learn <= p.covered && p.bars <= static_cast<int>(count);
          for (const auto *list : { &p.hard, &p.repeated })
            for (const Learn::Part &part : *list) {
              const Section s = Learn::SectionOf(part, m);
              ok &= part.first <= part.last && part.last < count && s.start < s.end && s.first <= s.last &&
                    s.last < m.GetBarLines().size();
            }
          CHECK(ok);
          ++songs;
        }
      }
      closedir(dir);
    }
  }
  CHECK(songs > 300);
}

static void ClickPractice(size_t row) {
  LearnState *learn = Is<LearnState>();
  REQUIRE(learn && row < learn->m_rows.size());
  Click(learn->m_rows[row].practice);
}

static void TestLearnPage() {
  const string path = TestDir() + "/waltz.mid";
  SharedState state = NewState();
  SongLibState::UseSong(state, new Midi(Midi::ReadFromFile(path)), path);
  Start(new TrackSelectionState(state));
  REQUIRE(Is<TrackSelectionState>());
  LeaveMouse();
  Screenshot("title-learn");
  Is<TrackSelectionState>()->m_devices.SetSize(KeyboardSize(KeyboardSize::Size61));
  Click(Is<TrackSelectionState>()->m_learn_button);
  REQUIRE(Is<LearnState>());
  CHECK(Is<LearnState>()->m_rows.size() == 1 && Is<LearnState>()->m_warning.empty());
  CHECK(UserSetting::Get(KEYBOARD_SIZE_KEY, "") == KeyboardSize(KeyboardSize::Size61).GetValue());
  UserSetting::Set(KEYBOARD_SIZE_KEY, KeyboardSize(KeyboardSize::Size88).GetValue());

  // Exactly those bars, which aren't those of the game
  ClickPractice(0);
  REQUIRE(Is<PlayingState>());
  s_play = Is<PlayingState>();
  CHECK(Current().active && Current().repeat && Current().measures == 2);
  CHECK(s_play->sectionStart() == 0 && s_play->sectionEnd() == s_play->m_state.midi->TimeOfBeat(6));
  bool inside = !s_play->m_notes.empty();
  for (const auto &n : s_play->m_notes)
    inside &= n.start < s_play->sectionEnd();
  CHECK(inside);

  // Back, and nothing is left of it. Not even if Escape only ends the section first.
  for (int i = 0; i < 3 && Is<PlayingState>(); ++i)
    Press(KeyEscape);
  REQUIRE(Is<LearnState>());
  CHECK(!Is<LearnState>()->m_state.section.active && !Is<LearnState>()->m_state.from_learn);
  Press(KeyEscape);
  REQUIRE(Is<TrackSelectionState>());

  // From the song, the rest of the song is as it always was
  CHECK(!Is<TrackSelectionState>()->m_state.from_learn && !Is<TrackSelectionState>()->m_state.section.active);

  // Nothing stands out
  SongLibState::UseSong(state, new Midi(Midi::ReadFromFile(TestDir() + "/short.mid")), TestDir() + "/short.mid");
  Start(new LearnState(state));
  CHECK(Is<LearnState>()->m_rows.empty());
  LeaveMouse();
  Screenshot("learn-empty");

  // Several, on as many pages as they need, and all inside of the window
  const string elise = Song("Classical/Clementi_Opus_36_no_1_First_Movement.mid");
  SongLibState::UseSong(state, new Midi(Midi::ReadFromFile(elise)), elise);
  Start(new LearnState(state));
  REQUIRE(Is<LearnState>());
  LeaveMouse();
  Screenshot("learn");
  CHECK(Is<LearnState>()->m_rows.size() >= 3);
  for (const auto &r : Is<LearnState>()->m_rows)
    CHECK(r.practice.y + r.practice.h < state_manager->GetStateHeight() - Layout::ScreenMarginY);

  // Read from a recording with doubts: told, and what is hard isn't known
  const string mine = MyMusic::Path() + "/doubtful.mid";
  ofstream(mine) << ifstream(TestDir() + "/hard.mid").rdbuf();
  SongLibState::UseSong(state, new Midi(Midi::ReadFromFile(mine)), mine);
  Start(new LearnState(state));
  CHECK(!Is<LearnState>()->m_plan.hard.empty() && Is<LearnState>()->m_warning.empty());
  Uploads::Add("doubtful.mp3", Uploads::Check, "Many notes are very short", { mine });
  Uploads::Add("doubtful.mp3", Uploads::AlreadyThere, "", { mine });
  Start(new LearnState(state));
  CHECK(Is<LearnState>()->m_plan.hard.empty());
  CHECK(Is<LearnState>()->m_warning == "Read from doubtful.mp3, to check: Many notes are very short");
  LeaveMouse();
  Screenshot("learn-doubt");

  // As an earlier test damaged it
  RemoveSetting("sections.ini");

  // A remembered section is back, once it's played from elsewhere
  const string song = Song(Clementi);
  SongLibState::UseSong(state, new Midi(Midi::ReadFromFile(song)), song);
  Section kept;
  kept.active = kept.remember = true;
  kept.first = 2;
  kept.last = 3;
  SectionStore::Save(Progress::SongId(state.midi->Notes()), kept);
  Start(new LearnState(state));
  ClickPractice(0);
  REQUIRE(Is<PlayingState>());
  CHECK(Is<PlayingState>()->m_state.section.measures > 0);
  for (int i = 0; i < 3 && Is<PlayingState>(); ++i)
    Press(KeyEscape);
  REQUIRE(Is<LearnState>());
  SharedState after = Is<LearnState>()->m_state;
  Start(new PlayingState(after));
  CHECK(Is<PlayingState>()->m_state.section.active && Is<PlayingState>()->m_state.section.first == 2 &&
        Is<PlayingState>()->m_state.section.measures == 0);
}

static SharedState YouPlay(KeyboardSize size) {
  SharedState state = NewState();
  state.midi = new Midi(Midi::ReadFromFile(Song(Clementi)));
  state.track_properties = TrackStore::Load(*state.midi, true);
  for (size_t i = 0; i < state.track_properties.size(); ++i)
    state.track_properties[i].mode = state.midi->Tracks()[i].hasNotes() ? Track::ModeYouPlay : Track::ModeNotPlayed;
  state.keyboard = Keyboard::GetKeyboardDefaults(size);
  // From the start, not a section remembered by the tests before
  state.section = Section();
  state.section.profile = Progress::Current().id;
  return state;
}

// Before the first note, and while paused: the keys of your next notes,
// from where to where each hand goes, and the key of the song
static void TestHints() {
  Open(YouPlay(KeyboardSize::Size88));
  CHECK(s_play->showsHints());
  CHECK(s_play->m_song_key == "C major");
  CHECK(!s_play->m_hint_keys.empty());
  CHECK(s_play->m_hint_text.find("Key of C major") == 0);
  CHECK(s_play->m_hint_text.find("hand: ") != string::npos || s_play->m_hint_text.find("Track ") != string::npos);
  CHECK(s_play->m_hint_text.find("Your keys") == string::npos);
  LeaveMouse();
  Screenshot("play-hints");

  // Gone as the first one comes, back while paused, for what comes next
  for (int i = 0; i < 2000 && s_play->showsHints(); ++i)
    Step();
  CHECK(!s_play->showsHints() && s_play->m_hint_keys.empty());
  for (int i = 0; i < 60; ++i)
    Step();
  Key(KeySpace);
  REQUIRE(s_play->m_paused);
  Step();
  CHECK(s_play->showsHints() && !s_play->m_hint_keys.empty());
  Screenshot("play-hints-paused");
}

// Alone too: a bar counted before the first note, and after a pause,
// while the song waits
static void TestCountIn() {
  Open(YouPlay(KeyboardSize::Size88));
  REQUIRE(s_play->m_together == PlayingState::Solo);
  vector<int> beats;
  for (int i = 0; i < 2000 && Position() < s_play->m_state.midi->GetDeadAirStartOffsetMicroseconds(); ++i) {
    Step();
    const int beat = s_play->countInBeat();
    if (beat && (beats.empty() || beats.back() != beat))
      beats.push_back(beat);
  }
  REQUIRE(!beats.empty());
  CHECK(beats.front() == 1 && beats.back() == s_play->m_count_beats && beats.size() == static_cast<size_t>(s_play->m_count_beats));
  Screenshot("play-count-in");

  for (int i = 0; i < 100; ++i)
    Step();
  Key(KeySpace);
  REQUIRE(s_play->m_paused);
  Key(KeySpace);
  const microseconds_t held = Position();
  CHECK(!s_play->m_paused && s_play->m_resume_left > 0 && s_play->countInBeat() == 1);
  beats.clear();
  for (int i = 0; i < 400 && s_play->m_resume_left > 0; ++i) {
    CHECK(Position() == held);
    const int beat = s_play->countInBeat();
    if (beat && (beats.empty() || beats.back() != beat))
      beats.push_back(beat);
    Step();
  }
  CHECK(beats.size() >= 2 && beats.front() == 1 && beats.back() == s_play->m_resume_beats);
  Step();
  CHECK(Position() > held);

  // Paused again while counting, it's forgotten
  Key(KeySpace);
  Key(KeySpace);
  CHECK(s_play->m_resume_left > 0);
  Key(KeySpace);
  CHECK(s_play->m_paused && s_play->m_resume_left == 0);
}

// R: the whole song as a section, repeated, as one dragged over all the
// bars; with a section, its repeat
static void TestRepeatSong() {
  Open(YouPlay(KeyboardSize::Size88));
  for (int i = 0; i < 100; ++i)
    Step();
  Key(KeyRepeatSong);
  const Section &section = s_play->m_state.section;
  CHECK(section.active && section.repeat && section.first == 0 && section.last == s_play->m_bars.size() - 1);
  CHECK(s_play->isWholeSong() && s_play->sectionText(section.first, section.last) == "Whole song");
  CHECK(s_play->m_trim_message == "The whole song is repeated");
  LeaveMouse();
  Screenshot("play-repeat-song");

  // Over at the end, it starts again
  s_play->seekTo(s_play->sectionEnd() - 300000);
  bool again = false;
  for (int i = 0; i < 400 && !again && !state_manager->m_next_state; ++i) {
    const microseconds_t before = Position();
    Step();
    again = Position() < before;
  }
  CHECK(again && !state_manager->m_next_state && !s_play->m_paused);

  // Then once, and back to the whole song as it was
  Key(KeyRepeatSong);
  CHECK(section.active && !section.repeat && s_play->m_trim_message == "The whole song is played once");
  s_play->clearSection();
  CHECK(!section.active);

  // A section's own repeat
  s_play->selectSection(2, 3);
  const bool repeat = section.repeat;
  Key(KeyRepeatSong);
  CHECK(section.active && section.first == 2 && section.last == 3 && section.repeat != repeat);
  s_play->clearSection();
}

// A smaller keyboard is shown where most of your part is, and follows the
// octave; what's beyond it is played for you
static void TestSmallKeyboard() {
  Open(YouPlay(KeyboardSize::Size25));
  const int offset = s_play->m_note_offset;
  CHECK(offset % 12 == 0 && offset / 12 == s_play->bestOctaves());
  const Keyboard &shown = s_play->m_shown_keyboard;
  CHECK(shown.GetMinPlayableNote() == 48 + offset && shown.GetMaxPlayableNote() == 72 + offset);
  CHECK(s_play->m_hint_text.find("Your keys: ") != string::npos);

  // As many of your notes as anywhere else
  const auto inside = [&](int low) {
    int count = 0;
    for (const TranslatedNote &n : s_play->m_state.midi->Notes())
      count += s_play->isUserPlayableTrack(n.track_id) && static_cast<int>(n.note_id) >= low && static_cast<int>(n.note_id) <= low + 24;
    return count;
  };
  for (int o = -4; o <= 4; ++o)
    CHECK(inside(48 + 12*o) <= inside(48 + offset));

  const auto asked = [&](const TranslatedNote &n) {
    return s_play->isUserPlayableTrack(n.track_id) && n.state == UserPlayable;
  };
  bool right = true;
  for (const TranslatedNote &n : s_play->m_notes)
    if (s_play->isUserPlayableTrack(n.track_id))
      right &= asked(n) == (static_cast<int>(n.note_id) >= 48 + offset && static_cast<int>(n.note_id) <= 72 + offset);
  CHECK(right);
  LeaveMouse();
  Screenshot("play-25-keys");

  // An octave up: the keys move, and so do the notes asked for
  Key(offset < 36 ? KeyGreater : KeyLess);
  const int now = s_play->m_note_offset;
  CHECK(now != offset && s_play->m_shown_keyboard.GetMinPlayableNote() == 48 + now);
  right = true;
  for (const TranslatedNote &n : s_play->m_notes)
    if (s_play->isUserPlayableTrack(n.track_id) && n.start > Position())
      right &= asked(n) == (static_cast<int>(n.note_id) >= 48 + now && static_cast<int>(n.note_id) <= 72 + now);
  CHECK(right);
}

// How many keys a controller has, by its name, and chosen once for it
static void TestControllerSizes() {
  CHECK(Synths::KeysOf("Arturia MiniLab 3 MIDI 1") == 25);
  CHECK(Synths::KeysOf("MiniLab3 MIDI") == 25);
  CHECK(Synths::KeysOf("Launchkey Mini MK3 MIDI 1") == 25);
  CHECK(Synths::KeysOf("Launchkey MK3 49 LKMK3 MIDI Port") == 49);
  CHECK(Synths::KeysOf("KeyStep 32") == 37);
  CHECK(Synths::KeysOf("Arturia KeyStep 37 MIDI 1") == 37);
  CHECK(Synths::KeysOf("MPK225") == 25 && Synths::KeysOf("MPK249 MIDI") == 49 && Synths::KeysOf("MPK261") == 61);
  CHECK(Synths::KeysOf("microKEY2-37 KEYBOARD") == 37);
  CHECK(Synths::KeysOf("Keystation 88 MK3") == 88);
  CHECK(Synths::KeysOf("Komplete Kontrol S61 MK2") == 61);
  // Pianos say their model, not their keys
  CHECK(Synths::KeysOf("Digital Piano MIDI 1") == 0 && Synths::KeysOf("P-125") == 0 && Synths::KeysOf("USB Midi MIDI 1") == 0);

  UserSetting::Set(KEYBOARD_SIZE_KEY, "88");
  CHECK(Devices::SizeOfInput("MiniLab3 MIDI"));
  CHECK_SAME(UserSetting::Get(KEYBOARD_SIZE_KEY, ""), "25");
  // Then what the user chooses stays
  UserSetting::Set(KEYBOARD_SIZE_KEY, "37");
  CHECK(!Devices::SizeOfInput("MiniLab3 MIDI"));
  CHECK_SAME(UserSetting::Get(KEYBOARD_SIZE_KEY, ""), "37");
  UserSetting::Set(KEYBOARD_SIZE_KEY, "88");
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
  TestClick();
  TestOnce();
  TestKeys();
  TestLearning();
  TestEscape();
  TestKept(state);
  TestRemember(state);
  TestLearn();
  TestLearnPage();
  TestHints();
  TestCountIn();
  TestRepeatSong();
  TestSmallKeyboard();
  TestControllerSizes();
  Finish();
}
