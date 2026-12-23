// Streaks, what they're rewarded with, and the score of each hand

#include "harness.h"
#include "Streak.h"

static PlayingState *s_play;

static void Step(int microseconds = 16000) {
  s_play->m_last_delta_microseconds = microseconds;
  s_play->m_state_microseconds += microseconds;
  state_manager->m_inside_update = true;
  s_play->Update();
  state_manager->m_inside_update = false;
  state_manager->m_key_presses = 0;
  state_manager->m_mouse.newPress = state_manager->m_mouse.released = MouseButtons();
}

static void TestRewards() {
  Streak s;
  vector<int> rewarded;
  for (int i = 1; i <= 220; ++i)
    if (s.Hit(i * 100000LL) > 0)
      rewarded.push_back(i);
  CHECK(rewarded == vector<int>({ 5, 12, 21, 32, 45, 60, 77, 96, 117, 140, 165, 190, 215 }));
  CHECK(s.Count() == 220 && s.Best() == 220 && s.IsRecord());

  // A chord is one moment, also if its notes aren't exactly together
  Streak chords;
  for (int i = 1; i <= 4; ++i)
    for (int note = 0; note < 4; ++note)
      CHECK(chords.Hit(i * 200000LL + note * 9000) == 0);
  CHECK(chords.Count() == 4);
  CHECK(chords.Hit(2000000) == 1);

  // Records, and what was already reached
  chords.Break();
  CHECK(chords.Count() == 0 && chords.Best() == 5);
  chords.NewPass();
  for (int i = 1; i <= 12; ++i) {
    const int level = chords.Hit(i * 200000LL);
    CHECK(level == (i == 5 ? 1 : i == 12 ? 2 : 0));
    CHECK(chords.IsRecord() == (i > 5));
  }

  // Loops go on, but the same moment doesn't count twice in one
  Streak loop;
  CHECK(loop.Hit(0) == 0 && loop.Hit(0) == 0 && loop.Count() == 1);
  loop.NewPass();
  CHECK(loop.Hit(0) == 0 && loop.Count() == 2);

  for (int level = 0; level < 20; ++level) {
    CHECK(!Streak::Praise(level).empty());
    CHECK(Streak::SavedPraise(level) != "Unstoppable!" && Streak::SavedPraise(level) != "Brilliant!");
  }
}

// Saves banked at 20, 50, 100, 200..., each forgiving a slip
static void TestSaves() {
  Streak s;
  vector<int> banked;
  for (int i = 1; i <= 420; ++i) {
    s.Hit(i * 100000LL);
    if (s.JustSaved())
      banked.push_back(i);
  }
  CHECK(banked == vector<int>({ 20, 50, 100 }));  // at most 3
  CHECK(s.Saves() == Streak::MaxSaves);

  // A slip, and all that goes wrong before the next right note, is one
  s.Break();
  s.Break();
  s.Break();
  CHECK(s.Count() == 420 && s.Saves() == 2 && s.Slips() == 1 && s.Clean() == 0);
  CHECK(s.Best() == 420 && s.Longest() == 420);

  // It goes on, but isn't the best: that's only clean
  for (int i = 421; i <= 460; ++i)
    s.Hit(i * 100000LL);
  CHECK(s.Count() == 460 && s.Clean() == 40 && s.Best() == 420 && s.Longest() == 460);
  CHECK(!s.IsRecord() && s.IsSavedRecord());
  CHECK(s.Saves() == 2);

  // Banked again where it got to
  for (int i = 461; i <= 520; ++i)
    s.Hit(i * 100000LL);
  CHECK(s.Saves() == 3);

  // Out of saves, it's over
  for (int i = 0; i < 3; ++i) {
    s.Break();
    s.Hit((600 + i) * 100000LL);
  }
  CHECK(s.Saves() == 0 && s.Slips() == 4 && s.Count() == 523);
  s.Break();
  CHECK(s.Count() == 0 && s.Slips() == 0 && s.Best() == 420 && s.Longest() == 523);

  // From the start, the next is at 20 again
  s.NewPass();
  for (int i = 1; i <= 20; ++i)
    s.Hit(i * 100000LL);
  CHECK(s.JustSaved() && s.Saves() == 1);

  // Seeking ends the run, saves too
  s.Reset();
  CHECK(s.Count() == 0 && s.Saves() == 0);

  // No save on a run that isn't
  Streak none;
  none.Break();
  CHECK(none.Count() == 0 && none.Saves() == 0);
}

