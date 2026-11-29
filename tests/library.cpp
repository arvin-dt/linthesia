// Going through the library, and playing from it with the last settings

#include "harness.h"

typedef vector<Track::Properties> Tracks;

static bool Same(const Tracks &a, const Tracks &b) {
  bool same = (a.size() == b.size());
  for (size_t i = 0; same && i < a.size(); ++i)
    same = a[i].mode == b[i].mode && a[i].color == b[i].color && a[i].is_retry_on == b[i].is_retry_on;
  return same;
}

static Tracks Choose(const Midi &midi, Track::Mode left, Track::Mode right) {
  Tracks tracks = TrackStore::Load(midi, false);
  for (size_t i = 0; i < tracks.size(); ++i) {
    if (!midi.Tracks()[i].hasNotes())
      continue;
    if (midi.Tracks()[i].Hand() == HandLeft)
      tracks[i].mode = left;
    if (midi.Tracks()[i].Hand() == HandRight) {
      tracks[i].mode = right;
      tracks[i].is_retry_on = true;
    }
  }
  TrackStore::Save(midi, tracks);
  return tracks;
}

static void ClickTile(const string &name, int x) {
  for (auto &t : Is<SongLibState>()->m_song_tiles) {
    if (t.IsVisible() && t.GetPath().find(name) != string::npos) {
      Click(t.GetX() + x, t.GetY() + 40);
      return;
    }
  }
  REQUIRE(!"the song is in the library");
}

static void OpenSong(const string &name) { ClickTile(name, 150); }
static void PlaySong(const string &name) {
  ClickTile(name, 480);
  REQUIRE(Is<PlayingState>());
}

static void OpenClassics() {
  REQUIRE(Is<SongLibState>());
  Is<SongLibState>()->OpenFolder(Song("Keyboard_Classics"));
  Frame();
}

static Section &Current() {
  REQUIRE(Is<PlayingState>());
  return Is<PlayingState>()->m_state.section;
}

static void ClickBack() {
  // Its buttons only show while the mouse moves
  REQUIRE(Is<PlayingState>());
  MoveMouse(400, 300);
  MoveMouse(410, 300);
  REQUIRE(Is<PlayingState>());
  Click(Is<PlayingState>()->m_back_button);
}

static Tracks TestTrackStore(const Midi &a, const Midi &b) {
  RemoveSetting("tracks.ini");

  // At first, there's something to learn if that's possible
  CHECK(TrackStore::NeedsInput(TrackStore::Load(a, true)));
  CHECK(!TrackStore::NeedsInput(TrackStore::Load(a, false)));

  const Tracks chosen = Choose(a, Track::ModePlayedAutomatically, Track::ModeYouPlay);
  CHECK(Same(TrackStore::Load(a, true), chosen));

  // Other songs get the same for each hand
  const Tracks other = TrackStore::Load(b, true);
  for (size_t i = 0; i < other.size(); ++i) {
    if (!b.Tracks()[i].hasNotes())
      continue;
    if (b.Tracks()[i].Hand() == HandRight)
      CHECK(other[i].mode == Track::ModeYouPlay && other[i].is_retry_on);
    if (b.Tracks()[i].Hand() == HandLeft)
      CHECK(other[i].mode == Track::ModePlayedAutomatically);
  }

  // Only listening doesn't change that
  Choose(b, Track::ModePlayedAutomatically, Track::ModePlayedAutomatically);
  CHECK(Same(TrackStore::Load(a, true), chosen));
  CHECK(ReadSetting("tracks.ini").find("right=1;1") != string::npos);
  return chosen;
}

static void TestPlay(const Tracks &chosen) {
  OpenClassics();
  LeaveMouse();
  Screenshot("library");

  PlaySong("Clementi");
  CHECK(Same(Is<PlayingState>()->m_state.track_properties, chosen));
  CHECK(Is<PlayingState>()->m_state.from_library);
  CHECK(Is<PlayingState>()->m_state.keyboard.GetWhiteKeyCount() == 52);

  Is<PlayingState>()->selectSection(1, 2);
  Press(KeyEscape);
  CHECK(Is<PlayingState>());
  Press(KeyEscape);
  REQUIRE(Is<SongLibState>());
  CHECK(!Is<SongLibState>()->IsHome());

  Start(new StatsState(Is<SongLibState>()->m_state));
  CHECK(Is<StatsState>());
  Press(KeyEscape);
  CHECK(Is<SongLibState>());
}

