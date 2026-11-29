// Splitting the hands, of songs and in Free Play

#include "harness.h"
#include <dirent.h>

typedef multiset<tuple<microseconds_t, microseconds_t, NoteId, int> > NoteList;
typedef multiset<tuple<microseconds_t, int, int> > EventList;

static NoteList AllNotes(const Midi &midi) {
  NoteList notes;
  for (const auto &n : midi.Notes())
    notes.emplace(n.start, n.end, n.note_id, n.velocity);
  return notes;
}

static EventList AllEvents(const Midi &midi) {
  EventList events;
  for (const MidiTrack &t : midi.Tracks())
    for (size_t i = 0; i < t.Events().size(); ++i) {
      const MidiEvent &ev = t.Events()[i];
      if (ev.Type() == MidiEventType_NoteOn || ev.Type() == MidiEventType_NoteOff)
        events.emplace(t.EventUsecs()[i], ev.Type(), ev.NoteNumber());
    }
  return events;
}

// 24 notes, 10 of them below middle C
static Tape MakeTape() {
  vector<TapeNote> notes;
  for (int i = 0; i < 24; ++i)
    notes.push_back({ i * 250000, i * 250000 + 400000, 40 + i * 2, 70 + i });

  Tape tape;
  tape.Overwrite(0, 7000000, notes);
  return tape;
}

static void TestSave(const Tape &tape) {
  const string dir = TestDir();
  CHECK(tape.Save(dir + "/one.mid", 100, 4));
  CHECK(tape.Save(dir + "/two.mid", 100, 4, 60));
  CHECK(tape.Save(dir + "/right.mid", 100, 4, 20));  // only the right hand plays

  const Midi one = Midi::ReadFromFile(dir + "/one.mid");
  const Midi two = Midi::ReadFromFile(dir + "/two.mid");
  const Midi right = Midi::ReadFromFile(dir + "/right.mid");
  CHECK(AllNotes(one).size() == 24 && AllNotes(one) == AllNotes(two) && AllNotes(one) == AllNotes(right));
  CHECK(right.Tracks().size() == one.Tracks().size());

  REQUIRE(two.Tracks().size() == one.Tracks().size() + 2);
  CHECK(two.Tracks()[1].Hand() == HandRight && two.Tracks()[1].Notes().size() == 14);
  CHECK(two.Tracks()[2].Hand() == HandLeft && two.Tracks()[2].Notes().size() == 10);
  CHECK(two.Tracks()[1].HandLabel() == "Right Hand");
  CHECK(!two.CanSplit(1) && !two.CanSplit(2));
}

static void TestMidi() {
  Midi midi = Midi::ReadFromFile(TestDir() + "/one.mid");
  CHECK(midi.CanSplit(0) && !midi.CanSplit(1) && !midi.CanSplit(99));

  const NoteList notes = AllNotes(midi);
  const EventList events = AllEvents(midi);
  const string id = Progress::SongId(midi.Notes());
  const microseconds_t length = midi.GetSongLengthInMicroseconds();
  const size_t tracks = midi.Tracks().size();

  // Also moves it, and never leaves a hand without notes
  for (int note : { 60, 61, 0, 200, 41, 86, -5 }) {
    CHECK(midi.Split(0, note));
    REQUIRE(midi.Tracks().size() == tracks + 1);
    CHECK(AllNotes(midi) == notes && AllEvents(midi) == events);
    CHECK(Progress::SongId(midi.Notes()) == id && midi.GetSongLengthInMicroseconds() == length);
    CHECK(midi.Tracks()[0].hasNotes() && midi.Tracks()[1].hasNotes());
    CHECK(midi.Tracks()[0].LowestNote() >= static_cast<NoteId>(midi.SplitNote()));
    CHECK(midi.Tracks()[1].HighestNote() < static_cast<NoteId>(midi.SplitNote()));
  }
  CHECK(midi.IsSplit(0) && midi.IsSplit(1) && !midi.IsSplit(2));
  CHECK(!midi.Split(1, 50));

  // Played once each, by the right track
  midi.Split(0, 60);
  midi.Reset(1000, 1000);
  map<size_t, int> played;
  bool right_track = true;
  for (int i = 0; i < 800; ++i)
    for (const auto &e : midi.Update(10000))
      if (e.second.Type() == MidiEventType_NoteOn && e.second.NoteVelocity() > 0) {
        ++played[e.first];
        right_track &= ((e.second.NoteNumber() < 60) == (e.first == 1));
      }
  CHECK(right_track && played[0] == 14 && played[1] == 10);

  midi.Unsplit();
  CHECK(midi.Tracks().size() == tracks && AllNotes(midi) == notes && AllEvents(midi) == events);
  CHECK(!midi.IsSplit() && midi.CanSplit(0));
  midi.Unsplit();
  CHECK(midi.Tracks().size() == tracks);
}