static void TestFireworks() {
  Fireworks small, large;
  small.Launch(3, false, 800, 470);
  large.Launch(3, true, 800, 470);
  CHECK(small.Active() && large.Count() > 2 * small.Count());
  for (int i = 0; i < 200; ++i)
    large.Launch(6, true, 800, 470);
  CHECK(large.Count() <= 400);
  for (int i = 0; i < 200; ++i)
    large.Advance(16000);
  CHECK(!large.Active());
}

static void TestHitEffects() {
  HitEffects effects;
  const SDL_Color color = { 10, 200, 90, 255 };
  effects.Launch("off", 100, 100, 20, color);
  CHECK(effects.Count() == 0);
  for (const char *kind : { "sparks", "fire", "drops" })
    effects.Launch(kind, 100, 100, 20, color);
  CHECK(effects.Count() > 30);
  for (int i = 0; i < 100; ++i)
    effects.Launch("fire", 100, 100, 20, color);
  CHECK(effects.Count() <= 700);
  for (int i = 0; i < 100; ++i)
    effects.Advance(16000);
  CHECK(effects.Count() == 0);
}

// All at once, as the notes of a chord have to be held together
static void Play(const vector<int> &notes) {
  for (int status : { 0x90, 0x80 })
    for (int note : notes)
      s_play->HandleNote(MidiEvent::Build(MidiEventSimple(status, note, status == 0x90 ? 80 : 0)));
}

// Plays what is due, without a mistake
static void PlayUntil(int count) {
  for (int i = 0; i < 20000 && s_play->m_streak.Count() < count; ++i) {
    Step();
    const microseconds_t now = s_play->m_state.midi->GetSongPositionInMicroseconds();
    vector<int> due;
    for (const auto &n : s_play->m_notes)
      if (n.state == UserPlayable && n.start <= now)
        due.push_back(n.note_id);
    Play(due);
  }
}