// The tile itself goes through the devices and the tracks
static void TestScreens(const Tracks &chosen) {
  OpenClassics();
  OpenSong("Clementi");
  REQUIRE(Is<TitleState>());
  CHECK(!Is<TitleState>()->m_state.from_library);
  Press(KeyEnter);
  REQUIRE(Is<TrackSelectionState>());
  CHECK(Same(Is<TrackSelectionState>()->BuildTrackProperties(), chosen));
  Press(KeyEnter);
  CHECK(Is<PlayingState>());
  Press(KeyEscape);
  CHECK(Is<TrackSelectionState>());
  Press(KeyHome);
}

static void TestNoInput(const Midi &a) {
  Choose(a, Track::ModeLearning, Track::ModeLearning);
  OpenClassics();
  ClickTile("Clementi", 480);
  REQUIRE(Is<SongLibState>());
  CHECK(Is<SongLibState>()->m_message.find("No input") == 0);
  Screenshot("library-no-input");

  // Devices that are missing aren't forgotten
  UserSetting::Set(INPUT_DEVICE_KEY, "My Piano");
  UserSetting::Set(OUTPUT_DEVICE_KEY, "My Synth");
  OpenSong("Clementi");
  CHECK(Is<TitleState>());
  for (int i = 0; i < 20; ++i)
    Frame();
  CHECK(UserSetting::Get(INPUT_DEVICE_KEY, "") == "My Piano");
  CHECK(UserSetting::Get(OUTPUT_DEVICE_KEY, "") == "My Synth");
  Press(KeyHome);
}

// Leaving a song with and without its section
static void TestBack(const Midi &a) {
  RemoveSetting("sections.ini");
  Choose(a, Track::ModePlayedAutomatically, Track::ModeYouPlay);
  OpenClassics();

  PlaySong("Clementi");
  Is<PlayingState>()->selectSection(2, 4);
  MoveMouse(300, 250);
  Screenshot("back");
  ClickBack();
  CHECK(Is<SongLibState>());
  PlaySong("Clementi");
  CHECK(Current().active && Current().first == 2 && Current().last == 4);

  Press(KeyEscape);
  CHECK(!Current().active);
  ClickBack();
  PlaySong("Clementi");
  CHECK(!Current().active);

  Is<PlayingState>()->selectSection(1, 1);
  Press(KeyHome);
  OpenClassics();
  PlaySong("Clementi");
  CHECK(Current().active);

  // Not in another song
  ClickBack();
  PlaySong("Aria");
  CHECK(!Current().active);
  ClickBack();

  // Remembered, Escape leaves at once
  PlaySong("Clementi");
  Is<PlayingState>()->selectSection(3, 3);
  Is<PlayingState>()->setRemember(true);
  Press(KeyEscape);
  CHECK(Is<SongLibState>());
  PlaySong("Clementi");
  CHECK(Current().active && Current().remember);
  Press(KeySectionClear);
  CHECK(!Current().active);
  Press(KeyEscape);
  CHECK(Is<SongLibState>());
  PlaySong("Clementi");
  CHECK(Current().active && Current().first == 3);

  // But it first ends a drag
  MoveMouse(300, 300);
  PlayingState *play = Is<PlayingState>();
  MoveMouse(400, play->CalcKeyboardHeight() + 30);
  MouseDown();
  CHECK(play->m_section_dragging);
  Press(KeyEscape);
  CHECK(Is<PlayingState>() && !play->m_section_dragging && Current().active);
  MouseUp();
  play->setRemember(false);

  // By the tracks
  Press(KeyHome);
  OpenClassics();
  OpenSong("Clementi");
  Press(KeyEnter);
  Press(KeyEnter);
  REQUIRE(Is<PlayingState>());
  Is<PlayingState>()->selectSection(1, 2);
  ClickBack();
  REQUIRE(Is<TrackSelectionState>());
  CHECK(Is<TrackSelectionState>()->m_state.section.active);
  Press(KeyHome);
}

static void TestDamaged(const Midi &a, const Tracks &chosen) {
  WriteSetting("tracks.ini", "garbage");
  CHECK(!TrackStore::Load(a, false).empty());
  TrackStore::Save(a, chosen);
  CHECK(ReadSetting("tracks.ini") == "garbage");
}

int main(int argc, char **argv) {
  StartGame(argc, argv);
  const Midi a = Midi::ReadFromFile(Song(Clementi));
  const Midi b = Midi::ReadFromFile(Song(Sonatina));

  const Tracks chosen = TestTrackStore(a, b);
  Start(new SongLibState(NewState()));
  TestPlay(chosen);
  TestScreens(chosen);
  TestNoInput(a);
  TestBack(a);
  TestDamaged(a, chosen);
  Finish();
}