static void FindSongs(const string &folder, vector<string> &songs) {
  DIR *dir = opendir(folder.c_str());
  REQUIRE(dir);
  while (const dirent *entry = readdir(dir)) {
    const string name = entry->d_name;
    if (name[0] == '.')
      continue;
    if (MyMusic::IsDirectory(folder + "/" + name))
      FindSongs(folder + "/" + name, songs);
    else if (MyMusic::IsMidiName(name))
      songs.push_back(folder + "/" + name);
  }
  closedir(dir);
}

// No song loses anything when split and joined
static void TestBundledSongs() {
  vector<string> songs;
  FindSongs(MUSICDIR, songs);

  int splits = 0;
  for (const string &path : songs) {
    Midi midi = Midi::ReadFromFile(path);
    const NoteList notes = AllNotes(midi);
    const EventList events = AllEvents(midi);
    const size_t tracks = midi.Tracks().size();

    for (size_t i = 0; i < tracks; ++i) {
      if (!midi.Split(i, 60))
        continue;

      ++splits;
      const size_t both = midi.Tracks()[i].Notes().size() + midi.Tracks()[i + 1].Notes().size();
      bool ok = both == midi.m_unsplit[0].Notes().size() && AllNotes(midi) == notes && AllEvents(midi) == events;
      midi.Unsplit();
      ok &= midi.Tracks().size() == tracks && AllNotes(midi) == notes && AllEvents(midi) == events;
      if (!ok)
        printf("%s, track %zu\n", path.c_str(), i);
      CHECK(ok);
    }
  }
  printf("%zu songs, %d tracks split\n", songs.size(), splits);
  CHECK(songs.size() > 10 && splits > 0);
}

static TrackSelectionState *s_tracks;

static TrackTile &Tile(size_t index) {
  REQUIRE(index < s_tracks->m_track_tiles.size());
  return s_tracks->m_track_tiles[index];
}

static void ClickOn(size_t index, const ButtonState &b) {
  Click(Tile(index).GetX() + b.x + b.w / 2, Tile(index).GetY() + b.y + b.h / 2);
}

// The left hand is shown first
static void TestTiles(const SharedState &shared) {
  SharedState state = shared;
  state.midi = new Midi(Midi::ReadFromFile(TestDir() + "/one.mid"));
  Start(new TrackSelectionState(state));
  s_tracks = Is<TrackSelectionState>();
  REQUIRE(s_tracks);
  const Midi &midi = *state.midi;

  CHECK(s_tracks->m_track_tiles.size() == 1 && Tile(0).HasSplitButton());
  Screenshot("tracks");
  ClickOn(0, Tile(0).ButtonSplit());
  CHECK(midi.IsSplit() && midi.SplitNote() == 60 && s_tracks->m_track_tiles.size() == 2);
  CHECK(Tile(0).GetTrackId() == 1 && Tile(0).GetColor() != Tile(1).GetColor());
  Screenshot("tracks-split");

  ClickOn(0, Tile(0).ButtonSplitHigher());
  ClickOn(1, Tile(1).ButtonSplitHigher());
  CHECK(midi.SplitNote() == 62);
  ClickOn(0, Tile(0).ButtonSplitLower());
  CHECK(midi.SplitNote() == 61);

  // Moving it keeps what was chosen
  ClickOn(0, Tile(0).ButtonRight());
  const Track::Mode mode = Tile(0).GetMode();
  CHECK(mode != Tile(1).GetMode());
  ClickOn(1, Tile(1).ButtonSplitHigher());
  CHECK(Tile(0).GetMode() == mode && midi.SplitNote() == 62);
  s_tracks->Resize();
  CHECK(s_tracks->m_track_tiles.size() == 2 && Tile(0).GetMode() == mode);

  ClickOn(0, Tile(0).ButtonSplit());
  CHECK(s_tracks->m_track_tiles.size() == 1 && !midi.IsSplit());
  ClickOn(0, Tile(0).ButtonSplit());

  // Not in the middle of a sample
  ClickOn(0, Tile(0).ButtonPreview());
  CHECK(s_tracks->m_preview_on);
  ClickOn(1, Tile(1).ButtonSplitLower());
  CHECK(!s_tracks->m_preview_on && midi.SplitNote() == 59);

  Tile(0).SetMode(Track::ModeYouPlay);
  Tile(1).SetMode(Track::ModePlayedAutomatically);
  Press(KeyEnter);
  CHECK(Is<PlayingState>());
  Screenshot("playing-split");
}

