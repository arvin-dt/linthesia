// Going through the library, and playing from it with the last settings

#include "harness.h"
#include "Appearance.h"
#include "MyMusic.h"
#include "Playability.h"
#include "ProgressState.h"
#include "SongPaths.h"
#include "FileSelector.h"
#include "LibrarySearch.h"
#include "Playlists.h"

#include <dirent.h>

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

static vector<Playability::Key> Keys(const vector<int> &notes, double step) {
  vector<Playability::Key> keys;
  for (size_t i = 0; i < notes.size(); ++i)
    keys.push_back({ i * step, notes[i] });
  return keys;
}

// The same notes, with others at once
static Playability::Grade With(const vector<int> &chord, double step = 0.5) {
  vector<Playability::Key> right, left = Keys(vector<int>(20, 48), step);
  for (int i = 0; i < 20; ++i)
    for (int n : chord)
      right.push_back({ i * step, n });
  return Playability::Find({ right, left });
}

static bool Says(const Playability::Grade &g, const string &reason) {
  return find(g.reasons.begin(), g.reasons.end(), reason) != g.reasons.end();
}

static void TestPlayability() {
  using Playability::Grade;
  CHECK(Playability::Find(vector<vector<Playability::Key> >(2)).level == Grade::None);
  CHECK(Playability::Text(Grade()).empty());
  const Grade one = Playability::Find({ Keys({ 60 }, 1), {} });
  CHECK(one.level == Grade::FirstSteps && one.chords == 1 && Playability::Text(one) == "First steps");

  // A ninth can be reached, a tenth is told. Five keys are fine, and six aren't.
  CHECK(!Says(With({ 60, 74 }), "wide chords") && With({ 60, 74 }).wide == 0);
  CHECK(Says(With({ 60, 76 }), "wide chords") && With({ 60, 76 }).wide == 20 && With({ 60, 76 }).Awkward());
  CHECK(!Says(With({ 60, 62, 64, 65, 67 }), "too many keys"));
  CHECK(Says(With({ 60, 62, 64, 65, 67, 69 }), "too many keys"));
  CHECK(With({ 60, 76 }).score > With({ 60, 72 }).score);

  // Far, if there's little time for it. Rolled chords aren't one chord.
  vector<int> jumps;
  for (int i = 0; i < 30; ++i)
    jumps.push_back(i % 2 ? 60 : 80);
  CHECK(Says(Playability::Find({ Keys(jumps, 0.2), {} }), "leaps"));
  CHECK(!Says(Playability::Find({ Keys(jumps, 0.6), {} }), "leaps"));
  CHECK(Says(Playability::Find({ Keys(jumps, 0.1), {} }), "fast"));
  CHECK(Playability::Find({ Keys({ 48, 60, 76 }, 0.1), {} }).wide == 0);

  // The hands, as they move
  const vector<bool> left = Playability::LeftHand(Keys({ 40, 72, 43, 76, 45, 74 }, 0.3));
  CHECK(left == vector<bool>({ true, false, true, false, true, false }));
  CHECK(Playability::LeftHand({}).empty());

  // As people sorted them: never far off, and only rarely by more than one
  const char *Folders[] = { "0_-_First_Steps", "1_-_Very_Easy", "2_-_Easy", "3_-_Medium", "4_-_Hard", "5_-_Harder" };
  int songs = 0, near = 0, exact = 0;
  double last = -1;
  for (int f = 0; f < 6; ++f) {
    const string folder = string(MUSICDIR) + "/Learning/" + Folders[f];
    double sum = 0;
    int count = 0;
    if (DIR *dir = opendir(folder.c_str())) {
      while (struct dirent *ent = readdir(dir))
        if (MyMusic::IsMidiName(ent->d_name)) {
          const Grade g = Playability::OfFile(folder + "/" + ent->d_name);
          const int off = abs(g.level - (Grade::FirstSteps + f));
          ++songs;
          near += off <= 1;
          exact += off == 0;
          sum += g.score;
          ++count;
        }
      closedir(dir);
    }
    REQUIRE(count > 0);
    CHECK(sum / count > last + 0.3);
    last = sum / count;
  }
  CHECK(songs > 100 && near >= songs * 95 / 100 && exact >= songs / 2);

  // A track that changes to the piano is one. Files that can't be read have none.
  CHECK(Playability::OfFile(Song(TEST_MUSIC "Band.mid")).chords > 300);
  CHECK(Playability::OfFile("/not/there.mid").level == Grade::None);

  // Read again if it changes
  const string path = TestDir() + "/graded.mid";
  ofstream(path) << "text";
  CHECK(Playability::OfFile(path).level == Grade::None);
  ifstream in(Song("Classical/Fur_Elise-Beethoven.mid"));
  ofstream(path) << in.rdbuf();
  CHECK(Playability::OfFile(path).level >= Grade::Medium);
}

// Each song shows it, once it's read
static void TestGrades() {
  REQUIRE(Is<SongLibState>());
  Is<SongLibState>()->OpenFolder(Song("Classical"));
  for (int i = 0; i < 30; ++i)
    Frame();
  int shown = 0;
  for (const auto &t : Is<SongLibState>()->m_song_tiles)
    if (t.IsVisible() && !t.IsDir()) {
      ++shown;
      CHECK(t.m_grade == Playability::Text(Playability::OfFile(t.GetPath())) && !t.m_grade.empty());
    }
  CHECK(shown > 2);
  LeaveMouse();
  Screenshot("grades");
}