static void TestPlaying() {
  SharedState state = NewState();
  state.midi = new Midi(Midi::ReadFromFile(Song(Clementi)));
  state.song_title = "Clementi Opus 36 no 1 First Movement";
  state.track_properties = TrackStore::Load(*state.midi, true);
  s_play = new PlayingState(state);
  s_play->m_manager = state_manager;
  s_play->Init();
  state_manager->m_current_state = s_play;
  Step();
  Step();
  CHECK(s_play->m_recorder.Get().hand == "both");

  PlayUntil(5);
  // Each was played right on time
  CHECK(s_play->m_hit_effects.Count() > 0);
  CHECK(s_play->m_fireworks.Active() && s_play->m_praise == "Nice!" && s_play->m_praise_left > 0);
  for (int i = 0; i < 12; ++i)
    s_play->m_fireworks.Advance(16000);
  Screenshot("streak");
  PlayUntil(45);
  for (int i = 0; i < 25; ++i)
    s_play->m_fireworks.Advance(16000);
  Screenshot("streak-long");

  const SongStatistics &stats = s_play->m_state.stats;
  CHECK(stats.best_streak == 45 && stats.Points() > 0);
  CHECK(stats.left_score > 0 && stats.right_score > 0);
  CHECK(fabs(stats.left_score + stats.right_score - stats.score) < 0.01);
  CHECK(stats.LeftPoints() + stats.RightPoints() == stats.Points());

  // A wrong key, forgiven by the save banked at 20
  CHECK(s_play->m_streak.Saves() == 1);
  s_play->m_required_notes.clear();
  Play({ 21 });
  CHECK(s_play->m_streak.Count() == 45 && s_play->m_streak.Saves() == 0);
  CHECK(s_play->m_praise == "Slip saved" && s_play->m_praise_left > 0);
  PlayUntil(48);
  CHECK(stats.best_streak == 45 && stats.longest_streak == 48);

  // Another, and the sparks when it comes back
  s_play->m_required_notes.clear();
  Play({ 21 });
  CHECK(s_play->m_streak.Count() == 0 && stats.best_streak == 45);
  PlayUntil(5);
  CHECK(s_play->m_praise == "Back on track!");

  // Seeking ends it, and the start of a section doesn't
  state_manager->KeyPress(KeyForward);
  Step();
  CHECK(s_play->m_streak.Count() == 0);
  s_play->selectSection(2, 8);
  PlayUntil(3);
  s_play->goToSectionStart();
  CHECK(s_play->m_streak.Count() == 3);

  // Hesitating is fine for a while
  for (int i = 0; i < 3000 && s_play->m_required_notes.empty(); ++i)
    Step();
  REQUIRE(!s_play->m_required_notes.empty());
  Step(1500000);
  CHECK(s_play->m_streak.Count() == 3);
  Step(1600000);
  CHECK(s_play->m_streak.Count() == 0);

  // As much as can be shown at once, in a narrow place
  s_play->m_state.stats.left_score = 1234567;
  s_play->m_state.stats.score = 3456789;
  s_play->m_state.stats.longest_streak = 1048;
  s_play->m_should_retry = true;
  s_play->m_state.song_title = "A very long name of a song that can't possibly fit into the top of a small screen";
  Screenshot("streak-wide");

  SharedState after = s_play->m_state;
  after.stats.attempt = s_play->m_recorder.Get();
  Start(new StatsState(after));
  after.stats.attempt.on_time = 0;
  Start(new StatsState(after));
  CHECK(Is<StatsState>()->m_timing_tier == 0);
  after.stats.attempt.on_time = after.stats.notes_user_could_have_played;
  Start(new StatsState(after));
  StatsState *page = Is<StatsState>();
  CHECK(page->m_timing_tier == 3);
  // Without waiting for it
  page->m_next_volley = 0;
  Frame();
  CHECK(page->m_celebration.Count() > 0);
  Screenshot("streak-stats");
  Start(new TrackSelectionState(after));
  LeaveMouse();
  Screenshot("streak-tracks");
}

static Track::Mode ModeOf(TrackHand hand) {
  const auto &tracks = s_play->m_state.midi->Tracks();
  for (size_t i = 0; i < tracks.size(); ++i)
    if (tracks[i].hasNotes() && tracks[i].Hand() == hand)
      return s_play->m_state.track_properties[i].mode;
  return Track::ModeCount;
}

static void Press(GameKey key, int) { state_manager->KeyPress(key); Step(); }

static void ClickOn(const ButtonState &b) {
  state_manager->MouseMove(b.x + b.w / 2 - 1, b.y + b.h / 2); Step();
  state_manager->MouseMove(b.x + b.w / 2, b.y + b.h / 2); Step();
  state_manager->MousePress(MouseLeft); Step();
  state_manager->MouseRelease(MouseLeft); Step();
}

static int Playable() {
  int count = 0;
  for (const auto &n : s_play->m_notes)
    count += n.state == UserPlayable;
  return count;
}

static void OpenModes(const string &path, Track::Mode left, Track::Mode right) {
  SharedState state = NewState();
  state.midi = new Midi(Midi::ReadFromFile(Song(path)));
  state.track_properties.resize(state.midi->Tracks().size());
  for (size_t i = 0; i < state.track_properties.size(); ++i) {
    const MidiTrack &t = state.midi->Tracks()[i];
    if (t.hasNotes())
      state.track_properties[i].mode = t.Hand() == HandLeft ? left : t.Hand() == HandRight ? right : Track::ModePlayedAutomatically;
  }
  s_play = new PlayingState(state);
  s_play->m_manager = state_manager;
  s_play->Init();
  state_manager->m_current_state = s_play;
  Step();
  Step();
}