static void TestStored(const SharedState &shared) {
  const string path = TestDir() + "/one.mid";

  Midi midi = Midi::ReadFromFile(path);
  TrackStore::LoadSplit(midi);
  CHECK(midi.IsSplit() && midi.SplitNote() == 59);
  const auto tracks = TrackStore::Load(midi, true);
  REQUIRE(tracks.size() == midi.Tracks().size());
  CHECK(tracks[1].mode == Track::ModeYouPlay && tracks[0].mode == Track::ModePlayedAutomatically);

  midi.Unsplit();
  TrackStore::Save(midi, TrackStore::Load(midi, true));
  Midi joined = Midi::ReadFromFile(path);
  TrackStore::LoadSplit(joined);
  CHECK(!joined.IsSplit());

  // Straight from the library
  joined.Split(0, 55);
  TrackStore::Save(joined, TrackStore::Load(joined, false));
  Start(new SongLibState(shared, true));
  REQUIRE(Is<SongLibState>());
  state_manager->m_inside_update = true;
  Is<SongLibState>()->PlaySong(path);
  state_manager->m_inside_update = false;
  Frame();
  Frame();
  REQUIRE(Is<PlayingState>());
  const SharedState &state = Is<PlayingState>()->m_state;
  CHECK(state.midi->SplitNote() == 55 && state.track_properties.size() == state.midi->Tracks().size());
}

static FreePlayState *s_free;

static int LeftNotes() {
  int left = 0;
  for (const auto &n : s_free->m_shown)
    left += (n.track_id == 1);
  return left;
}

static void DragSplit(int note) {
  const ButtonState handle = s_free->m_split_handle;
  const int top = s_free->m_keyboard->KeysTop(0);
  MoveMouse(handle.x + handle.w / 2, handle.y + 8);
  MouseDown();
  CHECK(s_free->m_split_dragging);
  MoveMouse(s_free->m_keyboard->KeyLeft(Layout::ScreenMarginX, note) + 1, top + 6);
  CHECK(s_free->m_held.empty());  // it doesn't play the keys
  MouseUp();
  CHECK(s_free->m_split == note);
}

// With the suggested name
static void SaveTape() {
  Click(s_free->m_save);
  REQUIRE(s_free->m_naming);
  Press(KeyEnter);
  CHECK(!s_free->m_naming);
}

static void TestFreePlay(const SharedState &shared, const Tape &tape) {
  RemoveSetting("freeplay.ini");
  Start(new FreePlayState(shared));
  s_free = Is<FreePlayState>();
  REQUIRE(s_free);
  CHECK(s_free->m_split_on && s_free->m_split == 60);

  FreePlayState::s_tape = tape;
  FreePlayState::s_saved = false;
  s_free->UpdateShownNotes();
  s_free->m_position = 1500000;
  Frame();
  CHECK(LeftNotes() == 10);
  Screenshot("freeplay-split");

  for (int note : { 67, 66, 21, 108, 50 })
    DragSplit(note);
  CHECK(LeftNotes() == 5);

  // Moved after saving, it can be saved again
  SaveTape();
  CHECK(FreePlayState::s_saved);
  DragSplit(52);
  CHECK(!FreePlayState::s_saved);

  Click(s_free->m_split_button);
  CHECK(!s_free->m_split_on && LeftNotes() == 0);
  SaveTape();

  vector<string> saved;
  FindSongs(MyMusic::Path() + "/Recordings", saved);
  REQUIRE(saved.size() == 2);
  const Midi one = Midi::ReadFromFile(TestDir() + "/one.mid");
  set<size_t> tracks;
  for (const string &path : saved) {
    const Midi midi = Midi::ReadFromFile(path);
    CHECK(AllNotes(midi) == AllNotes(one));
    tracks.insert(midi.Tracks().size());
  }
  CHECK(tracks == set<size_t>({ one.Tracks().size(), one.Tracks().size() + 2 }));

  // Kept for the next time
  Press(KeyEscape);
  Start(new FreePlayState(shared));
  s_free = Is<FreePlayState>();
  REQUIRE(s_free);
  CHECK(!s_free->m_split_on && s_free->m_split == 52);
  Click(s_free->m_split_button);
  CHECK(s_free->m_split_on);
}

int main(int argc, char **argv) {
  StartGame(argc, argv);
  const Tape tape = MakeTape();
  const SharedState state = NewState();

  TestSave(tape);
  TestMidi();
  TestBundledSongs();
  TestTiles(state);
  TestStored(state);
  TestFreePlay(state, tape);
  Finish();
}
