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

  for (int level = 0; level < 20; ++level)
    CHECK(!Streak::Praise(level).empty());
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

  // A wrong key, and the sparks when it comes back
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
  s_play->m_should_retry = true;
  s_play->m_state.song_title = "A very long name of a song that can't possibly fit into the top of a small screen";
  Screenshot("streak-wide");

  SharedState after = s_play->m_state;
  after.stats.attempt = s_play->m_recorder.Get();
  Start(new StatsState(after));
  Screenshot("streak-stats");
  Start(new TrackSelectionState(after));
  LeaveMouse();
  Screenshot("streak-tracks");
}

int main(int argc, char **argv) {
  StartGame(argc, argv);
  TestRewards();
  TestFireworks();
  TestPlaying();
  Finish();
}