static bool Piano(int note, bool down) {
  return s_play->pianoCommand(MidiEvent::Build(MidiEventSimple(down ? 0x90 : 0x80, note, down ? 80 : 0)));
}

// The lowest key held, and a white key above it
static void TestPianoKeys() {
  OpenModes(Clementi, Track::ModeYouPlay, Track::ModeYouPlay);
  const int lowest = s_play->lowestKey();
  CHECK(lowest == 21);  // A0 of 88 keys

  // Clementi has no A0, so the key is only for commands
  CHECK(Piano(lowest, true));
  CHECK(!Piano(22, true));  // a black key plays
  CHECK(Piano(23, true) && s_play->m_piano_command == PlayingState::PianoPause);
  Step();
  CHECK(s_play->m_paused);
  CHECK(Piano(23, false));
  CHECK(Piano(23, true));
  Step();
  CHECK(!s_play->m_paused);
  Piano(23, false);

  // Not without the lowest key
  CHECK(Piano(lowest, false));
  CHECK(!Piano(23, true));
  Piano(23, false);

  // Restarting keeps the time but not the score
  for (int i = 0; i < 400; ++i)
    Step();
  const microseconds_t before = s_play->m_state.midi->GetSongPositionInMicroseconds();
  Piano(lowest, true);
  CHECK(Piano(24, true) && s_play->m_piano_command == PlayingState::PianoRestart);
  Step();
  Step();
  CHECK(s_play->m_state.midi->GetSongPositionInMicroseconds() < before);
  CHECK(!s_play->m_discard_score);  // a new attempt
  Piano(24, false);

  // A fifth white key is a note again
  CHECK(!Piano(28, true));
  Piano(28, false);

  CHECK(Piano(26, true) && s_play->m_piano_command == PlayingState::PianoClose);
  Step();
  CHECK(s_play->m_discard_score && s_play->m_attempt_saved);
  CHECK(state_manager->m_next_state != 0);
}