static void ClickTile(const string &name, int x) {
  // On its page, however many songs come before it
  SongLibState *library = Is<SongLibState>();
  for (size_t i = 0; i < library->m_song_tiles.size(); ++i)
    if (library->m_song_tiles[i].GetPath().find(name) != string::npos && !library->m_song_tiles[i].IsVisible()) {
      library->m_current_page = static_cast<int>(i) / library->m_tiles_per_page;
      library->UpdateSongTilesPage();
      break;
    }
  for (auto &t : library->m_song_tiles) {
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

static void OpenClassical() {
  REQUIRE(Is<SongLibState>());
  Is<SongLibState>()->OpenFolder(Song("Classical"));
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
  Tracks with = TrackStore::Load(a, true), without = TrackStore::Load(a, false);
  CHECK(TrackStore::MakeAutomatic(with) && !TrackStore::MakeAutomatic(with) && !TrackStore::MakeAutomatic(without));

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
  OpenClassical();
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
  OpenClassical();
  OpenSong("Clementi");
  REQUIRE(Is<TrackSelectionState>());
  CHECK(!Is<TrackSelectionState>()->m_state.from_library);
  CHECK(Same(Is<TrackSelectionState>()->BuildTrackProperties(), chosen));
  Press(KeyEnter);
  CHECK(Is<PlayingState>());
  Press(KeyEscape);
  CHECK(Is<TrackSelectionState>());
  Press(KeyHome);
}

// Set beside the volume, before playing
static void TestSpeed() {
  OpenClassical();
  OpenSong("Clementi");
  REQUIRE(Is<TrackSelectionState>());
  Click(Is<TrackSelectionState>()->m_faster);
  Click(Is<TrackSelectionState>()->m_faster);
  Click(Is<TrackSelectionState>()->m_slower);
  CHECK(Is<TrackSelectionState>()->m_state.song_speed == 110);
  Screenshot("tracks-speed");
  const Appearance::Theme theme = Appearance::GetTheme();
  Appearance::SetTheme(Appearance::Light);
  Screenshot("tracks-light");
  Appearance::SetTheme(theme);
  Press(KeyEnter);
  REQUIRE(Is<PlayingState>());
  CHECK(Is<PlayingState>()->m_state.song_speed == 110);
  Press(KeyEscape);
  REQUIRE(Is<TrackSelectionState>());
  CHECK(Is<TrackSelectionState>()->m_state.song_speed == 110);
  Click(Is<TrackSelectionState>()->m_speed_box);
  CHECK(Is<TrackSelectionState>()->m_state.song_speed == 100);
  LeaveMouse();
  Press(KeyHome);
}

// A color chosen is kept, also when leaving by Back, and the hands' are those of the next songs
static void TestColors() {
  const auto hand_tile = [](TrackSelectionState *tracks, TrackHand hand) -> TrackTile * {
    for (TrackTile &t : tracks->m_track_tiles)
      if (tracks->m_state.midi->Tracks()[t.GetTrackId()].Hand() == hand)
        return &t;
    return nullptr;
  };

  OpenClassical();
  OpenSong("Clementi");
  TrackSelectionState *tracks = Is<TrackSelectionState>();
  REQUIRE(tracks);
  TrackTile *left = hand_tile(tracks, HandLeft);
  REQUIRE(left);
  left->SetColor(Track::Brown);
  Press(KeyEscape);
  REQUIRE(Is<SongLibState>());

  OpenSong("Clementi");
  tracks = Is<TrackSelectionState>();
  REQUIRE(tracks && hand_tile(tracks, HandLeft));
  CHECK(hand_tile(tracks, HandLeft)->GetColor() == Track::Brown);
  Press(KeyEscape);

  // A song that was never opened (on the second page, in a small window)
  REQUIRE(Is<SongLibState>());
  state_manager->m_inside_update = true;
  Is<SongLibState>()->OpenSongScreen(Song("Keyboard_Classics/Russian_Folksong-Beethoven.mid"));
  state_manager->m_inside_update = false;
  Frame();
  tracks = Is<TrackSelectionState>();
  REQUIRE(tracks);
  TrackTile *other = hand_tile(tracks, HandLeft);
  REQUIRE(other);
  CHECK(other->GetColor() == Track::Brown);
  // And no other track has it
  for (const TrackTile &t : tracks->m_track_tiles)
    if (&t != other && TrackStore::IsShown(t.GetMode()))
      CHECK(t.GetColor() != Track::Brown);
  Press(KeyHome);
}

// The house at the bottom left, and the logo, lead to the top
static void TestHome() {
  OpenClassical();
  CHECK(!Is<SongLibState>()->IsHome());
  Click(Is<SongLibState>()->m_home_button.m_button);
  CHECK(Is<SongLibState>()->IsHome());

  OpenClassical();
  Click(Header::LogoX + Header::LogoWidth / 2, Header::ButtonY + Header::ButtonHeight / 2);
  CHECK(Is<SongLibState>()->IsHome());
  LeaveMouse();
}

// The arrows choose a song or folder, and Enter opens it. Without one chosen, Left and Right turn the page.
static void TestKeys() {
  OpenClassical();
  SongLibState *library = Is<SongLibState>();
  REQUIRE(library->m_focus < 0);
  const bool pages = library->m_page_count > 1;
  if (pages) {
    Press(KeyRight);
    CHECK(library->m_current_page == 1 && library->m_focus < 0);
    Press(KeyLeft);
    CHECK(library->m_current_page == 0);
    // So do Page Down and Up, which don't leave the folder
    Press(KeyForward);
    CHECK(library->m_current_page == 1);
    Press(KeyBackward);
    CHECK(library->m_current_page == 0 && library->m_current_path == Song("Classical"));
    // Once one is chosen, to the same place on the other page
    Press(KeyDown);
    Press(KeyRight);
    Press(KeyForward);
    CHECK(library->m_current_page == 1 && library->m_focus == min(1 + library->m_tiles_per_page,
                                                                   static_cast<int>(library->m_song_tiles.size()) - 1));
    Press(KeyBackward);
    CHECK(library->m_current_page == 0 && library->m_focus == 1);
    library->m_focus = -1;
  }

  Press(KeyDown);
  CHECK(library->m_focus == 0);
  Press(KeyRight);
  CHECK(library->m_focus == 1);
  Press(KeyDown);
  CHECK(library->m_focus == 1 + library->m_columns);
  Press(KeyUp);
  Press(KeyLeft);
  CHECK(library->m_focus == 0 && library->m_current_page == 0);
  // Past the page, it turns. At the last one, it stays.
  for (size_t i = 0; i < library->m_song_tiles.size() && library->m_current_page == 0; ++i)
    Press(KeyDown);
  CHECK(library->m_current_page == (pages ? 1 : 0) && library->m_song_tiles[library->m_focus].IsVisible());
  CHECK(pages || library->m_focus >= static_cast<int>(library->m_song_tiles.size()) - library->m_columns);
  LeaveMouse();
  Screenshot("library-keys");
  Press(KeyEnter);
  REQUIRE(Is<TrackSelectionState>());
  Press(KeyHome);

  // A folder, and back to it
  library = Is<SongLibState>();
  REQUIRE(library && library->IsHome());
  int classics = -1;
  for (size_t i = 0; i < library->m_song_tiles.size(); ++i)
    if (library->m_song_tiles[i].GetPath() == Song("Classical"))
      classics = static_cast<int>(i);
  REQUIRE(classics >= 0);
  Press(KeyDown);
  while (library->m_focus < classics)
    Press(KeyRight);
  CHECK(library->m_focus == classics);
  Press(KeyEnter);
  CHECK(library->m_current_path == Song("Classical") && library->m_focus == 0);
  Press(KeyEscape);
  CHECK(library->IsHome() && library->m_focus == classics);

  // ? shows the keys
  Press(KeyBindings);
  REQUIRE(Is<HelpState>());
  CHECK(Is<HelpState>()->m_topic > 0 && Is<HelpState>()->m_topic == HelpState(NewState(), "Keys").m_topic);
  Press(KeyHome);
  REQUIRE(Is<SongLibState>());
}

// Songs in a folder and those in it, as the test sees them
static int CountMidi(const string &dir) {
  int count = 0;
  if (DIR *d = opendir(dir.c_str())) {
    while (struct dirent *ent = readdir(d)) {
      const string name = ent->d_name;
      if (name[0] == '.')
        continue;
      if (MyMusic::IsDirectory(dir + "/" + name))
        count += CountMidi(dir + "/" + name);
      else if (MyMusic::IsMidiName(name))
        ++count;
    }
    closedir(d);
  }
  return count;
}

// Folders tell how many songs there are in them, below their names
static void TestCounts() {
  Press(KeyHome);
  SongLibState *library = Is<SongLibState>();
  REQUIRE(library && library->IsHome());
  // Only those that are seen are counted
  for (size_t i = 0; i < library->m_song_tiles.size(); ++i)
    if (library->m_song_tiles[i].GetPath() == Song("Classical")) {
      library->m_current_page = static_cast<int>(i) / library->m_tiles_per_page;
      library->UpdateSongTilesPage();
    }
  for (size_t i = 0; i < library->m_song_tiles.size(); ++i)
    Frame();

  bool classics = false;
  for (const SongTile &t : library->m_song_tiles) {
    CHECK(!t.NeedsCount());
    if (t.GetPath() == Song("Classical")) {
      classics = true;
      CHECK(CountMidi(Song("Classical")) > 1);
      CHECK(t.m_grade == LibrarySearch::CountText(CountMidi(Song("Classical"))));
    }
    // Others have no count
    if (t.GetAction() != SongTile::OpensFile)
      CHECK(t.m_grade.empty() || t.GetAction() == SongTile::Search || t.GetAction() == SongTile::Playlists);
  }
  CHECK(classics);
  library->m_current_page = 0;
  library->UpdateSongTilesPage();
  CHECK(LibrarySearch::CountText(0) == "No songs" && LibrarySearch::CountText(1) == "1 song" &&
        LibrarySearch::CountText(2) == "2 songs");
  Screenshot("library-counts");
}

static void Type(const string &text) {
  SDL_Event e;
  memset(&e, 0, sizeof(e));
  e.type = SDL_TEXTINPUT;
  strncpy(e.text.text, text.c_str(), sizeof(e.text.text) - 1);
  CHECK(TextInput::HandleEvent(e));
  Frame();
}

static void Backspace(int times) {
  for (int i = 0; i < times; ++i) {
    SDL_Event e;
    memset(&e, 0, sizeof(e));
    e.type = SDL_KEYDOWN;
    e.key.keysym.sym = SDLK_BACKSPACE;
    CHECK(TextInput::HandleEvent(e));
  }
  Frame();
}

// Words typed find songs of every folder. A song opened from it leads back to it.
static void TestSearch() {
  Press(KeyHome);
  SongLibState *library = Is<SongLibState>();
  REQUIRE(library && library->IsHome());
  // With a song, a narrow window leaves it for the song
  CHECK(library->m_search_shown || (library->m_state.midi && library->m_song_button.x == Layout::BottomLeft(3, 0).x));
  if (library->m_search_shown)
    Click(library->m_search_button);
  else
    library->OpenTile(1, false);
  REQUIRE(library->m_searching && TextInput::IsActive());
  CHECK(library->m_song_tiles.empty());

  // Of the name and the folder, in any order and either case
  Type("CLASSICAL clementi");
  REQUIRE(!library->m_song_tiles.empty());
  bool found = false;
  for (const SongTile &t : library->m_song_tiles) {
    CHECK(t.GetPath().find("Clementi") != string::npos);
    CHECK(t.m_where == "Classical");
    found = found || t.GetPath() == Song(Clementi);
  }
  CHECK(found);
  LeaveMouse();
  Frame();
  Screenshot("search");

  Type(" nothing-is-called-this");
  CHECK(library->m_song_tiles.empty());
  Backspace(23);
  CHECK(library->m_query == "CLASSICAL clementi" && !library->m_song_tiles.empty());

  // Up and Down choose among them, and the letters don't turn pages
  Press(KeyDown);
  CHECK(library->m_focus == 0);
  if (library->m_song_tiles.size() > 1) {
    Press(KeyDown);
    CHECK(library->m_focus == 1);
    Press(KeyUp);
  }
  Press(KeyEnter);
  REQUIRE(Is<TrackSelectionState>());
  Click(Is<TrackSelectionState>()->m_back_button);

  library = Is<SongLibState>();
  REQUIRE(library);
  CHECK(library->m_searching && library->m_query == "CLASSICAL clementi" && !library->m_song_tiles.empty());
  CHECK(TextInput::IsActive());

  // Escape leaves it, onto Search
  Press(KeyEscape);
  CHECK(!library->m_searching && !TextInput::IsActive() && library->IsHome());
  CHECK(library->m_focus >= 0 && library->m_song_tiles[library->m_focus].GetAction() == SongTile::Search);
  library->m_focus = -1;

  // So does Ctrl+F, and Escape leaves it again
  Press(KeySearch);
  CHECK(library->m_searching && TextInput::IsActive());
  Press(KeyEscape);
  CHECK(!library->m_searching && library->IsHome());
  library->m_focus = -1;

  // The tile opens it too, and Back leaves it
  for (size_t i = 0; i < library->m_song_tiles.size(); ++i)
    if (library->m_song_tiles[i].GetAction() == SongTile::Search)
      Click(library->m_song_tiles[i].GetX() + 150, library->m_song_tiles[i].GetY() + 40);
  CHECK(library->m_searching);
  Click(library->m_path_up_button);
  CHECK(!library->m_searching && library->IsHome() && !TextInput::IsActive());
  LeaveMouse();

  // A level finds the songs of every folder that are that hard, with or without words
  Press(KeySearch);
  REQUIRE(library->m_searching && library->m_level_buttons.size() == Playability::Grade::Expert + 1u);
  Click(library->m_level_buttons[Playability::Grade::Easy]);
  CHECK(library->m_level == Playability::Grade::Easy);
  for (int i = 0; i < 2000 && library->m_graded < library->m_all_songs.size(); ++i)
    Frame();
  REQUIRE(library->m_graded == library->m_all_songs.size());
  REQUIRE(!library->m_song_tiles.empty());
  for (const SongTile &t : library->m_song_tiles)
    CHECK(Playability::OfFile(t.GetPath()).level == Playability::Grade::Easy);
  const size_t easy = library->m_song_tiles.size();
  // Below the buttons
  CHECK(library->m_song_tiles[0].GetY() > library->m_level_buttons[0].y + library->m_level_buttons[0].h);
  LeaveMouse();
  Frame();
  Screenshot("search-level");

  Type("CLASSICAL");
  CHECK(library->m_song_tiles.size() <= easy);
  for (const SongTile &t : library->m_song_tiles)
    CHECK(t.m_where.find("Classical") != string::npos);
  Backspace(9);
  CHECK(library->m_song_tiles.size() == easy);

  // The same one again, or All, is every song: none without words
  Click(library->m_level_buttons[Playability::Grade::Easy]);
  CHECK(library->m_level == -1 && library->m_song_tiles.empty());
  Click(library->m_level_buttons[Playability::Grade::Hard]);
  CHECK(library->m_level == Playability::Grade::Hard);
  Click(library->m_level_buttons[0]);
  CHECK(library->m_level == -1);

  // A length leaves out shorter songs, such as drills, with a level or without
  CHECK(library->m_length == 0 && library->LengthText() == "Any length");
  Click(library->m_length_button);
  CHECK(library->m_length == 1 && library->LengthText() == "Over 40 s");
  for (int i = 0; i < 2000 && library->m_graded < library->m_all_songs.size(); ++i)
    Frame();
  REQUIRE(!library->m_song_tiles.empty());
  for (const SongTile &t : library->m_song_tiles) {
    CHECK(Playability::OfFile(t.GetPath()).seconds >= 40);
    CHECK(t.GetPath().find("/Drills/") == string::npos);
  }
  const size_t long_ones = library->m_song_tiles.size();
  Click(library->m_level_buttons[Playability::Grade::Easy]);
  CHECK(library->m_song_tiles.size() < easy && library->m_song_tiles.size() < long_ones);
  for (const SongTile &t : library->m_song_tiles)
    CHECK(Playability::OfFile(t.GetPath()).level == Playability::Grade::Easy && Playability::OfFile(t.GetPath()).seconds >= 40);
  LeaveMouse();
  Frame();
  Screenshot("search-length");
  Click(library->m_level_buttons[0]);
  // Round them all, back to any length
  for (size_t i = 1; i < 5; ++i)
    Click(library->m_length_button);
  CHECK(library->m_length == 0 && library->m_song_tiles.empty());

  // Tab and Shift+Tab go round them, through All
  Press(KeyTab);
  CHECK(library->m_level == Playability::Grade::FirstSteps);
  Press(KeyBackTab);
  CHECK(library->m_level == -1);
  Press(KeyBackTab);
  CHECK(library->m_level == Playability::Grade::Expert);
  Press(KeyTab);
  CHECK(library->m_level == -1);
  Press(KeyEscape);
  CHECK(!library->m_searching && library->m_level_buttons.empty());
  library->m_focus = -1;
  LeaveMouse();
}

// As the keyboard sends it
static void SdlKey(SDL_Keycode key, Uint16 mod) {
  SDL_KeyboardEvent e;
  memset(&e, 0, sizeof(e));
  e.type = SDL_KEYDOWN;
  e.keysym.sym = key;
  e.keysym.mod = mod;
  s_area->on_key_press(e);
  Frame();
  Frame();
}

static void CtrlKey(SDL_Keycode key) {
  SdlKey(key, KMOD_LCTRL);
}

static SongTile *Tile(SongTile::Action action, const string &name) {
  for (SongTile &t : Is<SongLibState>()->m_song_tiles)
    if (t.GetAction() == action && (name.empty() || t.GetName() == name))
      return &t;
  return nullptr;
}

static void ClickOn(const SongTile &t, const ButtonState &b) {
  Click(t.GetX() + b.x + b.w / 2, t.GetY() + b.y + b.h / 2);
}

// Songs found are added to playlists, which every profile has, and can be taken out, exported and deleted
static void TestPlaylists() {
  Press(KeyHome);
  SongLibState *library = Is<SongLibState>();
  REQUIRE(library && library->IsHome());
  CHECK(Playlists::Names().empty());
  REQUIRE(Tile(SongTile::Playlists, ""));
  CHECK(Tile(SongTile::Playlists, "")->m_grade == "Add songs from Search");

  // A new one, by its name
  library->StartSearch("clementi");
  REQUIRE(!library->m_song_tiles.empty());
  const string first = library->m_song_tiles[0].GetPath();
  CHECK(library->m_song_tiles[0].GetList() == SongTile::ListAdd);
  ClickOn(library->m_song_tiles[0], library->m_song_tiles[0].ButtonList());
  REQUIRE(library->m_playlist_panel.IsOpen() && !library->m_typing && TextInput::IsActive());
  CHECK(library->m_playlist_panel.m_names.empty());
  LeaveMouse();
  Screenshot("playlist-add-first");
  Type("Warm-up [1]");
  Press(KeyEnter);
  CHECK(library->m_playlist_panel.IsOpen() && !library->m_playlist_panel.m_error.empty());
  Backspace(4);
  Press(KeyEnter);
  REQUIRE(!library->m_playlist_panel.IsOpen());
  CHECK(Playlists::Songs("Warm-up") == vector<string>(1, first));
  // The words can be typed again
  CHECK(library->m_typing && TextInput::IsActive());

  // Another, to the one that's there
  library->StartSearch("sonatina");
  REQUIRE(!library->m_song_tiles.empty());
  const string second = library->m_song_tiles[0].GetPath();
  ClickOn(library->m_song_tiles[0], library->m_song_tiles[0].ButtonList());
  REQUIRE(library->m_playlist_panel.IsOpen() && library->m_playlist_panel.m_rows.size() == 1);
  LeaveMouse();
  Screenshot("playlist-add");
  Click(library->m_playlist_panel.m_rows[0]);
  CHECK(!library->m_playlist_panel.IsOpen());
  CHECK(Playlists::Songs("Warm-up") == vector<string>({ first, second }));

  // Once there, it can't be added again
  ClickOn(library->m_song_tiles[0], library->m_song_tiles[0].ButtonList());
  REQUIRE(library->m_playlist_panel.IsOpen() && library->m_playlist_panel.m_has[0]);
  Click(library->m_playlist_panel.m_rows[0]);
  CHECK(library->m_playlist_panel.IsOpen());
  Press(KeyEscape);
  CHECK(!library->m_playlist_panel.IsOpen() && library->m_searching);
  CHECK(Playlists::Songs("Warm-up").size() == 2);

  // From home: the playlists, and its songs in their order
  Press(KeyEscape);
  REQUIRE(library->IsHome() && Tile(SongTile::Playlists, ""));
  CHECK(Tile(SongTile::Playlists, "")->m_grade == "1 playlist");
  library->m_focus = -1;
  ClickOn(*Tile(SongTile::Playlists, ""), Tile(SongTile::Playlists, "")->WholeTile());
  REQUIRE(library->m_in_playlists && library->m_playlist.empty() && library->m_song_tiles.size() == 1);
  CHECK(library->m_song_tiles[0].m_grade == "2 songs");
  LeaveMouse();
  Screenshot("playlists");

  // With the network on, it can be sent to others
  UserSetting::Set(NETWORK_KEY, "on");
  Frame();
  CHECK(library->m_song_tiles[0].m_share);
  Screenshot("playlists-share");
  ClickOn(library->m_song_tiles[0], library->m_song_tiles[0].ButtonShare());
  REQUIRE(library->m_share.IsOpen());
  Press(KeyEscape);
  CHECK(!library->m_share.IsOpen() && library->m_in_playlists);
  UserSetting::Set(NETWORK_KEY, "off");
  Frame();
  CHECK(!library->m_song_tiles[0].m_share);
  ClickOn(library->m_song_tiles[0], library->m_song_tiles[0].WholeTile());
  REQUIRE(library->m_playlist == "Warm-up" && library->m_song_tiles.size() == 2);
  CHECK(library->m_song_tiles[0].GetPath() == first && library->m_song_tiles[1].GetPath() == second);
  CHECK(library->m_song_tiles[0].m_where == "Classical");
  LeaveMouse();
  Frame();
  Screenshot("playlist");

  // A song opened from it leads back to it
  Press(KeyDown);
  Press(KeyEnter);
  REQUIRE(Is<TrackSelectionState>());
  Click(Is<TrackSelectionState>()->m_back_button);
  library = Is<SongLibState>();
  REQUIRE(library && library->m_in_playlists && library->m_playlist == "Warm-up");

  // Play on a song of it goes on with the songs after it, when it's over
  ClickOn(library->m_song_tiles[0], library->m_song_tiles[0].ButtonPlay());
  REQUIRE(Is<PlayingState>());
  CHECK(Is<PlayingState>()->m_state.song_path == first);
  CHECK(Is<PlayingState>()->m_state.queue == vector<string>(1, second));
  Is<PlayingState>()->m_state.midi->GoTo(Is<PlayingState>()->m_state.midi->GetSongLengthInMicroseconds() + 1000000);
  Frame();
  Frame();
  REQUIRE(Is<PlayingState>());
  CHECK(Is<PlayingState>()->m_state.song_path == second && Is<PlayingState>()->m_state.queue.empty());

  // Home leaves the playlist. Its own Play begins with its first song.
  Press(KeyHome);
  library = Is<SongLibState>();
  REQUIRE(library && library->IsHome() && library->m_state.queue.empty());
  library->m_focus = -1;
  ClickOn(*Tile(SongTile::Playlists, ""), Tile(SongTile::Playlists, "")->WholeTile());
  REQUIRE(library->m_in_playlists && library->m_playlist.empty() && library->m_song_tiles.size() == 1);
  ClickOn(library->m_song_tiles[0], library->m_song_tiles[0].ButtonPlay());
  REQUIRE(Is<PlayingState>());
  CHECK(Is<PlayingState>()->m_state.song_path == first);
  CHECK(Is<PlayingState>()->m_state.queue == vector<string>(1, second));
  Press(KeyHome);
  library = Is<SongLibState>();
  REQUIRE(library && library->m_state.queue.empty());
  library->m_focus = -1;
  ClickOn(*Tile(SongTile::Playlists, ""), Tile(SongTile::Playlists, "")->WholeTile());
  ClickOn(library->m_song_tiles[0], library->m_song_tiles[0].WholeTile());
  REQUIRE(library->m_in_playlists && library->m_playlist == "Warm-up");

  // Exported in order, with a list of them
  string folder;
  CHECK(Playlists::Export("Warm-up", folder).empty());
  ifstream m3u(folder + "/Warm-up.m3u");
  const string list((istreambuf_iterator<char>(m3u)), istreambuf_iterator<char>());
  const string one = "01 - " + first.substr(first.find_last_of('/') + 1), two = "02 - " + second.substr(second.find_last_of('/') + 1);
  CHECK(list.find("#EXTM3U") == 0 && list.find(one) != string::npos && list.find(two) > list.find(one));
  CHECK(Midi::ReadFromFile(folder + "/" + one).Notes().size() == Midi::ReadFromFile(first).Notes().size());
  CHECK(g_file_test((folder + "/" + two).c_str(), G_FILE_TEST_IS_REGULAR));

  // Taken out
  ClickOn(library->m_song_tiles[0], library->m_song_tiles[0].ButtonList());
  CHECK(Playlists::Songs("Warm-up") == vector<string>(1, second) && library->m_song_tiles.size() == 1);
  // Again, the old copy goes
  CHECK(Playlists::Export("Warm-up", folder).empty());
  CHECK(!g_file_test((folder + "/" + one).c_str(), G_FILE_TEST_EXISTS));
  CHECK(g_file_test((folder + "/01 - " + second.substr(second.find_last_of('/') + 1)).c_str(), G_FILE_TEST_IS_REGULAR));

  // A song that's renamed stays in it
  Playlists::Renamed(second, second + ".renamed");
  CHECK(Playlists::Songs("Warm-up").empty());
  Playlists::Renamed(second + ".renamed", second);
  CHECK(Playlists::Songs("Warm-up") == vector<string>(1, second));

  // Deleted, once it's sure
  Press(KeyEscape);
  REQUIRE(library->m_in_playlists && library->m_playlist.empty());
  CHECK(library->m_focus == 0);
  ClickOn(library->m_song_tiles[0], library->m_song_tiles[0].ButtonList());
  CHECK(Playlists::Names().size() == 1 && library->m_song_tiles[0].GetList() == SongTile::ListSure);
  ClickOn(library->m_song_tiles[0], library->m_song_tiles[0].ButtonList());
  CHECK(Playlists::Names().empty() && library->m_song_tiles.empty());
  CHECK(g_file_test(second.c_str(), G_FILE_TEST_IS_REGULAR));
  Press(KeyEscape);
  CHECK(library->IsHome());
  LeaveMouse();
}

// Ctrl and a letter: Progress, the current song, and the theme in turn
static void TestShortcuts() {
  Press(KeyHome);
  REQUIRE(Is<SongLibState>());
  CtrlKey(SDLK_p);
  REQUIRE(Is<ProgressState>());

  // Left and Right go from tab to tab, and stop at the ends
  ProgressState *progress = Is<ProgressState>();
  CHECK(progress->m_tab == ProgressState::Overview);
  Press(KeyLeft);
  CHECK(progress->m_tab == ProgressState::Overview);
  for (int i = 1; i < ProgressState::TabCount; ++i) {
    Press(KeyRight);
    CHECK(progress->m_tab == i);
  }
  Press(KeyRight);
  CHECK(progress->m_tab == ProgressState::TabCount - 1);
  Press(KeyLeft);
  CHECK(progress->m_tab == ProgressState::TabCount - 2);
  // Page Up doesn't leave
  Press(KeyBackward);
  CHECK(Is<ProgressState>() && progress->m_page == 0);
  Press(KeyHome);
  REQUIRE(Is<SongLibState>());

  if (Is<SongLibState>()->m_state.midi) {
    CtrlKey(SDLK_r);
    CHECK(Is<TrackSelectionState>());
    Press(KeyHome);
  }
  REQUIRE(Is<SongLibState>());

  const Appearance::Theme before = Appearance::GetTheme();
  Appearance::SetTheme(Appearance::Dark);
  CtrlKey(SDLK_t);
  CHECK(Appearance::GetTheme() == Appearance::Light);
  CtrlKey(SDLK_t);
  CHECK(Appearance::GetTheme() == Appearance::System);
  CtrlKey(SDLK_t);
  CHECK(Appearance::GetTheme() == Appearance::Dark);
  Appearance::SetTheme(before);
  Appearance::Save();
}

// Progress, at the bottom of the library, plays what was played
static void TestProgress() {
  OpenClassical();
  Click(Is<SongLibState>()->m_progress_button);
  REQUIRE(Is<ProgressState>());
  Press(KeyEscape);
  REQUIRE(Is<SongLibState>());

  // Opening a song keeps where it is
  const string path = Song(Clementi);
  const Midi midi = Midi::ReadFromFile(path);
  const string id = Progress::SongId(midi.Notes());
  SharedState state = Is<SongLibState>()->m_state;
  SongLibState::UseSong(state, new Midi(midi), path);
  CHECK(SongPaths::Find(id, "") == path);

  // Moved, and back
  SongPaths::Renamed(path.substr(0, path.rfind('/')), "/nowhere");
  CHECK(SongPaths::Find(id, "") == "");
  CHECK(SongPaths::Find(id, FileSelector::TrimFilename(path)) == path);

  REQUIRE(Progress::Open(TestDir() + "/progress.db"));
  Attempt a;
  a.song_id = id;
  a.song_title = FileSelector::TrimFilename(path);
  a.started_at = a.ended_at = time(0);
  a.notes_total = 10;
  a.hand = "both";
  a.mode = "you-play";
  REQUIRE(Progress::Save(a));

  Start(new ProgressState(Is<SongLibState>()->m_state));
  Click(Is<ProgressState>()->m_tabs[ProgressState::SongList]);
  ProgressState *progress = Is<ProgressState>();
  REQUIRE(progress && !progress->m_paths.empty());
  CHECK(progress->m_paths[0] == path);
  Screenshot("progress-songs");

  // Down chooses the song, Tab Sample, Open or Play, and Enter presses it
  Press(KeyDown);
  CHECK(progress->m_focus.row == 0 && progress->m_focus.action == 0);
  Press(KeyEnter);
  CHECK(progress->m_sample.IsPlaying(path) || !progress->m_message.empty());
  Press(KeyBackTab);
  CHECK(progress->m_focus.action == 2);
  Press(KeyTab);
  Press(KeyTab);
  CHECK(progress->m_focus.action == 1);
  // The Tab key itself, which elsewhere may be a note
  SdlKey(SDLK_TAB, KMOD_NONE);
  CHECK(progress->m_focus.action == 2);
  SdlKey(SDLK_TAB, KMOD_LSHIFT);
  CHECK(progress->m_focus.action == 1);
  LeaveMouse();
  Screenshot("progress-keys");
  Press(KeyEnter);
  REQUIRE(Is<TrackSelectionState>());
  CHECK(Is<TrackSelectionState>()->m_state.song_path == path);

  Start(new ProgressState(Is<TrackSelectionState>()->m_state));
  Click(Is<ProgressState>()->m_tabs[ProgressState::SongList]);
  progress = Is<ProgressState>();
  REQUIRE(progress);
  Click(progress->m_open_buttons[0]);
  REQUIRE(Is<TrackSelectionState>());
  Start(new ProgressState(Is<TrackSelectionState>()->m_state));
  Click(Is<ProgressState>()->m_tabs[ProgressState::SongList]);
  progress = Is<ProgressState>();
  REQUIRE(progress);
  Click(progress->m_play_buttons[0]);
  REQUIRE(Is<PlayingState>());
  CHECK(Is<PlayingState>()->m_state.song_path == path);
  Press(KeyEscape);
  CHECK(Is<SongLibState>());
  LeaveMouse();
  Progress::Close();
}

static void TestPianos() {
  TrackStore::AssumePiano(false);
  alignas(MidiCommIn) static char memory[sizeof(MidiCommIn)];
  MidiCommIn *in = reinterpret_cast<MidiCommIn *>(memory);
  new (&in->m_description) MidiCommDescription();
  CHECK(!TrackStore::HasPiano(0));
  for (const char *name : { "Linthesia Keyboard", "Midi Through Port-0", "Midi Through" }) {
    in->m_description.name = name;
    CHECK(!TrackStore::HasPiano(in));
  }
  for (const char *name : { "Digital Piano MIDI 1", "CASIO USB-MIDI MIDI 1", "Bluetooth Piano" }) {
    in->m_description.name = name;
    CHECK(TrackStore::HasPiano(in));
  }
  TrackStore::AssumePiano(true);
}

static void TestNoInput(const Midi &a) {
  const Tracks learning = Choose(a, Track::ModeLearning, Track::ModeLearning);
  TrackStore::AssumePiano(false);
  OpenClassical();
  PlaySong("Clementi");
  PlayingState *play = Is<PlayingState>();
  CHECK(!play->canPlay() && !play->m_any_you_play_tracks && !play->m_any_learning_track && play->m_no_piano_left > 0);
  for (size_t i = 0; i < learning.size(); ++i)
    CHECK(!TrackStore::IsPlayedByUser(play->m_state.track_properties[i].mode) &&
          play->m_state.track_properties[i].color == learning[i].color);
  LeaveMouse();
  Screenshot("no-piano");

  // Nothing makes it wait, and it says why
  for (GameKey k : { KeyLearn, KeyYouPlay, KeyMode, KeyHands, KeyHandLeft, KeyHandBoth, KeyHandRight }) {
    play->m_no_piano_left = 0;
    Press(k);
    CHECK(play->m_no_piano_left > 0 && !play->m_any_you_play_tracks);
  }
  MoveMouse(300, 250);
  for (const ButtonState &b : { play->m_how_buttons[0], play->m_how_buttons[1], play->m_who_buttons[0], play->m_who_buttons[2] }) {
    Click(b);
    CHECK(!play->m_any_you_play_tracks);
  }
  Press(KeyAuto);
  CHECK(play->m_chosen_tracks.size() == learning.size());

  // What was chosen is still there, for when there's a piano
  Press(KeyEscape);
  REQUIRE(Is<SongLibState>());
  CHECK(Same(TrackStore::Load(a, true), learning) && Same(TrackStore::Load(a, false), learning));
  OpenClassical();
  OpenSong("Clementi");
  REQUIRE(Is<TrackSelectionState>());
  LeaveMouse();
  CHECK(Is<TrackSelectionState>()->m_tooltip.find("No piano") == 0);
  Screenshot("tracks-no-piano");
  CHECK(Same(Is<TrackSelectionState>()->BuildTrackProperties(), learning));
  Press(KeyEnter);
  REQUIRE(Is<PlayingState>());
  CHECK(!Is<PlayingState>()->m_any_learning_track);
  Press(KeyEscape);
  REQUIRE(Is<TrackSelectionState>());
  CHECK(Same(Is<TrackSelectionState>()->BuildTrackProperties(), learning));
  CHECK(Same(TrackStore::Load(a, true), learning));
  TrackStore::AssumePiano(true);
  Press(KeyEnter);
  REQUIRE(Is<PlayingState>());
  CHECK(Is<PlayingState>()->m_any_learning_track && Is<PlayingState>()->m_chosen_tracks.empty());
  Press(KeyHome);
  OpenClassical();

  // Devices that are missing aren't forgotten
  UserSetting::Set(INPUT_DEVICE_KEY, "My Piano");
  UserSetting::Set(OUTPUT_DEVICE_KEY, "My Synth");
  OpenSong("Clementi");
  CHECK(Is<TrackSelectionState>());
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
  OpenClassical();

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
  OpenClassical();
  PlaySong("Clementi");
  CHECK(Current().active);

  // Not in another song
  ClickBack();
  PlaySong("Rondino");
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
  OpenClassical();
  OpenSong("Clementi");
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

// The songs arranged here (extra/make-songs.py) are as hard as they're meant to be
static void TestGraded() {
  using Playability::Grade;
  ifstream list(Song(TEST_MUSIC "song-levels.txt"));
  int count = 0, graded = 0;
  for (string line; getline(list, line);) {
    const size_t tab = line.find('\t');
    REQUIRE(tab != string::npos);
    const string path = line.substr(0, tab);
    const int level = Grade::FirstSteps + atoi(line.c_str() + tab + 1);
    const Grade g = Playability::OfFile(Song(path));
    ++count;
    graded += path.compare(0, 7, "Graded/") == 0;
    if (getenv("PRINT_GRADES") || g.level != level)
      printf("%s is %s (%.2f), meant to be %s\n", path.c_str(), Playability::Name(g.level), g.score,
             Playability::Name(static_cast<Grade::Level>(level)));
    // Each hand is told, so none is guessed, but of one hand alone
    CHECK(g.level == level && (level == Grade::FirstSteps || !g.guessed));
    // In Graded, in the folder of its level
    if (path.compare(0, 7, "Graded/") == 0)
      CHECK(path[7] - '0' == level - Grade::FirstSteps);
  }
  CHECK(graded >= 16 && count > graded);
}

int main(int argc, char **argv) {
  StartGame(argc, argv);
  const Midi a = Midi::ReadFromFile(Song(Clementi));
  const Midi b = Midi::ReadFromFile(Song(Sonatina));

  TestPlayability();
  TestGraded();
  const Tracks chosen = TestTrackStore(a, b);
  Start(new SongLibState(NewState()));
  TestPlay(chosen);
  TestScreens(chosen);
  TestHome();
  TestKeys();
  TestCounts();
  TestSearch();
  TestShortcuts();
  TestPlaylists();
  TestProgress();
  TestSpeed();
  TestColors();
  TestPianos();
  TestNoInput(a);
  TestBack(a);
  Start(new SongLibState(NewState()));
  TestGrades();
  TestDamaged(a, chosen);

  // Each image that's drawn is there
  for (int i = 0; i < _TextureEnumCount; ++i)
    CHECK(state_manager->GetTexture(static_cast<Texture>(i), false) != 0);
  Finish();
}
