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
  tape.SetSplit(0, Tape::Forever, 60);
  return tape;
}

static void TestSave(const Tape &tape) {
  const string dir = TestDir();
  CHECK(tape.Save(dir + "/one.mid", 100, 4));
  CHECK(tape.Save(dir + "/two.mid", 100, 4, true));
  Tape high = tape;
  high.SetSplit(0, Tape::Forever, 20);
  CHECK(high.Save(dir + "/right.mid", 100, 4, true));  // only the right hand plays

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
  ClickOn(0, Tile(0).ButtonMode((Tile(0).GetMode() + 1) % Track::ModeCount));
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

  // Among other tracks, the left hand is left of the right one too
  SharedState others = shared;
  others.midi = new Midi(Midi::ReadFromFile(Song("Popular/Jonh_Lennon_-_Imagine.mid")));
  Start(new TrackSelectionState(others));
  s_tracks = Is<TrackSelectionState>();
  REQUIRE(s_tracks && s_tracks->m_track_tiles.size() > 2);
  size_t piano = s_tracks->m_track_tiles.size();
  for (size_t i = 0; i < s_tracks->m_track_tiles.size() && piano == s_tracks->m_track_tiles.size(); ++i)
    if (Tile(i).HasSplitButton())
      piano = i;
  REQUIRE(piano < s_tracks->m_track_tiles.size());
  s_tracks->m_current_page = static_cast<int>(piano) / s_tracks->m_tiles_per_page;
  ClickOn(piano, Tile(piano).ButtonSplit());
  const Midi &split = *s_tracks->m_state.midi;
  REQUIRE(split.IsSplit());
  size_t left = 0, right = 0;
  for (size_t i = 0; i < s_tracks->m_track_tiles.size(); ++i) {
    if (Tile(i).GetTrackId() == split.SplitTrack() + 1) left = i;
    if (Tile(i).GetTrackId() == split.SplitTrack()) right = i;
  }
  CHECK(left + 1 == right);
  CHECK(split.Tracks()[Tile(left).GetTrackId()].Hand() == HandLeft);

  // Colors: those shown differ from each other, also the new hand's
  const auto distinct = [&]() {
    vector<int> seen;
    for (size_t i = 0; i < s_tracks->m_track_tiles.size(); ++i)
      if (TrackStore::IsShown(Tile(i).GetMode())) {
        if (std::find(seen.begin(), seen.end(), Tile(i).GetColor()) != seen.end())
          return false;
        seen.push_back(Tile(i).GetColor());
      }
    return true;
  };
  size_t shown = 0;
  for (size_t i = 0; i < s_tracks->m_track_tiles.size(); ++i)
    shown += TrackStore::IsShown(Tile(i).GetMode());
  REQUIRE(shown <= static_cast<size_t>(Track::UserSelectableColorCount));
  CHECK(distinct());

  // Hidden, its color can be another's. Shown again, it's one that's free.
  size_t hidden = s_tracks->m_track_tiles.size();
  for (size_t i = 0; i < s_tracks->m_track_tiles.size(); ++i)
    if (!TrackStore::IsShown(Tile(i).GetMode()))
      hidden = i;
  if (hidden < s_tracks->m_track_tiles.size() && shown < static_cast<size_t>(Track::UserSelectableColorCount)) {
    s_tracks->m_current_page = static_cast<int>(hidden) / s_tracks->m_tiles_per_page;
    ClickOn(hidden, Tile(hidden).ButtonMode(Track::ModePlayedAutomatically));
    CHECK(TrackStore::IsShown(Tile(hidden).GetMode()) && distinct());
  }

  // The color button skips those that are taken
  const Track::TrackColor before = Tile(0).GetColor();
  s_tracks->m_current_page = 0;
  ClickOn(0, Tile(0).ButtonColor());
  CHECK(Tile(0).GetColor() != before && distinct());
  LeaveMouse();
  Screenshot("tracks-colors");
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

// Only the selected part, the whole tape, or from now on
static void TestShifting(const SharedState &shared, const Tape &tape) {
  Press(KeyEscape);
  Start(new FreePlayState(shared));
  s_free = Is<FreePlayState>();
  REQUIRE(s_free);
  Tape &t = FreePlayState::s_tape;
  t = tape;
  FreePlayState::s_undo.clear();
  s_free->m_split_on = true;
  s_free->m_new_split = 60;
  s_free->UpdateShownNotes();
  Frame();
  CHECK(s_free->m_split == 60);

  // Notes 12 to 15 are 64, 66, 68 and 70
  s_free->m_selection_start = 3000000;
  s_free->m_selection_end = 4000000;
  s_free->Seek(0);
  Frame();

  // A click isn't a drag
  Click(s_free->m_split_handle);
  CHECK(FreePlayState::s_undo.empty() && LeftNotes() == 10);

  DragSplit(72);
  CHECK(LeftNotes() == 14 && FreePlayState::s_undo.size() == 1 && s_free->m_new_split == 60);
  for (microseconds_t at : { 0, 2999999, 4000000, 6900000 }) {
    s_free->Seek(at);
    Frame();
    CHECK(s_free->m_split == 60);
  }
  s_free->Seek(3000000);
  Frame();
  CHECK(s_free->m_split == 72);
  Screenshot("freeplay-shifting");

  // Off only hides it
  Click(s_free->m_split_button);
  CHECK(LeftNotes() == 0);
  Click(s_free->m_split_button);
  CHECK(LeftNotes() == 14);

  const string path = TestDir() + "/shifting.mid";
  CHECK(t.Save(path, 100, 4, true));
  const Midi midi = Midi::ReadFromFile(path);
  CHECK(midi.Tracks()[1].Notes().size() == 10 && midi.Tracks()[2].Notes().size() == 14);

  // Recording a part again follows the split that's there
  s_free->m_metronome.on = false;
  s_free->m_selection_start = 2000000;
  s_free->m_selection_end = 5000000;
  s_free->Record();
  s_free->m_mode = FreePlayState::Recording;
  for (microseconds_t at : { 2500000, 3500000, 4500000 }) {
    s_free->m_position = at;
    s_free->FollowSplit();
    s_free->NotePressed(65, 80);
    s_free->m_position += 100000;
    s_free->NoteReleased(65);
  }
  REQUIRE(s_free->m_recorded.size() == 3);
  CHECK(!s_free->m_recorded[0].left && s_free->m_recorded[1].left && !s_free->m_recorded[2].left);

  // Moved now, a held key keeps its hand
  s_free->NotePressed(64, 80);
  s_free->MoveSplit(70);
  s_free->FollowSplit();
  CHECK(s_free->m_split == 70);
  s_free->m_position += 100000;
  s_free->NotePressed(66, 80);
  s_free->m_position += 100000;
  s_free->Stop();
  CHECK(t.SplitAt(2999999, 0) == 60 && t.SplitAt(3500000, 0) == 72 && t.SplitAt(4550000, 0) == 60);
  CHECK(t.SplitAt(4650000, 0) == 70 && t.SplitAt(5500000, 0) == 60);
  for (const TapeNote &n : t.Notes()) {
    if (n.note == 64 && n.start > 4500000) CHECK(!n.left);
    if (n.note == 66 && n.start > 4500000) CHECK(n.left);
  }
  s_free->Undo();
  CHECK(LeftNotes() == 14);

  // Whole tape, in one step
  s_free->Seek(0);
  Frame();
  DragSplit(50);
  CHECK(LeftNotes() == 5 && t.SplitAt(3500000, 0) == 50 && s_free->m_new_split == 50);
  s_free->Undo();
  CHECK(LeftNotes() == 14 && t.SplitAt(3500000, 0) == 72);

  // A recording that ends doesn't let the drag go on with the tape
  const size_t undo = FreePlayState::s_undo.size();
  s_free->Record();
  Frame();
  MoveMouse(s_free->m_split_handle.x + 20, s_free->m_split_handle.y + 8);
  MouseDown();
  CHECK(s_free->m_split_dragging);
  s_free->Stop();
  MoveMouse(s_free->m_split_handle.x + 120, s_free->m_split_handle.y + 8);
  MouseUp();
  CHECK(!s_free->m_split_dragging && FreePlayState::s_undo.size() == undo && LeftNotes() == 14);

  // The first recording
  s_free->Clear();
  s_free->Record();
  s_free->m_mode = FreePlayState::Recording;
  s_free->m_split = 60;
  s_free->NotePressed(55, 80);
  s_free->m_position = 1000000;
  s_free->MoveSplit(50);
  s_free->NotePressed(56, 80);
  s_free->m_position = 2000000;
  s_free->Stop();
  REQUIRE(t.Notes().size() == 2);
  CHECK(t.Notes()[0].left && !t.Notes()[1].left);
  CHECK(t.SplitAt(0, 0) == s_free->m_new_split && t.SplitAt(1500000, 0) == 50);
  t.EraseFrom(500000);
  CHECK(t.SplitAt(1500000, 0) == s_free->m_new_split);
  t.EraseFrom(0);
  CHECK(!t.HasSplit());
}

static void RightClick(int x, int y) {
  MoveMouse(x, y);
  state_manager->MousePress(MouseRight);
  Frame();
  state_manager->MouseRelease(MouseRight);
  Frame();
}

// Right on the note, where it's drawn
static void RightClickOn(const TranslatedNote &n) {
  const auto sizes = s_free->m_keyboard->GetKeySizes();
  KeyboardDisplay::NoteBox box;
  REQUIRE(s_free->m_keyboard->GetNoteBox(n, sizes, Layout::ScreenMarginX + sizes.x_offset, 0,
                                         s_free->m_show_duration, s_free->m_position, box));
  RightClick(box.x + box.w / 2, box.y + box.h / 2);
}

static void TestNudge(const Tape &tape) {
  Tape &t = FreePlayState::s_tape;
  s_free->Stop();
  t = tape;
  FreePlayState::s_undo.clear();
  s_free->m_nudged = false;
  s_free->m_new_split = 60;
  s_free->m_selection_start = s_free->m_selection_end = 0;
  s_free->Seek(0);
  s_free->UpdateShownNotes();
  Frame();

  // All in one step
  Press(KeySectionEnd);
  CHECK(s_free->m_split == 61);
  Press(KeySectionEnd);
  CHECK(s_free->m_split == 62 && LeftNotes() == 11 && FreePlayState::s_undo.size() == 1);
  Press(KeySectionStart);
  CHECK(s_free->m_split == 61 && FreePlayState::s_undo.size() == 1);
  s_free->Undo();
  Frame();
  CHECK(s_free->m_split == 60 && LeftNotes() == 10 && FreePlayState::s_undo.empty());

  // Another part is another step
  Press(KeySectionEnd);
  s_free->m_selection_start = 3000000;
  s_free->m_selection_end = 4000000;
  Press(KeySectionEnd);
  CHECK(FreePlayState::s_undo.size() == 2 && s_free->m_position == 3000000);
  CHECK(t.SplitAt(3500000, 0) == 62 && t.SplitAt(5000000, 0) == 61);
  s_free->m_selection_start = s_free->m_selection_end = 0;

  // The keyboard ends somewhere
  for (int i = 0; i < 100; ++i)
    Press(KeySectionEnd);
  CHECK(s_free->m_split == 108);
  for (int i = 0; i < 100; ++i)
    Press(KeySectionStart);
  CHECK(s_free->m_split == 21);

  // Nothing while it's off
  Click(s_free->m_split_button);
  Press(KeySectionEnd);
  CHECK(s_free->m_split == 21);
  Click(s_free->m_split_button);

  // From now on, while recording
  t = tape;
  s_free->m_metronome.on = false;
  s_free->Seek(0);
  s_free->Record();
  s_free->m_mode = FreePlayState::Paused;
  s_free->m_position = 1000000;
  const size_t undo = FreePlayState::s_undo.size();
  Press(KeySectionStart);
  CHECK(s_free->m_split == 59 && s_free->m_recorded_splits.size() == 1 && FreePlayState::s_undo.size() == undo);
  s_free->Stop();
  CHECK(t.SplitAt(1500000, 0) == 60);  // nothing was played
}

static void TestSwap(const Tape &tape) {
  Tape &t = FreePlayState::s_tape;
  t = tape;
  FreePlayState::s_undo.clear();
  s_free->Seek(1500000);
  s_free->UpdateShownNotes();
  Frame();

  // Every note on the screen, white and black
  int swapped = 0;
  for (size_t i = 8; i < 18; ++i) {
    const TapeNote n = t.Notes()[i];
    TranslatedNote shown = TranslatedNote();
    for (const TranslatedNote &s : s_free->m_shown)
      if (s.start == n.start)
        shown = s;
    RightClickOn(shown);
    CHECK(t.Notes()[i].left != n.left);
    ++swapped;
    CHECK(FreePlayState::s_undo.size() == static_cast<size_t>(swapped) && !FreePlayState::s_saved);
  }
  CHECK(LeftNotes() == 10 - 2 + 8);
  Screenshot("freeplay-swapped");
  for (int i = 0; i < swapped; ++i)
    s_free->Undo();
  CHECK(LeftNotes() == 10);

  // Beside the notes, on the keys, with the split off and when recording
  const auto now = [&] { return FreePlayState::s_undo.size(); };
  TranslatedNote shown = TranslatedNote();
  for (const TranslatedNote &s : s_free->m_shown)
    if (s.start == 2500000)
      shown = s;
  RightClick(s_free->m_keyboard->KeyLeft(Layout::ScreenMarginX, 100) + 2, 200);
  RightClick(s_free->m_keyboard->KeyLeft(Layout::ScreenMarginX, 52) + 2, s_free->m_keyboard->KeysTop(0) + 3);
  CHECK(now() == 0);
  Click(s_free->m_split_button);
  RightClickOn(shown);
  CHECK(now() == 0);
  Click(s_free->m_split_button);
  s_free->Record();
  RightClickOn(shown);
  CHECK(now() == 0);
  s_free->Stop();

  // Two clicks, but not one, three, slow ones, or on two notes
  s_free->Seek(1500000);
  Frame();
  const auto sizes = s_free->m_keyboard->GetKeySizes();
  const auto click = [&](microseconds_t start) {
    for (const TranslatedNote &n : s_free->m_shown) {
      KeyboardDisplay::NoteBox box;
      if (n.start == start && s_free->m_keyboard->GetNoteBox(n, sizes, Layout::ScreenMarginX + sizes.x_offset, 0,
                                                             s_free->m_show_duration, s_free->m_position, box)) {
        Click(box.x + box.w / 2, box.y + box.h / 2);
        return;
      }
    }
    CHECK(false);
  };
  click(2500000);
  CHECK(now() == 0);
  click(2500000);
  CHECK(now() == 1);
  click(2500000);
  CHECK(now() == 1);
  s_free->m_since_click = 1000000;
  click(2500000);
  CHECK(now() == 1);
  click(2750000);
  click(2500000);
  CHECK(now() == 1);

  // It moves while playing
  s_free->m_since_click = 1000000;
  click(2500000);
  s_free->Seek(1600000);
  click(2500000);
  CHECK(now() == 2);

  // A button over the notes, pressed twice
  Click(s_free->m_split_button);
  Click(s_free->m_split_button);
  CHECK(now() == 2 && s_free->m_split_on);
  s_free->Undo();
  s_free->Undo();

  // Saved with its hand
  s_free->Seek(1500000);
  RightClickOn(shown);
  const string path = TestDir() + "/swapped.mid";
  CHECK(now() == 1 && t.Save(path, 100, 4, true));
  const Midi midi = Midi::ReadFromFile(path);
  CHECK(midi.Tracks()[1].Notes().size() == 13 && midi.Tracks()[2].Notes().size() == 11);

  // Until the split is moved there
  t.SetSplit(0, Tape::Forever, 60);
  s_free->UpdateShownNotes();
  CHECK(LeftNotes() == 10);
}

// Scores give both staves the name of their part
static void TestSameName() {
  const auto file = [](const string &right, const string &left) {
    const auto track = [](const string &name, char note) {
      string t = string("\0\xff\x03", 3) + static_cast<char>(name.size()) + name;
      t += string("\0\x90", 2) + note + string("\x50\x60\x80", 3) + note + string("\0\0\xff\x2f\0", 5);
      return string("MTrk\0\0\0", 7) + static_cast<char>(t.size()) + t;
    };
    const string path = TestDir() + "/names.mid";
    ofstream(path) << string("MThd\0\0\0\x06\0\x01\0\x02\0\x60", 14) << track(right, 72) << track(left, 48);
    return Midi::ReadFromFile(path);
  };

  for (const char *name : { "Piano, Right Hand", "LH", "Piano" }) {
    const Midi midi = file(name, name);
    CHECK(midi.Tracks()[0].Hand() == HandRight && midi.Tracks()[1].Hand() == HandLeft);
  }

  // Names that differ are believed, whichever is higher
  const Midi crossed = file("Left Hand", "Right Hand");
  CHECK(crossed.Tracks()[0].Hand() == HandLeft && crossed.Tracks()[1].Hand() == HandRight);
}

int main(int argc, char **argv) {
  StartGame(argc, argv);
  const Tape tape = MakeTape();
  const SharedState state = NewState();

  TestSave(tape);
  TestSameName();
  TestMidi();
  TestBundledSongs();
  TestTiles(state);
  TestStored(state);
  TestFreePlay(state, tape);
  TestShifting(state, tape);
  TestNudge(tape);
  TestSwap(tape);
  Finish();
}