static void TestModes() {
  OpenModes(Clementi, Track::ModePlayedAutomatically, Track::ModeYouPlay);
  CHECK(s_play->hasHands() && s_play->how() == PlayingState::HowPlay && s_play->who() == PlayingState::WhoRight);
  Press(KeyMode, 0);
  CHECK(s_play->how() == PlayingState::HowAuto);
  Press(KeyMode, 0);
  CHECK(s_play->how() == PlayingState::HowLearn && ModeOf(HandLeft) == Track::ModePlayedAutomatically);
  Press(KeyMode, 0);
  CHECK(s_play->how() == PlayingState::HowPlay);

  // Each button, and they're apart from everything
  const auto &w = s_play->m_who_buttons;
  const auto &h = s_play->m_how_buttons;
  for (const ButtonState *b : { &w[0], &w[1], &w[2], &h[0], &h[1], &h[2] }) {
    CHECK(b->x >= 0 && b->x + b->w <= state_manager->GetStateWidth() && b->y + b->h <= state_manager->GetStateHeight());
    CHECK(b->y >= s_play->m_zoom_out.y + s_play->m_zoom_out.h);
  }
  ClickOn(w[PlayingState::WhoLeft]);
  CHECK(ModeOf(HandLeft) == Track::ModeYouPlay && ModeOf(HandRight) == Track::ModePlayedAutomatically);
  ClickOn(w[PlayingState::WhoBoth]);
  CHECK(ModeOf(HandLeft) == Track::ModeYouPlay && ModeOf(HandRight) == Track::ModeYouPlay);
  Screenshot("modes-both");
  ClickOn(h[PlayingState::HowAuto]);
  CHECK(s_play->how() == PlayingState::HowAuto && Playable() == 0 && s_play->who() == PlayingState::WhoBoth);
  Screenshot("modes-auto");

  // From listening, a hand is played
  ClickOn(w[PlayingState::WhoRight]);
  CHECK(s_play->how() == PlayingState::HowLearn && ModeOf(HandRight) == Track::ModeLearning);
  Press(KeyYouPlay, 0);
  for (PlayingState::Who next : { PlayingState::WhoBoth, PlayingState::WhoLeft, PlayingState::WhoRight }) {
    Press(KeyHands, 0);
    CHECK(s_play->who() == next);
  }

  // Each by its own key
  Press(KeyAuto, 0);
  CHECK(s_play->how() == PlayingState::HowAuto);
  Press(KeyYouPlay, 0);
  CHECK(s_play->how() == PlayingState::HowPlay);
  Press(KeyLearn, 0);
  CHECK(s_play->how() == PlayingState::HowLearn);
  Press(KeyYouPlay, 0);
  Press(KeyHandLeft, 0);
  CHECK(s_play->who() == PlayingState::WhoLeft);
  Press(KeyHandBoth, 0);
  CHECK(s_play->who() == PlayingState::WhoBoth);
  Press(KeyHandRight, 0);
  CHECK(s_play->who() == PlayingState::WhoRight);

  // The keys as they are typed
  const auto type = [](SDL_Keycode sym, SDL_Scancode code, int mod) {
    SDL_KeyboardEvent e;
    memset(&e, 0, sizeof(e));
    e.keysym.sym = sym;
    e.keysym.scancode = code;
    e.keysym.mod = static_cast<Uint16>(mod);
    s_area->on_key_press(e);
    Step();
  };
  type(SDLK_a, SDL_SCANCODE_A, 0);
  CHECK(s_play->how() == PlayingState::HowAuto);
  type(SDLK_k, SDL_SCANCODE_K, KMOD_CTRL);
  CHECK(s_play->how() == PlayingState::HowAuto);
  type(SDLK_k, SDL_SCANCODE_K, 0);
  CHECK(s_play->how() == PlayingState::HowPlay);
  type(SDLK_z, SDL_SCANCODE_Z, 0);
  CHECK(s_play->who() == PlayingState::WhoLeft);
  type(SDLK_F9, SDL_SCANCODE_F9, 0);
  CHECK(s_play->who() == PlayingState::WhoRight);

  // They're shown over the song, which waits, and go on like before
  type(SDLK_SLASH, SDL_SCANCODE_SLASH, 0);
  CHECK(!s_play->m_bindings_shown);
  type(SDLK_SLASH, SDL_SCANCODE_SLASH, KMOD_SHIFT);
  CHECK(s_play->m_bindings_shown && s_play->m_paused);
  Screenshot("bindings");
  const microseconds_t shown_at = s_play->m_state.midi->GetSongPositionInMicroseconds();
  for (int i = 0; i < 20; ++i)
    Step();
  type(SDLK_a, SDL_SCANCODE_A, 0);
  CHECK(s_play->how() == PlayingState::HowPlay && s_play->m_state.midi->GetSongPositionInMicroseconds() == shown_at);
  type(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, 0);
  CHECK(!s_play->m_bindings_shown && !s_play->m_paused && state_manager->m_current_state == s_play && !state_manager->m_next_state);
  for (int i = 0; i < 5; ++i)
    Step();
  CHECK(s_play->m_state.midi->GetSongPositionInMicroseconds() > shown_at);
  type(SDLK_F1, SDL_SCANCODE_F1, 0);
  CHECK(s_play->m_bindings_shown);
  type(SDLK_F1, SDL_SCANCODE_F1, 0);
  CHECK(!s_play->m_bindings_shown);
  ClickOn(s_play->m_bindings_button);
  CHECK(s_play->m_bindings_shown);
  ClickOn(h[PlayingState::HowAuto]);
  CHECK(!s_play->m_bindings_shown && s_play->how() == PlayingState::HowPlay);

  // Paused stays paused
  s_play->m_paused = true;
  type(SDLK_QUESTION, SDL_SCANCODE_UNKNOWN, 0);
  type(SDLK_QUESTION, SDL_SCANCODE_UNKNOWN, 0);
  CHECK(s_play->m_paused && !s_play->m_bindings_shown);
  s_play->m_paused = false;

  // Remember, only if there's a section
  type(SDLK_m, SDL_SCANCODE_M, 0);
  CHECK(!s_play->m_state.section.remember);
  s_play->selectSection(1, 2);
  type(SDLK_m, SDL_SCANCODE_M, 0);
  CHECK(s_play->m_state.section.remember);
  type(SDLK_m, SDL_SCANCODE_M, 0);
  CHECK(!s_play->m_state.section.remember);
  s_play->clearSection();

  // Goes on from where it is, and only what comes can be played
  while (s_play->m_state.midi->GetSongPositionInMicroseconds() < 10000000)
    Step();
  const microseconds_t position = s_play->m_state.midi->GetSongPositionInMicroseconds();
  const int before = Playable();
  ClickOn(w[PlayingState::WhoLeft]);
  CHECK(abs(s_play->m_state.midi->GetSongPositionInMicroseconds() - position) < 200000);
  for (const auto &n : s_play->m_notes)
    if (n.state == UserPlayable)
      CHECK(n.start >= position && s_play->m_state.midi->Tracks()[n.track_id].Hand() == HandLeft);
  CHECK(Playable() > 0 && Playable() != before);
  CHECK(s_play->m_look_ahead_you_play_note_count > 0 && s_play->m_any_you_play_tracks && !s_play->m_any_learning_track);

  // Each is an attempt of its own
  s_play->m_state.stats.score = 500;
  s_play->m_state.stats.total_notes_user_pressed = 3;
  ClickOn(w[PlayingState::WhoRight]);
  CHECK(s_play->m_state.stats.score == 0 && s_play->m_state.stats.total_notes_user_pressed == 0);
  CHECK(s_play->m_recorder.Get().hand == "right" && !s_play->m_attempt_saved);
  const auto kept = s_play->m_recorder.Get().started_at;
  s_play->m_state.stats.score = 500;
  ClickOn(w[PlayingState::WhoRight]);
  CHECK(s_play->m_state.stats.score == 500 && s_play->m_recorder.Get().started_at == kept);

  // In a section, only its notes
  s_play->selectSection(4, 5);
  ClickOn(w[PlayingState::WhoBoth]);
  for (const auto &n : s_play->m_notes)
    CHECK(n.start >= s_play->sectionStart() && n.start < s_play->sectionEnd());
  CHECK(Playable() > 0 && s_play->m_state.section.active);
  s_play->clearSection();

  // While paused too
  s_play->m_paused = true;
  Press(KeyHands, 0);
  CHECK(s_play->m_paused && s_play->who() == PlayingState::WhoLeft);
  s_play->m_paused = false;

  // Remembered for the song, but not that it was only listened to
  ClickOn(w[PlayingState::WhoLeft]);
  const auto left = TrackStore::Load(*s_play->m_state.midi, false);
  ClickOn(h[PlayingState::HowAuto]);
  const auto after = TrackStore::Load(*s_play->m_state.midi, false);
  bool same = left.size() == after.size(), plays = false;
  for (size_t i = 0; same && i < left.size(); ++i) {
    same = left[i].mode == after[i].mode;
    plays = plays || TrackStore::IsPlayedByUser(after[i].mode);
  }
  CHECK(same && plays);

  // Silently stays so, with Retry and the colors
  OpenModes(Clementi, Track::ModeYouPlaySilently, Track::ModePlayedAutomatically);
  for (auto &p : s_play->m_state.track_properties) {
    p.is_retry_on = true;
    p.color = Track::TangoPlum;
  }
  ClickOn(s_play->m_who_buttons[PlayingState::WhoRight]);
  CHECK(ModeOf(HandRight) == Track::ModeYouPlaySilently && ModeOf(HandLeft) == Track::ModePlayedAutomatically);
  for (const auto &p : s_play->m_state.track_properties)
    CHECK(p.is_retry_on && p.color == Track::TangoPlum);

  // Learn waits, and stops waiting when it's left
  s_play->setPlayed(PlayingState::HowLearn, PlayingState::WhoBoth);
  CHECK(ModeOf(HandLeft) == Track::ModeLearningSilently && ModeOf(HandRight) == Track::ModeLearningSilently);
  CHECK(s_play->m_any_learning_track && s_play->how() == PlayingState::HowLearn && s_play->who() == PlayingState::WhoBoth);
  for (int i = 0; i < 2000 && s_play->areAllRequiredKeysPressed(); ++i)
    Step();
  REQUIRE(!s_play->areAllRequiredKeysPressed());
  const microseconds_t waiting = s_play->m_state.midi->GetSongPositionInMicroseconds();
  for (int i = 0; i < 20; ++i)
    Step();
  CHECK(s_play->m_state.midi->GetSongPositionInMicroseconds() == waiting);
  Screenshot("modes-learn");
  ClickOn(s_play->m_how_buttons[PlayingState::HowAuto]);
  for (int i = 0; i < 20; ++i)
    Step();
  CHECK(s_play->areAllRequiredKeysPressed() && s_play->m_state.midi->GetSongPositionInMicroseconds() > waiting);

  // Again from the start, as it was chosen
  OpenModes(Clementi, Track::ModePlayedAutomatically, Track::ModeYouPlay);
  const auto space = [](int mod) {
    SDL_KeyboardEvent e;
    memset(&e, 0, sizeof(e));
    e.keysym.sym = SDLK_SPACE;
    e.keysym.scancode = SDL_SCANCODE_SPACE;
    e.keysym.mod = static_cast<Uint16>(mod);
    s_area->on_key_press(e);
    Step();
  };
  const auto now = [] { return s_play->m_state.midi->GetSongPositionInMicroseconds(); };
  const microseconds_t start = now();
  const int playable = Playable();
  while (now() < 8000000)
    Step();
  s_play->m_state.stats.score = 300;
  s_play->m_note_offset = 12;
  s_play->m_paused = true;
  space(KMOD_LSHIFT);
  CHECK(!s_play->m_paused && llabs(now() - start) < 200000 && Playable() == playable && s_play->m_notes_history.empty());
  CHECK(s_play->m_state.stats.score == 0 && s_play->m_note_offset == 12 && s_play->who() == PlayingState::WhoRight);
  CHECK(!s_play->m_attempt_saved && PlayingState::s_active == s_play);
  for (int i = 0; i < 5; ++i)
    Step();
  CHECK(now() > start);
  space(0);
  CHECK(s_play->m_paused);
  space(0);

  // Only the section, if there is one. Its attempt goes on.
  s_play->selectSection(4, 5);
  while (now() < s_play->sectionStart() + 500000)
    Step();
  s_play->m_state.stats.score = 300;
  space(KMOD_RSHIFT);
  CHECK(now() < s_play->sectionStart() && now() > s_play->sectionStart() - 3000000);
  CHECK(s_play->m_state.section.active && s_play->m_state.stats.score == 300 && !s_play->m_paused);
  s_play->m_section_done = s_play->m_paused = true;
  space(KMOD_LSHIFT);
  CHECK(!s_play->m_paused && !s_play->m_section_done);
  s_play->clearSection();

  // While it waits for a key
  s_play->setPlayed(PlayingState::HowLearn, PlayingState::WhoBoth);
  for (int i = 0; i < 3000 && s_play->areAllRequiredKeysPressed(); ++i)
    Step();
  REQUIRE(!s_play->areAllRequiredKeysPressed());
  space(KMOD_LSHIFT);
  CHECK(s_play->areAllRequiredKeysPressed() && llabs(now() - start) < 200000);
  for (int i = 0; i < 10; ++i)
    Step();
  CHECK(now() > start);

  // Every song of the game: never a crash, drums and others untouched
  for (const char *song : { "Learning/4_-_Hard/Moonlight_Sonata.mid", "Classical/Gymnopedie_No_1-Satie.mid",
                            "Classical/Rondino-Rameau.mid", "Drills/Hanon/Exercise_1.mid" }) {
    OpenModes(song, Track::ModePlayedAutomatically, Track::ModePlayedAutomatically);
    const vector<Track::Properties> start = s_play->m_state.track_properties;
    const vector<size_t> own = s_play->ownTracks();
    for (int i = 0; i < 4; ++i) {
      Press(KeyMode, 0);
      Press(KeyHands, 0);
    }
    for (size_t i = 0; i < start.size(); ++i)
      if (!count(own.begin(), own.end(), i))
        CHECK(s_play->m_state.track_properties[i].mode == start[i].mode);
    for (int i = 0; i < 100; ++i)
      Step();
  }
}

static void Key(int note, bool down) {
  s_play->HandleNote(MidiEvent::Build(MidiEventSimple(down ? 0x90 : 0x80, note, down ? 80 : 0)));
}

// In Learn, the next note can be played early: the song doesn't stop for it,
// also not while its key is held. But not while the song waits for another.
static void TestLearnAhead() {
  OpenModes(Clementi, Track::ModeLearning, Track::ModeLearning);
  s_play->clearSection();
  for (int i = 0; i < 3000 && s_play->areAllRequiredKeysPressed(); ++i)
    Step();
  REQUIRE(!s_play->areAllRequiredKeysPressed());
  const set<int> due = s_play->m_required_notes;
  const microseconds_t now = s_play->m_state.midi->GetSongPositionInMicroseconds();

  // The next note to learn after those, of another pitch, too early for its window
  const TranslatedNote *next = nullptr;
  for (const auto &n : s_play->m_notes)
    if (n.state == UserPlayable && n.start > now + KeyboardDisplay::NoteWindowLength / 2) {
      next = &n;
      break;
    }
  REQUIRE(next && !due.count(next->note_id));
  const TranslatedNote ahead = *next;

  // Played ahead while the song waits, it's wrong
  const int stray = s_play->m_state.stats.stray_notes;
  Key(ahead.note_id, true);
  Key(ahead.note_id, false);
  CHECK(s_play->m_state.stats.stray_notes == stray + 1);
  CHECK(s_play->m_notes.find(ahead)->state == UserPlayable);

  // Right after what's due, it's hit, and held through its time
  Play(vector<int>(due.begin(), due.end()));
  CHECK(s_play->areAllRequiredKeysPressed());
  Key(ahead.note_id, true);
  CHECK(s_play->m_state.stats.stray_notes == stray + 1);
  CHECK(s_play->m_notes.find(ahead)->state == UserHit);
  for (int i = 0; i < 3000 && s_play->m_state.midi->GetSongPositionInMicroseconds() <= ahead.start; ++i)
    Step();
  CHECK(s_play->m_state.midi->GetSongPositionInMicroseconds() > ahead.start);
  CHECK(!s_play->m_required_notes.count(ahead.note_id));
  Key(ahead.note_id, false);

  // Skipping a note to learn isn't allowed
  const microseconds_t later = s_play->m_state.midi->GetSongPositionInMicroseconds();
  vector<const TranslatedNote *> coming;
  for (const auto &n : s_play->m_notes)
    if (n.state == UserPlayable && n.start > later + KeyboardDisplay::NoteWindowLength / 2)
      coming.push_back(&n);
  REQUIRE(coming.size() > 4);
  const TranslatedNote *skipped_to = nullptr;
  for (const TranslatedNote *n : coming)
    if (n->start > coming[0]->start && n->note_id != coming[0]->note_id) {
      skipped_to = n;
      break;
    }
  REQUIRE(skipped_to);
  const TranslatedNote skip = *skipped_to;
  Key(skip.note_id, true);
  Key(skip.note_id, false);
  CHECK(s_play->m_notes.find(skip)->state == UserPlayable);
}

int main(int argc, char **argv) {
  StartGame(argc, argv);
  TestRewards();
  TestSaves();
  TestFireworks();
  TestHitEffects();
  TestPlaying();
  TestModes();
  TestPianoKeys();
  TestLearnAhead();
  Finish();
}
