// Sheet music, made by a program that stands in for MuseScore

#include "AudioScan.h"
#include "Playability.h"
#include "SheetTracks.h"
#include "SongRemoval.h"
#include <csignal>
#include "harness.h"
#include "AudioSources.h"
#include "Versions.h"
#include "HandEdit.h"
#include "SongTrim.h"
#include "SongInstrument.h"
#include "SongFile.h"
#include "Notation.h"
#include "FilePicker.h"
#include "PhotoScan.h"
#include "Uploads.h"
#include "UploadsState.h"
#include "ScoreImport.h"
#include "SheetMusic.h"
#include "SheetPages.h"
#include "SheetView.h"
#include "TileIcons.h"
#include "Appearance.h"
#include <functional>
#include <set>
#include <dirent.h>
#include <random>
#include <sstream>
#include <sys/stat.h>

// What opens a file, as the game calls it, and replaced by the tests
#ifdef __APPLE__
const static string Opener = "open";
#else
const static string Opener = "xdg-open";
#endif

// How the audio helper is given a file the game holds open: through /proc on
// Linux, by where it is on macOS (somewhere in the folder of the test)
static string Held() {
#ifdef __APPLE__
  const string dir = TestDir();
  return dir.substr(0, dir.rfind('/') + 1);
#else
  return "/proc/";
#endif
}
#define Held Held()


using Notation::Staff;

static bool Near(double a, double b) { return fabs(a - b) < 1e-6; }

static vector<Staff> One(const vector<double> &starts, double length = 0.2) {
  Staff s;
  int note = 60;
  for (double t : starts)
    s.notes.push_back({ t, t + length, note++, 80 });
  return { s };
}

static bool SnapsTo(const vector<double> &played, const vector<double> &written) {
  vector<Staff> s = One(played);
  Notation::Snap(s);
  bool same = s[0].notes.size() == written.size();
  for (size_t i = 0; same && i < written.size(); ++i)
    same = Near(s[0].notes[i].start, written[i]) && s[0].notes[i].end > s[0].notes[i].start;
  return same;
}

static void TestSnap() {
  CHECK(SnapsTo({ 0.02, 0.27, 0.48, 0.77, 0.96 }, { 0, 0.25, 0.5, 0.75, 1 }));

  // Triplets between straight notes
  CHECK(SnapsTo({ 0.01, 0.52, 1.02, 1.32, 1.65, 1.98, 2.26 }, { 0, 0.5, 1, 4/3., 5/3., 2, 2.25 }));
  CHECK(SnapsTo({ 0, 1/6., 2/6., 3/6., 4/6., 5/6. }, { 0, 1/6., 2/6., 3/6., 4/6., 5/6. }));
  CHECK(SnapsTo({ 0, .125, .25, .375, .5, .625, .75, .875 }, { 0, .125, .25, .375, .5, .625, .75, .875 }));

  // Early for the next beat, whose division it then has
  CHECK(SnapsTo({ 0.95, 1.33, 1.67 }, { 1, 4/3., 5/3. }));

  // A repeated note isn't lost, and they don't overlap
  Staff s;
  s.notes = { { 0.0, 0.3, 60, 80 }, { 0.05, 0.4, 60, 80 }, { 1, 3, 62, 80 }, { 2, 2.5, 62, 80 } };
  vector<Staff> staves = { s };
  Notation::Snap(staves);
  const auto &n = staves[0].notes;
  REQUIRE(n.size() == 4);
  CHECK(n[0].start < n[1].start && n[0].end <= n[1].start && n[1].end > n[1].start);
  CHECK(Near(n[2].end, 2) && Near(n[3].start, 2));
}

static void TestKey() {
  const auto key = [](const vector<int> &scale) {
    Staff s;
    double t = 0;
    for (int n : scale)
      s.notes.push_back({ t, t + 1, n, 80 }), t += 1;
    return Notation::FindKey({ s });
  };
  const vector<int> major = { 0, 2, 4, 5, 7, 9, 11, 12, 7, 4, 0, 7, 0 }, minor = { 0, 2, 3, 5, 7, 8, 11, 12, 7, 3, 0, 7, 0 };
  const int sharps[12] = { 0, -5, 2, -3, 4, -1, 6, 1, -4, 3, -2, 5 };
  for (int tonic = 0; tonic < 12; ++tonic) {
    vector<int> a, b;
    for (int n : major) a.push_back(48 + tonic + n);
    for (int n : minor) b.push_back(48 + tonic + n);
    const Notation::Key ka = key(a), kb = key(b);
    CHECK(ka.sharps == sharps[tonic] && !ka.minor);
    CHECK(kb.sharps == sharps[(tonic + 3) % 12] && kb.minor);
  }
  CHECK(Notation::FindKey({}).sharps == 0);
}

static Tape Played(double jitter, int bpm, int played_bpm) {
  mt19937 random(7);
  Tape tape;
  vector<TapeNote> notes;
  const double beat = 60000000.0 / played_bpm;
  for (int i = 0; i < 32; ++i) {
    const double off = (static_cast<double>(random()) / random.max() - 0.5) * 2 * jitter;
    const microseconds_t start = max<microseconds_t>(0, static_cast<microseconds_t>(i * 0.5 * beat + off));
    notes.push_back({ start, start + static_cast<microseconds_t>(beat * 0.4), 48 + i % 24, 80, i % 24 < 12 });
  }
  tape.SetBpm(bpm);
  tape.Overwrite(0, static_cast<microseconds_t>(17 * beat), notes);
  return tape;
}

static void TestTape() {
  const Tape tape = Played(30000, 100, 100);
  const Notation::Score score = Notation::FromTape(tape, 3, true, "Title");
  REQUIRE(score.staves.size() == 2 && !score.free);
  CHECK(score.meters.size() == 1 && score.meters[0].beats == 3 && score.keys.size() == 1);
  CHECK(score.staves[0].name == "Right Hand" && score.staves[0].channel == score.staves[1].channel);

  size_t count = 0;
  for (const Staff &s : score.staves)
    for (const auto &n : s.notes) {
      ++count;
      CHECK(Near(n.start * 2, round(n.start * 2)));
    }
  CHECK(count == tape.Notes().size());

  // Without the metronome, or without listening to it
  CHECK(Notation::FromTape(Played(30000, 0, 100), 4, true, "").free);
  CHECK(Notation::FromTape(Played(30000, 100, 87), 4, true, "").free);

  // Another tempo, or none, for a part of it
  Tape t = tape;
  t.SetBpm(100);
  CHECK(t.Bpm() == 100);
  t.SetBpm(120);
  CHECK(t.Bpm() == 0);
  t.EraseBetween(0, t.Length() + 1);
  t.SetBpm(90);
  CHECK(t.Bpm() == 90);

  // Read again by the game's own reader
  istringstream in(Notation::ToMidi(score));
  const Midi midi = Midi::ReadFromStream(in);
  CHECK(midi.Notes().size() == count);
  // The last one has the tempo, and is made by the reader
  REQUIRE(midi.Tracks().size() == 4);
  CHECK(midi.Tracks()[1].Hand() == HandRight && midi.Tracks()[2].Hand() == HandLeft);

  const Notation::Score again = Notation::FromMidi(midi, "Title");
  CHECK(again.meters[0].beats == 3 && again.keys[0].sharps == score.keys[0].sharps && fabs(again.bpm - 100) < 0.1);
  CHECK(Notation::FromTape(Tape(), 4, true, "").Empty());

  Notation::Score named = score;
  named.title = "A & <B> $p\xFF";
  CHECK(Notation::ToStyle(named).find("<oddHeaderC>A &amp; &lt;B&gt; $$p\xEF\xBF\xBD</oddHeaderC>") != string::npos);
}

// No note of any song is lost, except for drums
static void TestSongs(const string &folder, int &songs) {
  DIR *dir = opendir(folder.c_str());
  REQUIRE(dir);
  while (const dirent *entry = readdir(dir)) {
    const string name = entry->d_name, path = folder + "/" + name;
    if (name[0] == '.')
      continue;
    if (MyMusic::IsDirectory(path)) {
      TestSongs(path, songs);
      continue;
    }
    if (!MyMusic::IsMidiName(name))
      continue;

    const Midi midi = Midi::ReadFromFile(path);
    size_t notes = 0, written = 0;
    for (const MidiTrack &t : midi.Tracks())
      notes += t.IsPercussion() ? 0 : t.Notes().size();

    const Notation::Score score = Notation::FromMidi(midi, name);
    for (const Staff &s : score.staves)
      written += s.notes.size();
    istringstream in(Notation::ToMidi(score));
    const bool same = notes == written && Midi::ReadFromStream(in).Notes().size() == written;
    if (!same)
      printf("%s: %zu notes, %zu written\n", path.c_str(), notes, written);
    CHECK(same);
    CHECK(!score.keys.empty() && !score.meters.empty() && score.meters[0].at == 0);
    ++songs;
  }
  closedir(dir);
}

static string Read(const string &path) {
  ifstream in(path);
  return string(istreambuf_iterator<char>(in), istreambuf_iterator<char>());
}

static void Program(const string &path, const string &text) {
  ofstream(path) << "#!/bin/sh\n" << text;
  chmod(path.c_str(), 0755);
}

static string s_muse, s_log, s_opened;

static bool Exists(const string &path) { return g_file_test(path.c_str(), G_FILE_TEST_EXISTS); }

static vector<string> Files(const string &folder) {
  vector<string> files;
  if (DIR *dir = opendir(folder.c_str())) {
    while (const dirent *entry = readdir(dir))
      if (entry->d_name[0] != '.')
        files.push_back(entry->d_name);
    closedir(dir);
  }
  return files;
}

static size_t Lines(const string &path) {
  const string text = Read(path);
  return count(text.begin(), text.end(), '\n');
}

// It isn't waited for by the game
static bool Opened(size_t times) {
  for (int i = 0; i < 100 && Lines(s_opened) < times; ++i)
    SDL_Delay(20);
  return Lines(s_opened) == times;
}

static void Wait() {
  for (int i = 0; i < 500 && SheetMusic::IsBusy(); ++i)
    SDL_Delay(20);
  CHECK(!SheetMusic::IsBusy());
}

static string Result() {
  Wait();
  string message;
  CHECK(SheetMusic::TakeMessage(message) && !SheetMusic::TakeMessage(message));
  return message;
}

static Notation::Score Simple(const string &title, int note) {
  Notation::Score score;
  score.title = title;
  score.meters.push_back({ 0, 4, 4 });
  score.staves = One({ 0, 1, 2 });
  score.staves[0].notes[0].note = note;
  return score;
}

static void Works() {
  Program(s_muse, "[ \"$1\" = --version ] && { echo Other line; echo MuseScore4 4.7.5; exit; }\n"
                  "echo \"$@\" >> '" + s_log + "'\n"
                  "[ -s \"$2\" ] && [ -s \"$6\" ] && [ -s \"$7\" ] && echo %PDF-1.4 > \"$4\"\n");
}

// Only the piano, unless others are wanted. Never what's hidden.
static void TestTracks() {
  const string path = Song(TEST_MUSIC "Band.mid");
  const Midi band = Midi::ReadFromFile(path);
  vector<Track::Properties> shown(band.Tracks().size());
  for (auto &p : shown)
    p.mode = Track::ModePlayedAutomatically;
  const auto names = [&](const vector<bool> &chosen) {
    string all;
    for (size_t i = 0; i < chosen.size(); ++i)
      if (chosen[i])
        all += STRING(i << " ");
    return all;
  };

  // The first one changes to the piano, and the drums are never written
  CHECK(names(SheetTracks::Choose(band, shown, false)) == "1 5 ");
  CHECK(names(SheetTracks::Choose(band, shown, true)) == "1 2 3 4 5 ");
  CHECK(SheetTracks::HasOthers(band) && Notation::FromMidi(band, "").staves.size() == 5);
  CHECK(Notation::FromMidi(band, "", SheetTracks::Choose(band, shown, false)).staves.size() == 2);

  vector<Track::Properties> some = shown;
  some[5].mode = Track::ModePlayedButHidden;
  some[2].mode = Track::ModeNotPlayed;
  CHECK(names(SheetTracks::Choose(band, some, false)) == "1 ");
  CHECK(names(SheetTracks::Choose(band, some, true)) == "1 3 4 ");
  // By itself, a piano has both staves, though it isn't the only track
  const Notation::Score one = Notation::FromMidi(band, "", SheetTracks::Choose(band, some, false));
  CHECK(one.staves.size() == 2 && one.staves[0].name == "Right Hand");

  // All hidden, it's still of something. Others aren't added for it.
  for (auto &p : some)
    p.mode = Track::ModePlayedButHidden;
  CHECK(names(SheetTracks::Choose(band, some, false)) == "1 5 ");

  // Both hands, with nothing to choose. One of them hidden.
  const Midi clementi = Midi::ReadFromFile(Song(Clementi));
  vector<Track::Properties> hands(clementi.Tracks().size());
  for (auto &p : hands)
    p.mode = Track::ModeLearning;
  CHECK(!SheetTracks::HasOthers(clementi));
  CHECK(Notation::FromMidi(clementi, "", SheetTracks::Choose(clementi, hands, false)).staves.size() == 2);
  for (size_t i = 0; i < hands.size(); ++i)
    if (clementi.Tracks()[i].Hand() == HandLeft)
      hands[i].mode = Track::ModePlayedButHidden;
  CHECK(Notation::FromMidi(clementi, "", SheetTracks::Choose(clementi, hands, false)).staves.size() == 1);

  // Without a piano, it's what there is
  istringstream flute(string("MThd\0\0\0\6\0\0\0\1\0\140MTrk\0\0\0\17\0\300\111\0\220\74\100\140\200\74\0\0\377\57\0", 37));
  const Midi other = Midi::ReadFromStream(flute);
  CHECK(!SheetTracks::HasOthers(other) && names(SheetTracks::Choose(other, vector<Track::Properties>(1), false)) == "0 ");

  // Chosen with the tracks, kept, and without changing the rest of the settings
  SharedState state = NewState();
  state.midi = new Midi(band);
  state.track_properties = TrackStore::Load(band, true);
  WriteSetting("sheet.ini", "[sheet]\non=true\nfull=true\n");
  Start(new TrackSelectionState(state));
  REQUIRE(Is<TrackSelectionState>());
  CHECK(Is<TrackSelectionState>()->m_sheet_shown && !SheetTracks::All());
  LeaveMouse();
  Screenshot("tracks-sheet");
  Click(Is<TrackSelectionState>()->m_sheet_button);
  CHECK(Is<TrackSelectionState>()->m_sheet_all && SheetTracks::All());
  Screenshot("tracks-sheet-all");
  CHECK(ReadSetting("sheet.ini").find("full=true") != string::npos);
  SheetView view;
  view.Load();
  CHECK(view.IsFull() && !view.IsOnly());
  // The last of the modes, so that it goes off and makes nothing
  view.m_mode = SheetView::Only;
  view.Toggle(band, state.track_properties);
  CHECK(!view.IsOn());

  // How it's shown, chosen for each song: the last choice is for songs with none
  SheetView::Choose(clementi, SheetView::Full);
  Start(new TrackSelectionState(state));
  TrackSelectionState *tracks = Is<TrackSelectionState>();
  REQUIRE(tracks);
  // Off for this one, by the toggle above, though Full was chosen since
  CHECK(tracks->m_sheet_row && tracks->m_sheet_mode == SheetView::Off);
  const ButtonState last = tracks->m_sheet_modes[SheetView::ModeCount - 1];
  CHECK(tracks->m_sheet_button.x > last.x + last.w && tracks->m_sheet_button.y == last.y);
  CHECK(tracks->m_track_tiles[0].GetY() > last.y + last.h);
  Click(tracks->m_sheet_modes[SheetView::Only]);
  CHECK(tracks->m_sheet_mode == SheetView::Only && SheetView::Chosen(band) == SheetView::Only);
  LeaveMouse();
  Screenshot("tracks-sheet-only");
  Click(tracks->m_sheet_modes[SheetView::Off]);
  CHECK(SheetView::Chosen(band) == SheetView::Off && SheetView::Chosen(clementi) == SheetView::Full);
  SheetView::Choose(clementi, SheetView::Above);
  CHECK(SheetView::Chosen(band) == SheetView::Off && SheetView::Chosen(clementi) == SheetView::Above);
  // Another song, never chosen for, has the last choice
  CHECK(SheetView::Chosen(other) == SheetView::Above);
  view.Load(band);
  CHECK(!view.IsOn());
  view.Load(clementi);
  CHECK(view.GetMode() == SheetView::Above);
  // F7 while playing is kept for the song too. From the last mode, so that
  // it goes off and makes nothing.
  SheetView::Choose(band, SheetView::Above);
  SheetView::Choose(clementi, SheetView::Only);
  view.Load(clementi);
  view.Toggle(clementi, hands);
  CHECK(SheetView::Chosen(clementi) == SheetView::Off && SheetView::Chosen(band) == SheetView::Above);
  CHECK(SheetTracks::All());
  Start(new TrackSelectionState(state));
  Click(Is<TrackSelectionState>()->m_sheet_button);
  CHECK(!SheetTracks::All());
  RemoveSetting("sheet.ini");

  // Not if there's nothing to choose
  state.midi = new Midi(clementi);
  state.track_properties = hands;
  Start(new TrackSelectionState(state));
  CHECK(!Is<TrackSelectionState>()->m_sheet_shown);
}

static void TestMake() {
  const string folder = SheetMusic::Folder();
  REQUIRE(folder.find(getenv("HOME")) == 0);

  CHECK(SheetMusic::Make(Notation::Score()) == "There are no notes to write");
  CHECK(!SheetMusic::IsBusy());

  SheetMusic::Make(Simple("A/B", 60));
  CHECK(Result() == "Opened A-B.pdf");
  CHECK(Exists(folder + "/A-B.pdf") && Lines(s_log) == 1 && Opened(1));
  CHECK(!Exists(folder + "/Working"));

  // The same notes are only opened, others never replace them
  SheetMusic::Make(Simple("A/B", 60));
  CHECK(Result() == "Opened A-B.pdf" && Lines(s_log) == 1 && Opened(2));
  SheetMusic::Make(Simple("A/B", 72));
  CHECK(Result() == "Opened A-B (2).pdf" && Lines(s_log) == 2);

  // Removed by the user
  remove((folder + "/A-B.pdf").c_str());
  SheetMusic::Make(Simple("A/B", 60));
  CHECK(Result() == "Opened A-B.pdf" && Lines(s_log) == 3);

  Notation::Score free = Simple("Free", 60);
  free.free = true;
  SheetMusic::Make(free);
  CHECK(Result().find("check the rhythm") != string::npos);

  Program(s_muse, "exit 40\n");
  SheetMusic::Make(Simple("Bad", 60));
  CHECK(Result() == "MuseScore couldn't make the sheet music");
  Program(s_muse, "echo nothing > \"$4\"\n");
  SheetMusic::Make(Simple("Bad", 60));
  CHECK(Result() == "MuseScore couldn't make the sheet music");
  CHECK(!Exists(folder + "/Bad.pdf") && !Exists(folder + "/Working"));

  // One at a time
  Program(s_muse, "sleep 0.5\nexit 1\n");
  SheetMusic::Make(Simple("Slow", 60));
  CHECK(SheetMusic::IsBusy());
  CHECK(SheetMusic::Make(Simple("Other", 60)) == "Still making other sheet music");
  Result();
  Works();

  // The viewer may stay open, and the game goes on
  Program(TestDir() + "/" + Opener, "sleep 2\necho closed >> '" + s_opened + "-viewer'\n");
  const auto shown = chrono::steady_clock::now();
  SheetMusic::Make(Simple("Viewer", 60));
  CHECK(Result() == "Opened Viewer.pdf" && chrono::steady_clock::now() - shown < chrono::milliseconds(1500));
  SDL_Delay(2500);
  CHECK(Exists(s_opened + "-viewer"));

  // A program that hangs is ended
  Program(s_muse + "-hangs", "sleep 60\n");
  const auto start = chrono::steady_clock::now();
  CHECK(!SheetMusic::Run({ s_muse + "-hangs" }, 1, 0));
  CHECK(chrono::steady_clock::now() - start < chrono::seconds(5));
  CHECK(SheetMusic::IsVersion4("x\nMuseScore4 4.7.5\n") && !SheetMusic::IsVersion4("MuseScore3 3.2.3\n"));
  CHECK(!SheetMusic::IsVersion4("MuseScore 2.3.2") && !SheetMusic::IsVersion4(""));
}

static void TestFreePlay() {
  Start(new FreePlayState(NewState()));
  FreePlayState *play = Is<FreePlayState>();
  REQUIRE(play);
  CHECK(play->HasSheet() && !play->CanMakeSheet());

  // The tempo it was recorded to, whatever it is changed to later
  play->m_metronome.on = true;
  play->m_metronome.bpm = 120;
  play->m_metronome.beats = 4;
  play->Record();
  CHECK(!play->HasSheet());
  while (play->m_mode != FreePlayState::Recording)
    play->Advance(10000);
  for (int i = 0; i < 8; ++i) {
    play->NotePressed(60 + i, 80);
    for (int j = 0; j < 50; ++j)
      play->Advance(10000);
    play->NoteReleased(60 + i);
  }
  play->Stop();
  CHECK(FreePlayState::s_tape.Bpm() == 120);
  play->m_metronome.bpm = 77;
  CHECK(!Notation::FromTape(FreePlayState::s_tape, 4, true, "").free);

  const size_t notes = FreePlayState::s_tape.Notes().size(), undo = FreePlayState::s_undo.size();
  const bool saved = FreePlayState::s_saved;
  LeaveMouse();
  Screenshot("freeplay-sheet");
  CHECK(play->m_sheet.x > play->m_back.x + play->m_back.w && play->m_sheet.x + play->m_sheet.w < play->m_split_button.x);
  Click(play->m_sheet);
  Wait();
  Frame();
  CHECK(play->m_message == "Opened Free Play.pdf");
  CHECK(FreePlayState::s_tape.Notes().size() == notes && FreePlayState::s_undo.size() == undo && FreePlayState::s_saved == saved);
}

static void TestLibrary() {
  Start(new SongLibState(NewState()));
  SongLibState *library = Is<SongLibState>();
  REQUIRE(library);
  library->OpenFolder(Song("Classical"));
  Frame();
  LeaveMouse();
  Screenshot("library-sheet");

  for (auto &t : library->m_song_tiles) {
    if (!t.IsVisible() || t.IsDir())
      continue;
    const string name = FileSelector::TrimFilename(t.GetPath());
    const ButtonState b = t.ButtonSheet();
    Click(t.GetX() + b.x + b.w / 2, t.GetY() + b.y + b.h / 2);
    REQUIRE(Is<SongLibState>() == library);
    Wait();
    Frame();
    CHECK(library->m_message.find("Opened " + name + ".pdf") == 0);
    Screenshot("library-sheet-made");
    break;
  }

  // A step of the wheel only counts once
  state_manager->MouseWheel(3);
  Frame();
  CHECK(state_manager->m_mouse.wheel == 0);

  // The folder isn't one of songs
  library->OpenFolder(MyMusic::Path());
  for (const auto &t : library->m_song_tiles)
    CHECK(t.GetPath().find("Sheet Music") == string::npos);
}

// Two lines on the first page and one on the second, of 2 measures each.
// All in points of 1/12, like MuseScore does it.
static string Measures(const vector<int> &times) {
  string xml = "<?xml version=\"1.0\"?><score><elements>";
  for (int i = 0; i < 6; ++i)
    xml += STRING("<element id=\"" << i << "\" x=\"" << (100 + i % 2 * 300) * 12 << "\" y=\"" << (i / 2 % 2 * 300 + 200) * 12
                  << "\" sx=\"" << 300 * 12 << "\" sy=\"" << 100 * 12 << "\" page=\"" << i / 4 << "\"></element>");
  xml += "</elements><events>";
  for (size_t i = 0; i < times.size(); ++i)
    xml += STRING("<event elid=\"" << i << "\" position=\"" << times[i] << "\"></event>");
  return xml + "</events></score>";
}

static void WritePage(const string &path) {
  SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 800, 700, 32, SDL_PIXELFORMAT_RGBA32);
  SDL_FillRect(s, 0, SDL_MapRGBA(s->format, 255, 255, 255, 0));
  for (int line = 0; line < 2; ++line)
    for (int i = 0; i < 5; ++i) {
      SDL_Rect r = { 100, 200 + line * 300 + i * 25, 600, 2 };
      SDL_FillRect(s, &r, SDL_MapRGBA(s->format, 0, 0, 0, 255));
    }

  // A note above the first line, and a title far above it
  SDL_Rect note = { 150, 180, 10, 10 }, title = { 300, 100, 200, 20 };
  SDL_FillRect(s, &note, SDL_MapRGBA(s->format, 0, 0, 0, 255));
  SDL_FillRect(s, &title, SDL_MapRGBA(s->format, 0, 0, 0, 255));
  REQUIRE(IMG_SavePNG(s, path.c_str()) == 0);
  SDL_FreeSurface(s);
}

static void TestMeasures() {
  SheetPages p;
  // Rounded to milliseconds: beats of 120 BPM
  REQUIRE(p.ReadMeasures(Measures({ 0, 1501, 2999, 4500, 5250, 6000 }), 120));
  REQUIRE(p.measures.size() == 6 && p.lines.size() == 3);
  const double beats[] = { 0, 3, 6, 9, 10.5, 12 };
  for (int i = 0; i < 6; ++i)
    CHECK(Near(p.measures[i].beat, beats[i]) && p.measures[i].line == i / 2);
  CHECK(p.lines[1].page == 0 && p.lines[2].page == 1 && p.measures[3].x == 400 && p.measures[3].w == 300);

  CHECK(!p.ReadMeasures("", 120) && !p.ReadMeasures("<score>", 120) && !p.ReadMeasures("<score></score>", 120));
  CHECK(!p.ReadMeasures(Measures({ 0, 1, 2, 3, 4, 5, 6 }), 120));
  CHECK(!p.ReadMeasures(Measures({ 0, 2000, 1000 }), 120));
}

// Tempos of the song itself, which change
static void TestTimes() {
  Notation::Score score = Simple("", 60);
  string file = Notation::ToMidi(score);
  const string tempo("\x00\xFF\x51\x03\x07\xA1\x20", 7);
  const size_t at = file.find(tempo);
  REQUIRE(at != string::npos);

  // After two beats, twice as slow
  const string slower("\x87\x40\xFF\x51\x03\x0F\x42\x40", 8);
  const size_t end = file.find(string("\x00\xFF\x2F\x00", 4), at);
  file.insert(end, slower);
  file[21] = static_cast<char>(file[21] + slower.size());
  istringstream in(file);
  const Midi midi = Midi::ReadFromStream(in);
  CHECK(midi.TimeOfBeat(0) == 0 && midi.TimeOfBeat(1) == 500000 && midi.TimeOfBeat(2) == 1000000);
  CHECK(midi.TimeOfBeat(3) == 2000000 && midi.TimeOfBeat(4.5) == 3500000);

  // Whatever song it is, its notes are there too
  const Midi song = Midi::ReadFromFile(Song(Sonatina));
  for (const MidiTrack &t : song.Tracks())
    for (const ::Note &n : t.Notes()) {
      const microseconds_t time = song.TimeOfBeat(static_cast<double>(n.start) / song.PulsesPerBeat());
      CHECK(any_of(song.Notes().begin(), song.Notes().end(), [&](const TranslatedNote &o) {
        return o.note_id == n.note_id && o.start == time;
      }));
    }
}

static PlayingState *s_play;

static void Step(int microseconds = 16000) {
  s_play->m_last_delta_microseconds = microseconds;
  s_play->m_state_microseconds += microseconds;
  state_manager->m_inside_update = true;
  s_play->Update();
  state_manager->m_inside_update = false;
  state_manager->m_key_presses = 0;
  state_manager->m_mouse.wheel = 0;
  state_manager->m_mouse.newPress = state_manager->m_mouse.released = MouseButtons();
}

static void OpenPlaying(const string &song) {
  SharedState state = NewState();
  state.midi = new Midi(Midi::ReadFromFile(Song(song)));
  state.track_properties = TrackStore::Load(*state.midi, false);
  s_play = new PlayingState(state);
  s_play->m_manager = state_manager;
  s_play->Init();
  state_manager->m_current_state = s_play;
  Step();
  Step();
}

static void Ready() {
  for (int i = 0; i < 500 && !s_play->m_sheet.m_job->IsDone(); ++i)
    SDL_Delay(20);
  REQUIRE(s_play->m_sheet.m_job->IsDone());
  Step();
}

static double Line() { return s_play->m_sheet.m_line; }

// It takes the place of the notes, and the keys stay where they are without it
static void TestFull(int total, const SheetPages &pages) {
  const KeyboardDisplay whole(s_play->m_state.keyboard, state_manager->GetStateWidth() - Layout::ScreenMarginX*2, total);
  CHECK(s_play->isSheetFull() && s_play->m_notes_top == 0 && s_play->m_keyboard->m_height == total);
  CHECK(s_play->m_keyboard->KeysTop(0) == whole.KeysTop(0));
  CHECK(50 + s_play->m_sheet.Height() + 26 <= whole.KeysTop(0) - 4 && s_play->m_sheet.Height() > (whole.KeysTop(0) - 50) * 8 / 10);

  s_play->m_state.midi->GoTo(s_play->m_sheet.m_starts[0] + 1000);
  Step();
  LeaveMouse();
  Screenshot("playing-full");

  // Scrolling only works while paused, and doesn't move the song
  state_manager->MouseWheel(-1);
  state_manager->KeyPress(KeyDown);
  const microseconds_t shown = s_play->m_show_duration;
  Step();
  CHECK(!s_play->m_sheet.IsScrolled() && s_play->m_show_duration > shown);

  s_play->m_paused = true;
  Step();
  const microseconds_t at = s_play->m_state.midi->GetSongPositionInMicroseconds(), zoom = s_play->m_show_duration;
  const double last = s_play->m_sheet.LastTop();
  REQUIRE(last >= 1 || pages.lines.size() <= 2 || s_play->m_sheet.Place().rows == 3);
  state_manager->MouseWheel(-1);
  Step();
  CHECK(s_play->m_sheet.IsScrolled() && Near(Line(), min(1.0, last)));
  state_manager->MouseWheel(-50);
  Step();
  CHECK(Near(Line(), last));
  state_manager->MouseWheel(50);
  Step();
  CHECK(Near(Line(), 0));
  state_manager->KeyPress(KeyDown);
  Step();
  CHECK(Near(Line(), min(1.0, last)) && s_play->m_show_duration == zoom);
  state_manager->KeyPress(KeyUp);
  Step();
  CHECK(Near(Line(), 0));

  // Dragged up, what's below comes
  state_manager->MouseMove(400, 150); Step();
  state_manager->MousePress(MouseLeft); Step();
  state_manager->MouseMove(400, 120); Step();
  CHECK(Near(Line(), min(last, 30.0 / s_play->m_sheet.Place().row)));
  state_manager->MouseRelease(MouseLeft); Step();
  const double dragged = Line();
  state_manager->MouseMove(400, 60); Step();
  CHECK(Near(Line(), dragged));
  CHECK(s_play->m_state.midi->GetSongPositionInMicroseconds() == at);
  Screenshot("playing-full-paused");

  // A drag from somewhere else isn't for it
  state_manager->MouseMove(400, total - 20); Step();
  state_manager->MousePress(MouseLeft); Step();
  state_manager->MouseMove(400, 100); Step();
  CHECK(Near(Line(), dragged));
  state_manager->MouseRelease(MouseLeft); Step();

  // Going somewhere else, or on, follows the song again
  s_play->m_sheet.Scroll(1);
  s_play->m_state.midi->GoTo(s_play->m_sheet.m_starts[1] + 1000);
  for (int i = 0; i < 30; ++i)
    Step();
  CHECK(!s_play->m_sheet.IsScrolled() && Near(Line(), 0));
  s_play->m_sheet.Scroll(1);
  s_play->m_paused = false;
  for (int i = 0; i < 30; ++i)
    Step();
  CHECK(!s_play->m_sheet.IsScrolled() && Near(Line(), pages.measures[s_play->m_sheet.m_measure].line));
  state_manager->MouseMove(300, 300); Step();
  state_manager->MouseMove(310, 300); Step();
}

static void Look() {
  SheetMusic::SearchAgain();
  for (int i = 0; i < 300 && SheetMusic::IsSearching(); ++i)
    SDL_Delay(20);
}

// Without MuseScore nothing is in the way, but who asks is told why
static void TestMissing() {
  RemoveSetting("sheet.ini");
  SheetMusic::Forget();
  remove(s_muse.c_str());
  Look();
  CHECK(!SheetMusic::Available() && SheetMusic::Status() == "MuseScore 4 wasn't found.");

  // What was made before, or came from another device, is still shown
  OpenPlaying(Clementi);
  CHECK(s_play->m_sheet_bundled);
  const string sheets = string(g_get_user_cache_dir()) + "/linthesia/sheets";
  CHECK(system(("rm -rf '" + sheets + "'").c_str()) == 0);
  OpenPlaying(Clementi);
  state_manager->MouseMove(300, 300); Step();
  state_manager->MouseMove(310, 300); Step();
  CHECK(s_play->m_sheet_message == 0 && s_play->m_repeat_button.x == Layout::ScreenMarginX + 176);

  state_manager->KeyPress(KeySheet);
  Step();
  CHECK(s_play->m_sheet_message > 0);
  while (SheetMusic::IsSearching())
    SDL_Delay(20);
  Step();
  Screenshot("playing-no-musescore");
  CHECK(!s_play->m_sheet.IsOn() && s_play->m_sheet_message > 0);
  for (int i = 0; i < 400; ++i)
    Step();
  CHECK(s_play->m_sheet_message == 0);

  // Too old, unknown, and turned off
  Program(s_muse, "echo MuseScore3 3.2.3\n");
  Look();
  CHECK(!SheetMusic::Available() && SheetMusic::Status() == "MuseScore 3.2.3 was found, but version 4 is needed.");
  Program(s_muse, "exit 1\n");
  Look();
  CHECK(!SheetMusic::Available() && SheetMusic::Status().find("not which version") != string::npos);
  setenv("LINTHESIA_MUSESCORE", "", 1);
  Look();
  CHECK(!SheetMusic::Available() && SheetMusic::Status().find("turned off") != string::npos);
  setenv("LINTHESIA_MUSESCORE", s_muse.c_str(), 1);

  // Help says so, and finds it once it's there
  Works();
  Start(new HelpState(NewState()));
  REQUIRE(Is<HelpState>());
  for (int i = 0; i < 300 && SheetMusic::IsSearching(); ++i)
    SDL_Delay(20);
  CHECK(SheetMusic::Available() && SheetMusic::Status() == "MuseScore 4.7.5 was found.");
  Click(Is<HelpState>()->m_tabs[5]);
  Screenshot("help-sheet");

  // Installed while a song is played: asking for it again is enough
  SheetMusic::Forget();
  OpenPlaying(Clementi);
  CHECK(!s_play->m_sheet.IsOn());
  state_manager->KeyPress(KeySheet);
  Step();
  for (int i = 0; i < 300 && SheetMusic::IsSearching(); ++i)
    SDL_Delay(20);
  Step();
  CHECK(s_play->m_sheet.IsOn() && s_play->m_sheet_message == 0);
}

static bool Lit(int note) { return s_play->m_keyboard->m_active_keys.count(MidiEvent::NoteName(note)) > 0; }

// In the middle of it, as it's drawn
static pair<int, int> Where(size_t measure) {
  const SheetView &v = s_play->m_sheet;
  const SheetPages::Measure &m = v.m_job->Pages().measures[measure];
  const SheetPages::Line &l = v.m_job->Pages().lines[m.line];
  const auto place = v.Place();
  const int left = Layout::ScreenMarginX + static_cast<int>((v.m_w - (l.right - l.left) * place.scale) / 2);
  return make_pair(left + static_cast<int>((m.x + m.w / 2 - l.left) * place.scale),
                   50 + static_cast<int>((m.line - min(v.LastTop(), v.m_line) + 0.5) * place.row));
}

static void ClickMeasure(size_t measure) {
  const auto at = Where(measure);
  state_manager->MouseMove(at.first, at.second); Step();
  state_manager->MousePress(MouseLeft); Step();
  state_manager->MouseMove(at.first + 2, at.second + 2); Step();
  state_manager->MouseRelease(MouseLeft); Step();
}

static void DragOver(size_t from, size_t to, bool release = true) {
  const auto a = Where(from), b = Where(to);
  state_manager->MouseMove(a.first, a.second); Step();
  state_manager->MousePress(MouseLeft); Step();
  state_manager->MouseMove(a.first + 20, a.second); Step();
  state_manager->MouseMove(b.first, b.second); Step();
  if (release) {
    state_manager->MouseRelease(MouseLeft); Step();
  }
}

// Measures of 3 beats, while the bars of the game always have 4
static void TestSelect() {
  SheetView &v = s_play->m_sheet;
  const Midi &midi = *s_play->m_state.midi;
  const vector<microseconds_t> starts = v.m_starts;
  for (size_t i = 0; i < 6; ++i)
    v.m_starts[i] = midi.TimeOfBeat(3 * i);
  const Section &section = s_play->m_state.section;
  s_play->m_paused = true;
  v.Scroll(-10);
  Step();

  // Shown while it's chosen, on the progress bar too
  DragOver(0, 1, false);
  microseconds_t from = 0, to = 0;
  CHECK(s_play->m_sheet_selecting && !section.active && s_play->shownSection(from, to));
  CHECK(from == v.Start(0) && to == v.Start(2) && v.IsSelected(0) && v.IsSelected(1) && !v.IsSelected(2));
  Screenshot("playing-selecting");
  state_manager->KeyPress(KeyEscape); Step();
  CHECK(!s_play->m_sheet_selecting && !section.active && !state_manager->m_next_state);
  state_manager->MouseRelease(MouseLeft); Step();
  CHECK(!section.active);

  const double line = Line();
  DragOver(1, 3);
  REQUIRE(section.active);
  CHECK(section.measures == 3 && s_play->sectionStart() == midi.TimeOfBeat(3) && s_play->sectionEnd() == midi.TimeOfBeat(12));
  CHECK(s_play->m_paused && Near(Line(), line));
  Screenshot("playing-selected");
  const auto inside = [&] {
    bool all = !s_play->m_notes.empty();
    for (const auto &n : s_play->m_notes)
      all &= (n.start >= s_play->sectionStart() && n.start < s_play->sectionEnd());
    return all;
  };
  CHECK(inside());
  CHECK(midi.GetSongPositionInMicroseconds() < section.start && midi.GetSongPositionInMicroseconds() > section.start - 2100000);

  // Plays only that, again and again
  s_play->m_state.section.repeat = true;
  s_play->m_paused = false;
  int jumps = 0;
  microseconds_t last = midi.GetSongPositionInMicroseconds(), highest = 0;
  for (int i = 0; i < 2000; ++i) {
    Step();
    const microseconds_t now = midi.GetSongPositionInMicroseconds();
    jumps += (now < last);
    last = now;
    highest = max(highest, now);
  }
  CHECK(jumps >= 2 && highest < section.end + 200000 && highest >= section.end);
  s_play->m_paused = true;
  Step();

  // Backwards, and a single one
  s_play->clearSection();
  v.Scroll(-10);
  Step();
  DragOver(3, 0);
  CHECK(section.measures == 4 && section.start == midi.TimeOfBeat(0) && section.end == midi.TimeOfBeat(12));
  v.Scroll(-10);
  Step();
  const auto at = Where(1);
  state_manager->MouseMove(at.first, at.second); Step();
  state_manager->MousePress(MouseLeft); Step();
  state_manager->MouseMove(at.first + 10, at.second); Step();
  state_manager->MouseRelease(MouseLeft); Step();
  CHECK(section.measures == 1 && section.start == midi.TimeOfBeat(3) && section.end == midi.TimeOfBeat(6));

  // Remembered exactly, and by bars again if those are chosen
  s_play->setRemember(true);
  Section loaded = SectionStore::Load(s_play->m_song_id);
  CHECK(loaded.active && loaded.measures == 1 && loaded.start == section.start && loaded.end == section.end);
  s_play->selectSection(1, 2);
  CHECK(section.measures == 0 && s_play->sectionStart() == s_play->barStart(1) && s_play->sectionEnd() == s_play->barEnd(2));
  loaded = SectionStore::Load(s_play->m_song_id);
  CHECK(loaded.active && loaded.measures == 0 && loaded.first == 1 && loaded.last == 2);

  // Not of this song
  Section bad = section;
  bad.measures = 2;
  bad.start = 1;
  bad.end = 999999999999LL;
  SectionStore::Save(s_play->m_song_id, bad);
  s_play->m_state.section.profile = -1;
  s_play->ResetSong();
  CHECK(section.active && section.measures == 0);
  s_play->setRemember(false);

  // Also the last one, up to the end of the song
  v.Scroll(10);
  Step();
  DragOver(4, 5);
  CHECK(section.measures == 2 && section.end == s_play->barEnd(s_play->m_bars.size() - 1));

  // A right click, only over the sheet
  state_manager->MouseMove(100, 20); Step();
  state_manager->MousePress(MouseRight); Step();
  state_manager->MouseRelease(MouseRight); Step();
  CHECK(section.active);
  const auto middle = Where(4);
  state_manager->MouseMove(middle.first, middle.second); Step();
  state_manager->MousePress(MouseRight); Step();
  state_manager->MouseRelease(MouseRight); Step();
  CHECK(!section.active && !v.IsSelected(4));
  v.m_starts = starts;
}

static void TestClick() {
  const Midi &midi = *s_play->m_state.midi;
  const auto position = [&] { return midi.GetSongPositionInMicroseconds(); };
  for (int full = 0; full < 2; ++full) {
    while (s_play->m_sheet.IsFull() != full || !s_play->m_sheet.IsOn()) {
      state_manager->KeyPress(KeySheet);
      Step();
    }
    s_play->m_paused = false;
    s_play->clearSection();
    midi.Notes();
    s_play->m_state.midi->GoTo(0);
    Step();

    // Only while paused
    const microseconds_t playing = position();
    ClickMeasure(1);
    CHECK(position() > playing && position() < playing + 1000000);
    s_play->m_paused = true;
    Step();

    for (size_t i : { 0, 1, 2, 3, 4, 5, 0 }) {
      // Where it can be seen
      s_play->m_sheet.Scroll(s_play->m_sheet.m_job->Pages().measures[i].line - Line());
      const double line = Line();
      Step();
      const auto at = Where(i);
      CHECK(s_play->m_sheet.MeasureFrom(at.first - Layout::ScreenMarginX, at.second - 50) == static_cast<int>(i));
      ClickMeasure(i);
      CHECK(position() == s_play->m_sheet.Start(i) - 1 && s_play->m_sheet.m_measure == i);
      CHECK(Near(Line(), line) && s_play->m_paused);

      // The first keys of it, and no others
      set<string> first;
      microseconds_t start = -1;
      for (const auto &n : midi.Notes())
        if (n.start > position() && (start < 0 || n.start == start)) {
          start = n.start;
          first.insert(MidiEvent::NoteName(n.note_id));
        }
      set<string> lit;
      for (const auto &k : s_play->m_keyboard->m_active_keys)
        lit.insert(k.first);
      CHECK(lit == first && !first.empty());
      if (i == 3)
        Screenshot(full ? "playing-click-full" : "playing-click");
    }

    // Beside the lines, and where a drag ends
    const microseconds_t before = position();
    CHECK(s_play->m_sheet.MeasureFrom(0, 30) == -1 || s_play->m_sheet.MeasureFrom(0, 30) == 0);
    CHECK(s_play->m_sheet.MeasureFrom(-1, 30) == -1 && s_play->m_sheet.MeasureFrom(30, -1) == -1);
    CHECK(s_play->m_sheet.MeasureFrom(30, 5000) == -1 && s_play->m_sheet.MeasureFrom(5000, 30) == -1);
    const auto at = Where(1);
    state_manager->MouseMove(at.first, at.second); Step();
    state_manager->MousePress(MouseLeft); Step();
    state_manager->MouseMove(at.first, at.second - 20); Step();
    state_manager->MouseMove(at.first, at.second); Step();
    state_manager->MouseRelease(MouseLeft); Step();
    CHECK(position() == before);

    // Goes on from there, with its first notes
    ClickMeasure(1);
    s_play->m_paused = false;
    Step(1);
    CHECK(position() >= s_play->m_sheet.Start(1) - 1 && position() <= s_play->m_sheet.Start(1));
    Step();
    bool heard = false;
    for (const auto &n : midi.Notes())
      heard |= (n.start >= s_play->m_sheet.Start(1) && n.start <= position() && Lit(n.note_id));
    CHECK(heard);

    // Only inside of the section, if there is one
    s_play->m_paused = true;
    s_play->selectSection(1, 2);
    s_play->m_paused = true;
    Step();
    const microseconds_t inside = position();
    s_play->m_sheet.Scroll(10);
    Step();
    ClickMeasure(5);
    CHECK(position() == inside && s_play->m_sheet_notice > 0);
    s_play->m_sheet.Scroll(-10);
    Step();
    ClickMeasure(2);
    CHECK(position() == s_play->m_sheet.Start(2) - 1 && s_play->m_sheet_notice == 0 && s_play->m_state.section.active);
    s_play->clearSection();
  }

  TestSelect();

  // What is skipped isn't missed, though there's someone to play it
  for (auto &p : s_play->m_state.track_properties)
    p.mode = Track::ModeYouPlay, p.is_retry_on = true;
  s_play->m_state.midi->GoTo(0);
  s_play->m_notes = midi.Notes();
  s_play->SetupNoteState();
  s_play->m_sheet.Scroll(10);
  s_play->m_paused = true;
  Step();
  ClickMeasure(5);
  size_t skipped = 0;
  for (const auto &n : s_play->m_notes)
    skipped += (n.state == UserPlayable && n.start < position());
  CHECK(skipped == 0 && !s_play->m_should_retry && s_play->m_state.stats.notes_user_could_have_played == 0);
  CHECK(any_of(s_play->m_notes.begin(), s_play->m_notes.end(), [&](const TranslatedNote &n) {
    return n.state == UserPlayable && n.start == s_play->m_sheet.Start(5);
  }));

  // Hidden tracks don't light their keys
  for (auto &p : s_play->m_state.track_properties)
    p.mode = Track::ModePlayedButHidden;
  ClickMeasure(5);
  CHECK(s_play->m_keyboard->m_active_keys.empty());
}

// Sheet music that came with the game is shown without MuseScore, but only
// for the tracks it was made for
static void TestBundled() {
  const string dir = TestDir(), log = dir + "/jobs", sheets = dir + "/sheets";
  remove(log.c_str());
  WritePage(dir + "/page.png");
  ofstream(dir + "/measures") << Measures({ 0, 1500, 3000, 4500, 6000, 7500 });
  const string list = "job=$(eval echo \\${$#}); out=${job%/*}\n";
  Program(s_muse, "echo x >> '" + log + "'; " + list + "cp '" + dir + "/page.png' \"$out/page-1.png\"; cp '" + dir + "/page.png' \"$out/page-2.png\"; cp '" +
                  dir + "/measures' \"$out/measures.mpos\"\n");

  // As make sheets makes them: for the tracks the song starts with
  const Midi clementi = Midi::ReadFromFile(Song(Clementi));
  const vector<Track::Properties> tracks = TrackStore::Load(clementi, false);
  const Notation::Score score = SheetView::ScoreOf(clementi, tracks);
  REQUIRE(SheetJob::Bundle(score, sheets));
  CHECK(Lines(log) == 1 && Exists(sheets + "/" + SheetJob::Key(score) + "/page-1.png"));
  CHECK(SheetJob::Bundle(score, sheets) && Lines(log) == 1);
  CHECK(!SheetJob::IsBundled(score));
  setenv("LINTHESIA_SHEETS", sheets.c_str(), 1);
  CHECK(SheetJob::IsBundled(score) && SheetView::IsBundled(clementi, tracks));

  // Without MuseScore
  setenv("LINTHESIA_MUSESCORE", "", 1);
  SheetMusic::Forget();
  RemoveSetting("sheet.ini");
  OpenPlaying(Clementi);
  CHECK(s_play->m_sheet_bundled && s_play->hasSheets() && !SheetMusic::Available());
  state_manager->KeyPress(KeySheet);
  Step();
  REQUIRE(s_play->m_sheet.IsOn());
  Ready();
  CHECK(s_play->m_sheet.IsShown() && Lines(log) == 1);
  LeaveMouse();
  Screenshot("playing-sheet-bundled");

  // Other tracks have none, and it says why
  vector<Track::Properties> hidden = tracks;
  for (size_t i = 0; i < hidden.size(); ++i)
    if (clementi.Tracks()[i].Hand() == HandLeft)
      hidden[i].mode = Track::ModePlayedButHidden;
  CHECK(!SheetView::IsBundled(clementi, hidden));
  SheetView view;
  view.m_mode = SheetView::Above;
  view.Open(clementi, hidden);
  for (int i = 0; i < 250 && !view.m_job->IsDone(); ++i)
    SDL_Delay(20);
  view.Update(0, 0);
  CHECK(!view.IsShown() && view.Message().find("Without MuseScore") == 0 && Lines(log) == 1);

  unsetenv("LINTHESIA_SHEETS");
  RemoveSetting("sheet.ini");
  setenv("LINTHESIA_MUSESCORE", s_muse.c_str(), 1);
  Works();
  SheetMusic::SearchAgain();
  for (int i = 0; i < 250 && !SheetMusic::Available(); ++i)
    SDL_Delay(20);
  REQUIRE(SheetMusic::Available());
}

static void TestView() {
  const string dir = TestDir(), log = dir + "/jobs";
  WritePage(dir + "/page.png");
  // Clementi has 4 beats of 160 BPM in a bar
  ofstream(dir + "/measures") << Measures({ 0, 1500, 3000, 4500, 6000, 7500 });
  const string list = "job=$(eval echo \\${$#}); out=${job%/*}\n";
  const string works = "echo x >> '" + log + "'; " + list + "cp '" + dir + "/page.png' \"$out/page-1.png\"; cp '" + dir +
                       "/page.png' \"$out/page-2.png\"; cp '" + dir + "/measures' \"$out/measures.mpos\"\n";
  Program(s_muse, works);

  OpenPlaying(Clementi);
  CHECK(!s_play->m_sheet.IsOn() && s_play->m_notes_top == 0 && !Exists(log));
  const int height = s_play->m_keyboard->m_height;
  state_manager->KeyPress(KeySheet);
  Step();
  CHECK(s_play->m_sheet.IsOn() && ReadSetting("sheet.ini").find("on=true") != string::npos);
  Ready();
  REQUIRE(s_play->m_sheet.IsShown());
  CHECK(s_play->m_sheet.Message().empty() && Lines(log) == 1);
  CHECK(!Exists(SheetMusic::Folder() + "/Working"));

  // Kept in 4 shades of grey, which read as what MuseScore made
  string kept;
  const string sheets = string(g_get_user_cache_dir()) + "/linthesia/sheets";
  if (GDir *d = g_dir_open(sheets.c_str(), 0, 0)) {
    while (const gchar *name = g_dir_read_name(d))
      if (Exists(sheets + "/" + name + "/page-1.png"))
        kept = sheets + "/" + name + "/page-1.png";
    g_dir_close(d);
  }
  SDL_Surface *page = kept.empty() ? 0 : IMG_Load(kept.c_str());
  REQUIRE(page);
  CHECK(page->format->format == SDL_PIXELFORMAT_INDEX8 && page->format->palette->ncolors <= 4);
  SDL_FreeSurface(page);

  // The keys stay where they were, and there's room for notes
  const int total = s_play->CalcKeyboardHeight(), top = s_play->m_notes_top;
  CHECK(top > 50 && s_play->m_keyboard->m_height == total - top && height == total);
  CHECK(s_play->m_keyboard->KeysTop(top) - top > 80);

  // Only what is written is kept of the page: with the note, without the title
  const SheetPages &pages = s_play->m_sheet.m_job->Pages();
  REQUIRE(pages.pages.size() == 2);
  CHECK(pages.lines[0].top <= 180 && pages.lines[0].top > 150 && pages.lines[0].bottom < 400);

  // Every measure, from its first moment to its last
  const Midi &midi = *s_play->m_state.midi;
  for (size_t i = 0; i < 6; ++i) {
    const microseconds_t start = s_play->m_sheet.m_starts[i];
    CHECK(start == midi.TimeOfBeat(4 * i));
    CHECK(s_play->m_sheet.MeasureAt(start) == i && s_play->m_sheet.MeasureAt(start - 1) == i);
    CHECK(i == 0 || s_play->m_sheet.MeasureAt(start - 2) == i - 1);
  }
  CHECK(s_play->m_sheet.MeasureAt(-5000000) == 0 && s_play->m_sheet.MeasureAt(999999999) == 5);

  // Going back and forth, at any speed
  for (int speed : { 50, 100, 200 }) {
    s_play->m_state.song_speed = speed;
    for (size_t i : { 5, 0, 3, 2 }) {
      s_play->m_state.midi->GoTo(s_play->m_sheet.m_starts[i] + 100000);
      Step();
      CHECK(s_play->m_sheet.m_measure == i);
      Screenshot(STRING("playing-sheet-" << i));
    }
  }
  s_play->m_state.song_speed = 100;

  // Paused, it waits
  s_play->m_paused = true;
  Step();
  Screenshot("playing-paused");
  unsigned char above[4], keys[4];
  const int keys_top = s_play->m_keyboard->KeysTop(s_play->m_notes_top);
  ReadPixel(20, s_play->m_notes_top + 10, above);
  CHECK(above[0] < 20 && above[1] < 20 && above[2] < 20);
  bool white = false;
  for (int x = 200; x < 300; ++x) {
    ReadPixel(x, s_play->CalcKeyboardHeight() - 6, keys);
    white |= (keys[0] > 200 && keys[1] > 200 && keys[2] > 200);
  }
  CHECK(white && keys_top < s_play->CalcKeyboardHeight());
  const size_t measure = s_play->m_sheet.m_measure;
  for (int i = 0; i < 300; ++i)
    Step();
  CHECK(s_play->m_sheet.m_measure == measure && Near(s_play->m_sheet.m_line, pages.measures[measure].line));
  s_play->m_paused = false;

  // The button, which none of the others covers
  s_play->selectSection(0, 1);
  state_manager->MouseMove(300, 300); Step();
  state_manager->MouseMove(310, 300); Step();
  const ButtonState b = s_play->m_sheet_button;
  CHECK(b.x >= s_play->m_back_button.x + s_play->m_back_button.w && b.x + b.w <= s_play->m_repeat_button.x);
  CHECK(s_play->m_remember_button.x + s_play->m_remember_button.w < state_manager->GetStateWidth() - 100);
  state_manager->MouseMove(b.x + 10, b.y + 10); Step();
  state_manager->MousePress(MouseLeft); Step();
  state_manager->MouseRelease(MouseLeft); Step();
  CHECK(s_play->m_sheet.IsFull() && ReadSetting("sheet.ini").find("full=true") != string::npos);
  TestFull(total, pages);
  CHECK(s_play->m_sheet.ModeName() == "Full sheet");

  // Alone, also where the keys were
  state_manager->KeyPress(KeySheet);
  Step();
  CHECK(s_play->m_sheet.IsOnly() && s_play->isSheetFull() && s_play->m_sheet.ModeName() == "Sheet only");
  CHECK(ReadSetting("sheet.ini").find("only=true") != string::npos);
  CHECK(s_play->sheetBottom() == s_play->CalcKeyboardHeight() - 4 && s_play->sheetBottom() > s_play->m_keyboard->KeysTop(0));
  CHECK(50 + s_play->m_sheet.Height() <= s_play->sheetBottom());
  LeaveMouse();
  Screenshot("playing-sheet-only");

  state_manager->KeyPress(KeySheet);
  Step();
  CHECK(!s_play->m_sheet.IsOn() && s_play->m_notes_top == 0 && s_play->m_keyboard->m_height == total);

  // Fewer controls give the keys more room, by the key or Less, and back
  const int all_keys_top = s_play->m_keyboard->KeysTop(0);
  state_manager->KeyPress(KeyControls);
  Step();
  CHECK(s_play->m_collapsed && s_play->m_keyboard->m_height > total && s_play->m_keyboard->KeysTop(0) > all_keys_top);
  CHECK(ReadSetting("controls.ini").find("collapsed=true") != string::npos);
  CHECK(s_play->m_zoom_out.w == 0 && s_play->m_how_buttons[0].w == 0 && s_play->m_bindings_button.w == 0);
  CHECK(s_play->m_pause.w > 0 && s_play->m_collapse_button.y == s_play->m_pause.y);
  CHECK(s_play->m_collapse_button.y + s_play->m_collapse_button.h <= state_manager->GetStateHeight());
  LeaveMouse();
  Screenshot("playing-collapsed");
  state_manager->MouseMove(300, 300); Step();
  state_manager->MouseMove(310, 300); Step();
  Click(s_play->m_collapse_button);
  CHECK(!s_play->m_collapsed && s_play->m_keyboard->m_height == total && s_play->m_keyboard->KeysTop(0) == all_keys_top);
  CHECK(s_play->m_collapse_button.y > s_play->m_zoom_out.y && s_play->m_collapse_button.x > s_play->m_who_buttons[PlayingState::WhoCount - 1].x);
  CHECK(ReadSetting("controls.ini").find("collapsed=false") != string::npos);

  // Again, from what was kept, and in other sizes
  state_manager->KeyPress(KeySheet);
  Step();
  OpenPlaying(Clementi);
  Ready();
  TestClick();
  while (s_play->m_sheet.IsFull() || !s_play->m_sheet.IsOn()) {
    state_manager->KeyPress(KeySheet);
    Step();
  }
  OpenPlaying(Clementi);
  CHECK(s_play->m_sheet.IsOn());
  Ready();
  CHECK(s_play->m_sheet.IsShown() && Lines(log) == 1);
  const int width = state_manager->GetStateWidth(), state_height = state_manager->GetStateHeight();
  for (int w : { 640, 1920, 3000 })
    for (int h : { 400, 1080 }) {
      state_manager->m_screen_x = w;
      state_manager->m_screen_y = h;
      s_play->Resize();
      Step();
      CHECK(s_play->m_notes_top < s_play->CalcKeyboardHeight() * 3 / 4 && s_play->m_keyboard->m_height > 40);
    }
  state_manager->m_screen_x = width;
  state_manager->m_screen_y = state_height;

  // Damaged, it's made again
  const string base = string(getenv("XDG_CACHE_HOME")) + "/linthesia/sheets";
  for (const string &f : Files(base))
    ofstream(base + "/" + f + "/page-1.png") << "x";
  OpenPlaying(Clementi);
  Ready();
  CHECK(s_play->m_sheet.IsShown() && Lines(log) == 2);

  // Can't be made, or followed. The song plays anyway.
  Program(s_muse, "exit 1\n");
  OpenPlaying(Sonatina);
  Ready();
  CHECK(!s_play->m_sheet.IsShown() && s_play->m_sheet.Message().find("couldn't") != string::npos && s_play->m_notes_top == 0);
  const microseconds_t before = s_play->m_state.midi->GetSongPositionInMicroseconds();
  for (int i = 0; i < 10; ++i)
    Step();
  CHECK(s_play->m_state.midi->GetSongPositionInMicroseconds() > before);
  Screenshot("playing-no-sheet");

  OpenPlaying("Learning/4_-_Hard/Moonlight_Sonata.mid");
  Ready();
  CHECK(!s_play->m_sheet.IsShown() && s_play->m_sheet.Message().find("freely") != string::npos);

  // Left while it's being made
  Program(s_muse, "sleep 0.5; " + works);
  remove(log.c_str());
  for (const string &f : Files(base)) {
    for (const string &g : Files(base + "/" + f))
      remove((base + "/" + f + "/" + g).c_str());
    rmdir((base + "/" + f).c_str());
  }
  OpenPlaying(Clementi);
  CHECK(s_play->m_sheet.Message().find("Making") == 0);
  delete s_play;
  s_play = 0;
  state_manager->m_current_state = 0;
  for (int i = 0; i < 100 && Files(base).empty(); ++i)
    SDL_Delay(50);
  CHECK(Files(base).size() == 1);
}

static string Imported(const vector<string> &paths) {
  SongLibState *library = Is<SongLibState>();
  REQUIRE(library);
  for (const string &p : paths)
    MyMusic::QueueDrop(p);
  Frame();
  if (library->m_audio.IsOpen()) {
    Frame();
    Click(library->m_audio.m_piano);
  }
  for (int i = 0; i < 500 && ScoreImport::IsBusy(); ++i) {
    SDL_Delay(20);
    Frame();
  }
  CHECK(!ScoreImport::IsBusy());
  Frame();
  return library->m_message;
}

static bool HasTile(const string &name) {
  for (const auto &t : Is<SongLibState>()->m_song_tiles)
    if (t.GetPath() == MyMusic::Path() + "/" + name)
      return true;
  return false;
}

static void TestImport() {
  const string from = TestDir() + "/scores", log = TestDir() + "/imported", xml = "<score-partwise>";
  mkdir(from.c_str(), 0755);
  const string midi = Song(Clementi);
  // -o OUT IN, and the copy has to be there
  const string works = "[ \"$1\" = --version ] && { echo MuseScore4 4.7.5; exit; }\n"
                       "echo \"$@\" >> '" + log + "'\n[ -s \"$3\" ] && cp '" + midi + "' \"$2\"\n";
  Program(s_muse, works);

  ofstream(from + "/A song.musicxml") << xml;
  ofstream(from + "/Packed.MXL") << "PK..";
  ofstream(from + "/Bad.mscz") << "not a zip";
  ofstream(from + "/Wide.xml") << string("<\0s\0c\0o\0r\0e\0-\0p\0a\0r\0t\0w\0i\0s\0e\0>\0", 32);
  ofstream(from + "/pom.xml") << "<project/>";

  Start(new SongLibState(NewState()));
  Is<SongLibState>()->OpenFolder(MyMusic::Path());
  CHECK(Imported({ from + "/A song.musicxml" }) == "Added 1 song");
  CHECK(HasTile("A song.mid") && Lines(log) == 1);
  CHECK(Read(MyMusic::Path() + "/A song.mid") == Read(midi));
  CHECK(Read(log).find(SheetMusic::Folder() + "/Working/import") != string::npos);
  CHECK(!Exists(SheetMusic::Folder() + "/Working"));
  LeaveMouse();
  Screenshot("library-score");

  // Again, it's the same song. A lone file that isn't a score is told.
  CHECK(Imported({ from + "/A song.musicxml" }) == "1 already there");
  CHECK(Imported({ from + "/Bad.mscz" }) == "1 not usable");
  CHECK(Imported({ from + "/Bad.mscz", from + "/pom.xml" }) == "2 not usable");

  // A folder, where other XML files don't matter
  CHECK(Imported({ from }) == "Added 3 songs, 1 not usable");
  CHECK(Exists(MyMusic::Path() + "/scores/Packed.mid") && Exists(MyMusic::Path() + "/scores/Wide.mid"));
  CHECK(!Exists(MyMusic::Path() + "/scores/pom.mid"));

  // MIDI and scores together
  CHECK(Imported({ Song(Sonatina), from + "/Packed.MXL" }) == "Added 2 songs");

  // Nothing is left of what fails, or has no notes
  Program(s_muse, "exit 1\n");
  ofstream(from + "/Fails.musicxml") << xml;
  CHECK(Imported({ from + "/Fails.musicxml" }) == "1 not usable");
  Program(s_muse, "printf 'MThd\\0\\0\\0\\006\\0\\001\\0\\001\\0\\140MTrk\\0\\0\\0\\004\\0\\377\\057\\0' > \"$2\"\n");
  CHECK(Imported({ from + "/Fails.musicxml" }) == "1 not usable");
  CHECK(!Exists(MyMusic::Path() + "/Fails.mid") && !Exists(SheetMusic::Folder() + "/Working"));

  // Dropped while others are converted, and after leaving the library
  Program(s_muse, "sleep 0.3\n" + works);
  ofstream(from + "/Late.musicxml") << xml;
  MyMusic::QueueDrop(from + "/Fails.musicxml");
  Frame();
  CHECK(ScoreImport::IsBusy() && Is<SongLibState>()->m_message.find("Converting") == 0);
  MyMusic::QueueDrop(from + "/Late.musicxml");
  Frame();
  Start(new FreePlayState(NewState()));
  Start(new SongLibState(NewState()));
  CHECK(Imported({}) == "Added 2 songs");
  CHECK(Exists(MyMusic::Path() + "/Late.mid") && Exists(MyMusic::Path() + "/Fails.mid"));

  // Without MuseScore, and MIDI works anyway
  setenv("LINTHESIA_MUSESCORE", "", 1);
  SheetMusic::Forget();
  CHECK(Imported({ from + "/Late.musicxml" }) == "1 score needs MuseScore 4. See Sheet in Help.");
  CHECK(Imported({ Song(Clementi), from + "/Late.musicxml" }).find("Added 1 song, 1 score needs") == 0);
  setenv("LINTHESIA_MUSESCORE", s_muse.c_str(), 1);
  Works();
  SheetMusic::SearchAgain();
  for (int i = 0; i < 250 && !SheetMusic::Available(); ++i)
    SDL_Delay(20);
  REQUIRE(SheetMusic::Available());
}

static string Bars(const vector<string> &bars) {
  string xml = "<score-partwise><part>";
  for (size_t i = 0; i < bars.size(); ++i)
    xml += "<measure>" + string(i == 0 ? "<attributes><divisions>2</divisions><time><beats>3</beats><beat-type>4</beat-type></time></attributes>" : "") +
           bars[i] + "</measure>";
  return xml + "</part></score-partwise>";
}

static string N(int duration, const string &more = "") {
  return STRING("<note>" << more << "<pitch><step>C</step><octave>4</octave></pitch><duration>" << duration << "</duration></note>");
}

static void TestPhotoCheck() {
  // A piano, not the voice homr calls every part
  {
    const string read = "<part-list><score-part id=\"P1\"><part-name>Voice</part-name><score-instrument id=\"P1-I1\">"
                        "<instrument-name>Voice</instrument-name><instrument-sound>voice</instrument-sound></score-instrument>"
                        "<midi-instrument id=\"P1-I1\"><midi-program>54</midi-program></midi-instrument></score-part></part-list>";
    const string piano = PhotoScan::AsPiano(read);
    CHECK(piano.find("Voice") == string::npos && piano.find("voice") == string::npos);
    CHECK(piano.find("<part-name>Piano</part-name>") != string::npos && piano.find("<instrument-name>Piano</instrument-name>") != string::npos);
    CHECK(piano.find("<instrument-sound>keyboard.piano</instrument-sound>") != string::npos && piano.find("<midi-program>1</midi-program>") != string::npos);
    CHECK(PhotoScan::AsPiano(Bars({ N(6) })) == Bars({ N(6) }));
  }
  const string full = N(2) + N(2) + N(2);
  const string hands = full + "<backup><duration>6</duration></backup>" + N(6);
  const string chord = N(6) + N(6, "<chord/>"), graced = N(6) + "<note><grace/></note>";
  // A pickup, and what it leaves for the end
  PhotoScan::Check c = PhotoScan::CheckMusicXml(Bars({ N(2), full, hands, chord, graced, N(4) }));
  CHECK(c.bars == 6 && c.odd_bars.empty() && c.octaves.empty() && c.Text().empty() && !c.Hopeless());

  c = PhotoScan::CheckMusicXml(Bars({ full, N(4), full, full, N(8), full, full, full }));
  CHECK((c.odd_bars == vector<int>{ 2, 5 }) && c.Text() == "the length of bars 2, 5" && !c.Hopeless());
  c = PhotoScan::CheckMusicXml(Bars({ full, N(4), N(8), N(4), full }));
  CHECK(c.Hopeless());

  // Octave marks are told, where they start
  c = PhotoScan::CheckMusicXml(Bars({ full, "<octave-shift type=\"down\"/>" + full, "<octave-shift type=\"stop\"/>" + full,
                                      "<clef><clef-octave-change>1</clef-octave-change></clef>" + full }));
  CHECK((c.octaves == vector<int>{ 2, 4 }) && c.Text() == "the octave from bars 2, 4");

  CHECK(PhotoScan::CheckMusicXml("").Hopeless() && PhotoScan::CheckMusicXml("<a><b></a>").Hopeless());
  CHECK(PhotoScan::CheckMusicXml(Bars({ "<note><rest/><duration>6</duration></note>" })).Hopeless());
}

// Staves across the page, with a gap at some places
static vector<unsigned char> Staves(int w, int h, const vector<pair<int, int> > &gaps) {
  vector<unsigned char> gray(w * h, 200);
  for (int staff = 60; staff + 60 < h; staff += 120)
    for (int line = 0; line < 5; ++line)
      for (int x = 30; x < w - 30; ++x) {
        bool in_gap = false;
        for (const auto &g : gaps)
          in_gap = in_gap || (x >= g.first && x < g.second);
        if (!in_gap)
          for (int y = 0; y < 2; ++y)
            gray[(staff + line * 12 + y) * w + x] = 40;
      }
  return gray;
}

static void TestGutter() {
  const int middle = PhotoScan::FindGutter(Staves(1600, 1000, { { 760, 860 } }), 1600, 1000);
  CHECK(middle > 780 && middle < 840);
  // One wide page, upright ones, gaps elsewhere, and nothing at all
  CHECK(PhotoScan::FindGutter(Staves(1600, 1000, {}), 1600, 1000) == 0);
  CHECK(PhotoScan::FindGutter(Staves(1000, 1600, { { 450, 550 } }), 1000, 1600) == 0);
  CHECK(PhotoScan::FindGutter(Staves(1600, 1000, { { 300, 400 } }), 1600, 1000) == 0);
  CHECK(PhotoScan::FindGutter(vector<unsigned char>(1600 * 1000, 255), 1600, 1000) == 0);
  CHECK(PhotoScan::FindGutter(vector<unsigned char>(), 0, 0) == 0);
}

static void WritePicture(const string &path, int w, int h, bool two) {
  const vector<unsigned char> gray = Staves(w, h, two ? vector<pair<int, int> >{ { w / 2 - 50, w / 2 + 50 } } : vector<pair<int, int> >());
  SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 24, SDL_PIXELFORMAT_RGB24);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      memset(static_cast<char *>(s->pixels) + y * s->pitch + x * 3, gray[y * w + x], 3);
  CHECK(IMG_SavePNG(s, path.c_str()) == 0);
  SDL_FreeSurface(s);
}

static void TestPhotos() {
  const string dir = TestDir() + "/photos", homr = TestDir() + "/homr", log = TestDir() + "/photographed", good = TestDir() + "/good.xml";
  const string music = MyMusic::Path(), midi = Song(Clementi);
  mkdir(dir.c_str(), 0755);
  Program(s_muse, "[ \"$1\" = --version ] && { echo MuseScore4 4.7.5; exit; }\n[ -s \"$3\" ] && cp '" + midi + "' \"$2\"\n");
  ofstream(good) << Bars({ N(6), N(6), N(6), N(6), N(6) });
  const string works = "echo \"$1\" >> '" + log + "'\necho x > \"${1%.*}_teaser.png\"\n[ -s \"$1\" ] && cp '" + good + "' \"${1%.*}.musicxml\"\n";
  Program(homr, works);

  // Without homr
  WritePicture(dir + "/Page.png", 900, 1200, false);
  Start(new SongLibState(NewState()));
  CHECK(PhotoScan::Program().empty() && PhotoScan::Status().find("turned off") != string::npos);
  CHECK(Imported({ dir + "/Page.png" }) == "1 photo needs homr. See Photos in Help.");
  setenv("LINTHESIA_HOMR", "/not/there", 1);
  CHECK(PhotoScan::Program().empty() && PhotoScan::Status() == "homr wasn't found.");
  setenv("LINTHESIA_HOMR", homr.c_str(), 1);
  CHECK(PhotoScan::Program() == homr);

  CHECK(Imported({ dir + "/Page.png" }) == "Added 1 song");
  CHECK(Exists(music + "/Page.mid") && Read(music + "/Page.musicxml") == Read(good) && Lines(log) == 1);
  CHECK(!Exists(SheetMusic::Folder() + "/Working"));
  // The photo is kept beside it, and goes with it
  CHECK(Read(music + "/Page.png") == Read(dir + "/Page.png"));
  CHECK(MyMusic::BelongsTo("Page.png", "Page") && MyMusic::BelongsTo("Page-2.jpg", "Page") && MyMusic::BelongsTo("Page.musicxml", "Page"));
  CHECK(!MyMusic::BelongsTo("Pages.png", "Page") && !MyMusic::BelongsTo("Page-x.png", "Page") && !MyMusic::BelongsTo("Page-1.musicxml", "Page"));
  CHECK(!MyMusic::BelongsTo("Page.mid", "Page") && !MyMusic::BelongsTo("Page-2024.png", "Page"));
  {
    const SongRemoval::Plan plan = SongRemoval::Find({ music + "/Page.mid" }, "");
    CHECK(std::find(plan.files.begin(), plan.files.end(), music + "/Page.png") != plan.files.end());
  }

  // A corrected score isn't replaced, and is added when dropped again
  ofstream(music + "/Page.musicxml") << "<score-partwise>corrected";
  CHECK(Imported({ dir + "/Page.png" }) == "1 already there");
  CHECK(Read(music + "/Page.musicxml") == "<score-partwise>corrected");
  Program(s_muse, "[ \"$1\" = --version ] && { echo MuseScore4 4.7.5; exit; }\ncp '" + Song(Sonatina) + "' \"$2\"\n");
  CHECK(Imported({ music + "/Page.musicxml" }) == "Added 1 song" && Exists(music + "/Page (2).mid"));

  // A game that ended while reading left this behind
  const string working = SheetMusic::Folder() + "/Working";
  mkdir(working.c_str(), 0755);
  mkdir((working + "/photo99999999-1").c_str(), 0755);
  ofstream(working + "/photo99999999-1/page.jpg") << "x";
  Imported({ dir + "/Page.png" });
  CHECK(!Exists(working));

  // Two pages in one photo
  WritePicture(dir + "/Book.png", 2000, 1300, true);
  CHECK(Imported({ dir + "/Book.png" }) == "Added 1 song");
  CHECK(Exists(music + "/Book.mid") && Exists(music + "/Book.musicxml"));

  // What seems wrong is told once
  ofstream(good) << Bars({ N(6), N(4), N(6), N(6), N(6) });
  WritePicture(dir + "/Odd.png", 900, 1200, false);
  CHECK(Imported({ dir + "/Odd.png" }) == "Added 1 song. Check Odd: the length of bar 2");
  CHECK(Uploads::List()[0].status == Uploads::Check && Uploads::List()[0].note == "Check the length of bar 2");
  CHECK(Imported({ dir + "/Odd.png" }) == "1 already there" && Uploads::List()[0].status == Uploads::AlreadyThere);
  WritePicture(dir + "/Small.png", 400, 500, false);
  CHECK(Imported({ dir + "/Small.png" }).find("the picture is small") != string::npos);

  // Nothing is added of what can't be read
  ofstream(good) << Bars({ N(6), N(4), N(4), N(4), N(6) });
  WritePicture(dir + "/Bad.png", 900, 1200, false);
  CHECK(Imported({ dir + "/Bad.png" }) == "1 photo couldn't be read");
  Program(homr, "exit 1\n");
  CHECK(Imported({ dir + "/Bad.png" }) == "1 photo couldn't be read");
  ofstream(dir + "/Fake.jpg") << "text";
  CHECK(Imported({ dir + "/Fake.jpg" }) == "1 photo couldn't be read");
  CHECK(!Exists(music + "/Bad.mid") && !Exists(music + "/Bad.musicxml") && !Exists(SheetMusic::Folder() + "/Working"));

  // Too much around the paper, so it's tried again without
  ofstream(good) << Bars({ N(6), N(6), N(6), N(6), N(6) });
  Program(homr, "case \"$1\" in *-trim.png) cp '" + good + "' \"${1%.*}.musicxml\";; *) exit 1;; esac\n");
  WritePicture(dir + "/Table.png", 900, 1200, false);
  CHECK(Imported({ dir + "/Table.png" }).find("Added 1 song. Check Table: the edges") == 0);

  // A folder of photos, but not the pictures beside songs
  Program(homr, works);
  remove(log.c_str());
  const string only = TestDir() + "/only", covers = TestDir() + "/covers";
  mkdir(only.c_str(), 0755);
  mkdir(covers.c_str(), 0755);
  WritePicture(only + "/a.png", 900, 1200, false);
  WritePicture(only + "/b.png", 900, 1200, false);
  WritePicture(covers + "/cover.png", 900, 1200, false);
  ofstream(covers + "/song.mid") << Read(midi);
  CHECK(Imported({ covers }) == "Added 1 song" && !Exists(log));
  CHECK(Imported({ only }) == "Added 2 songs" && Lines(log) == 2 && Exists(music + "/only/b.musicxml"));
  LeaveMouse();
  Screenshot("library-photos");

  setenv("LINTHESIA_HOMR", "", 1);
  Works();
}

static void ClickAction(SongTile::Action action) {
  for (auto &t : Is<SongLibState>()->m_song_tiles)
    if (t.IsVisible() && t.GetAction() == action) {
      Click(t.GetX() + 150, t.GetY() + 40);
      return;
    }
  REQUIRE(!"the tile is there");
}

static MyMusic::Score Photo(const string &name, const string &folder = "/f") {
  MyMusic::Score s;
  s.source = "/x/" + name + ".jpg";
  s.name = name;
  s.folder = folder;
  s.photo = true;
  return s;
}

static vector<MyMusic::Score> Joined(vector<MyMusic::Score> scores) {
  MyMusic::JoinPages(scores);
  return scores;
}

static void TestJoin() {
  auto j = Joined({ Photo("Waltz-2"), Photo("Other"), Photo("Waltz-1"), Photo("Waltz-3") });
  REQUIRE(j.size() == 2);
  CHECK(j[1].name == "Waltz" && j[1].source == "/x/Waltz-1.jpg");
  CHECK((j[1].pages == vector<string>{ "/x/Waltz-2.jpg", "/x/Waltz-3.jpg" }));
  // From 1 to 10, in order
  vector<MyMusic::Score> many;
  for (int i = 10; i > 0; --i)
    many.push_back(Photo(STRING("Long -" << i)));
  j = Joined(many);
  REQUIRE(j.size() == 1);
  CHECK(j[0].pages.size() == 9 && j[0].pages[8] == "/x/Long -10.jpg" && j[0].name == "Long");

  // Not a missing page, a lone one, dates and photos of a camera, or other folders
  CHECK(Joined({ Photo("A-1"), Photo("A-3") }).size() == 2);
  CHECK(Joined({ Photo("A-2"), Photo("A-3") }).size() == 2);
  CHECK(Joined({ Photo("A-1") })[0].name == "A-1");
  CHECK(Joined({ Photo("PXL_20261130_1~2"), Photo("PXL_20261130_2~2") }).size() == 2);
  CHECK(Joined({ Photo("A-2024"), Photo("A-2025") }).size() == 2);
  CHECK(Joined({ Photo("A-1", "/f"), Photo("A-2", "/g") }).size() == 2);
  MyMusic::Score score = Photo("A-2");
  score.photo = false;
  CHECK(Joined({ Photo("A-1"), score }).size() == 2);

  // Through homr, at once. If that fails, those that can be read.
  const string dir = TestDir() + "/pages", homr = TestDir() + "/homr", log = TestDir() + "/photographed", good = TestDir() + "/good.xml";
  const string music = MyMusic::Path();
  mkdir(dir.c_str(), 0755);
  Program(s_muse, "[ \"$1\" = --version ] && { echo MuseScore4 4.7.5; exit; }\ncp '" + Song(Clementi) + "' \"$2\"\n");
  setenv("LINTHESIA_HOMR", homr.c_str(), 1);
  ofstream(good) << Bars({ N(6), N(6), N(6), N(6), N(6) });
  const string one = "cp '" + good + "' \"${1%.*}.musicxml\"\n";
  Program(homr, "echo \"$@\" >> '" + log + "'\n" + one);
  remove(log.c_str());
  WritePicture(dir + "/Suite-1.png", 900, 1200, false);
  WritePicture(dir + "/Suite-2.png", 2000, 1300, true);
  Start(new SongLibState(NewState()));
  CHECK(Imported({ dir + "/Suite-2.png", dir + "/Suite-1.png" }) == "Added 1 song");
  CHECK(Lines(log) == 1 && Read(log).find("page1.png") < Read(log).find("page2-1.png") &&
        Read(log).find("page2-1.png") < Read(log).find("page2-2.png"));
  CHECK(Exists(music + "/Suite.mid") && Exists(music + "/Suite.musicxml"));
  CHECK(Uploads::List()[0].source == "Suite (2 pages)" && Uploads::List()[0].status == Uploads::Added);

  Program(homr, "[ $# = 1 ] || exit 1\ncase \"$1\" in *page2*|*trim*) exit 1;; esac\n" + one);
  WritePicture(dir + "/Part-1.png", 900, 1200, false);
  WritePicture(dir + "/Part-2.png", 900, 1200, false);
  CHECK(Imported({ dir + "/Part-1.png", dir + "/Part-2.png" }) == "Added 1 song");
  CHECK(Exists(music + "/Part page 1.mid") && !Exists(music + "/Part.mid"));
  CHECK(Uploads::List()[0].note == "The pages couldn't be joined. 1 page couldn't be read");
  CHECK(Uploads::List()[0].status == Uploads::Check);
  setenv("LINTHESIA_HOMR", "", 1);
}

static void TestUploads() {
  const string music = MyMusic::Path(), dir = TestDir() + "/uploads";
  mkdir(dir.c_str(), 0755);
  Uploads::Clear();
  CHECK(Uploads::List().empty());

  // Songs and folders, good and bad
  Start(new SongLibState(NewState()));
  ofstream(dir + "/Mine.mid") << Read(Song(Sonatina)) << " ";
  mkdir((dir + "/Many").c_str(), 0755);
  ofstream(dir + "/Many/a.mid") << Read(Song(Sonatina));
  ofstream(dir + "/Many/b.mid") << Read(Song(Clementi));
  ofstream(dir + "/text.mid") << "text";
  Imported({ dir + "/Mine.mid", dir + "/Many", dir + "/text.mid" });
  vector<Uploads::Entry> list = Uploads::List();
  REQUIRE(list.size() == 3);
  CHECK(list[2].source == "Mine.mid" && list[2].status == Uploads::Added && list[2].songs == vector<string>{ "Mine.mid" });
  CHECK(list[1].note == "Added 2 songs" && list[1].songs == vector<string>{ "Many" });
  CHECK(list[0].status == Uploads::Failed && list[0].songs.empty() && !list[0].note.empty());
  Imported({ dir + "/Mine.mid" });
  CHECK(Uploads::List()[0].status == Uploads::AlreadyThere && Uploads::List()[0].songs.size() == 1);

  // Nothing of it depends on the screen
  const string id = Uploads::Add("Slow.jpg", Uploads::Working, "2 pages, joined");
  Uploads::Add("Odd ; \"name\"\n[x]=y \xff.mid", Uploads::Check, "Check the length of bars 2, 3", { music + "/Mine.mid" });
  CHECK(Uploads::List()[0].songs.size() == 1 && Uploads::List()[0].source.find("[x]=y") != string::npos);
  Start(new SongLibState(NewState()));
  Is<SongLibState>()->OpenFolder(music);
  Frame();
  LeaveMouse();
  Screenshot("my-music");
  ClickAction(SongTile::ShowUploads);
  UploadsState *state = Is<UploadsState>();
  REQUIRE(state);
  LeaveMouse();
  Screenshot("uploads");
  CHECK(state->m_rows.size() == 6 && state->m_rows[0].there && !state->m_rows[1].there && !state->m_rows[3].there);

  // Shown as it changes
  Uploads::Update(id, Uploads::Added, "", { music + "/Many/a.mid" });
  Frame();
  CHECK(state->m_rows[1].there && state->m_entries[1].status == Uploads::Added);

  // Links
  Click(state->m_rows[1].folder);
  REQUIRE(Is<SongLibState>());
  CHECK(Is<SongLibState>()->m_current_path == music + "/Many");
  Start(new UploadsState(NewState()));
  Click(Is<UploadsState>()->m_rows[4].open);
  REQUIRE(Is<SongLibState>());
  CHECK(Is<SongLibState>()->m_current_path == music + "/Many");
  Start(new UploadsState(NewState()));
  Click(Is<UploadsState>()->m_rows[0].open);
  REQUIRE(Is<TrackSelectionState>());
  CHECK(Is<TrackSelectionState>()->m_state.song_title == "Mine");

  // The same with the keys: Down chooses a row, Tab its buttons, Enter presses one
  Start(new UploadsState(NewState()));
  state = Is<UploadsState>();
  Press(KeyDown);
  CHECK(state->m_focus.row == 0 && state->m_focus.action == 0);
  for (int i = 0; i < 4; ++i)
    Press(KeyDown);
  CHECK(state->m_focus.row == 4);
  Press(KeyUp);
  Press(KeyDown);
  const vector<UploadsState::Action> actions = state->Actions(4);
  const size_t open = find(actions.begin(), actions.end(), UploadsState::ActOpen) - actions.begin();
  REQUIRE(open < actions.size());
  for (size_t i = 0; i < open; ++i)
    Press(KeyTab);
  // Around, and back
  for (size_t i = 0; i < actions.size(); ++i)
    Press(KeyBackTab);
  CHECK(state->m_focus.row == 4 && state->m_focus.action == static_cast<int>(open));
  LeaveMouse();
  Screenshot("uploads-keys");
  Press(KeyEnter);
  REQUIRE(Is<SongLibState>());
  CHECK(Is<SongLibState>()->m_current_path == music + "/Many");

  // Deleted meanwhile
  remove((music + "/Many/a.mid").c_str());
  Start(new UploadsState(NewState()));
  CHECK(!Is<UploadsState>()->m_rows[1].there);
  Click(Is<UploadsState>()->m_rows[1].open);
  CHECK(Is<UploadsState>());

  // A game that ended while it read
  const string file = string(getenv("XDG_DATA_HOME")) + "/linthesia/uploads.ini";
  const string before = Read(file);
  ofstream(file) << "[1]\nsource=x\nstatus=working\npid=99999999\nwhen=5\nsongs=../../etc/passwd;\n";
  CHECK(Uploads::List().size() == 1 && Uploads::List()[0].status == Uploads::Interrupted);
  Start(new UploadsState(NewState()));
  CHECK(!Is<UploadsState>()->m_rows[0].there);
  ofstream(file) << "garbage";
  CHECK(Uploads::List().empty());
  Start(new UploadsState(NewState()));
  Screenshot("uploads-empty");
  ofstream(file) << before;

  // Several pages, and only so many are kept
  for (int i = 0; i < 30; ++i)
    Uploads::Add(STRING("Song " << i << ".mid"), Uploads::Added);
  Start(new UploadsState(NewState()));
  CHECK(Is<UploadsState>()->PageCount() > 1);
  Press(KeyRight);
  CHECK(Is<UploadsState>()->m_page == 1);

  // Asks first, and keeps what is going on
  Uploads::Add("Now.jpg", Uploads::Waiting);
  Click(Is<UploadsState>()->m_clear);
  CHECK(Is<UploadsState>()->m_sure && Uploads::List().size() > 30);
  Click(Is<UploadsState>()->m_clear);
  CHECK(Uploads::List().size() == 1 && Exists(music + "/Mine.mid"));
  Press(KeyEscape);
  CHECK(Is<SongLibState>());
}

static void TypeName(const string &name) {
  SDL_Event e;
  memset(&e, 0, sizeof(e));
  e.type = SDL_TEXTINPUT;
  for (char c : name) {
    e.text.text[0] = c;
    CHECK(TextInput::HandleEvent(e));
  }
}

static void ClickRename(const string &path) {
  Is<SongLibState>()->OpenFolder(path.substr(0, path.find_last_of('/')));
  Frame();
  for (int page = 0; page < 5; ++page) {
    for (auto &t : Is<SongLibState>()->m_song_tiles)
      if (t.IsVisible() && t.GetPath() == path) {
        const ButtonState b = t.ButtonRename();
        Click(t.GetX() + b.x + b.w / 2, t.GetY() + b.y + b.h / 2);
        REQUIRE(Is<SongLibState>()->m_rename.IsOpen());
        return;
      }
    Press(KeyRight);
  }
  REQUIRE(!"the tile is there");
}

static void TestRename() {
  const string music = MyMusic::Path(), dir = music + "/Own";
  mkdir(dir.c_str(), 0755);
  ofstream(dir + "/PXL_1~2.mid") << Read(Song(Clementi));
  ofstream(dir + "/PXL_1~2.musicxml") << "score";
  ofstream(dir + "/PXL_1~2.mscz") << "more";
  ofstream(dir + "/PXL_1~22.musicxml") << "of another";
  ofstream(dir + "/Taken.mid") << Read(Song(Sonatina));
  ofstream(dir + "/Half.musicxml") << "x";
  Uploads::Add("PXL_1~2.jpg", Uploads::Added, "", { dir + "/PXL_1~2.mid" });
  FreePlayState::s_saved_path = dir + "/PXL_1~2.mid";

  Start(new SongLibState(NewState()));
  SongLibState *library = Is<SongLibState>();
  const auto rename_to = [&](const string &name) {
    if (!library->m_rename.IsOpen())
      ClickRename(dir + "/PXL_1~2.mid");
    TextInput::Begin("", 80);
    TypeName(name);
    Press(KeyEnter);
    return library->m_rename.m_error;
  };

  // What can't be
  CHECK(rename_to("") == "It needs a name.");
  LeaveMouse();
  Screenshot("rename");
  CHECK(rename_to("a/b").find("slash") != string::npos && rename_to(".x").find("dot") != string::npos);
  CHECK(rename_to("..").find("dot") != string::npos);
  CHECK(rename_to("Taken").find("already") != string::npos);
  // A score that would be replaced counts too, and nothing was moved
  CHECK(rename_to("Half").find("already") != string::npos);
  CHECK(Exists(dir + "/PXL_1~2.mid") && Exists(dir + "/PXL_1~2.musicxml") && Read(dir + "/Half.musicxml") == "x");
  Press(KeyEscape);
  CHECK(!library->m_rename.IsOpen() && Is<SongLibState>() && library->m_current_path == dir);

  // With all that belongs to it
  ClickRename(dir + "/PXL_1~2.mid");
  CHECK(TextInput::Text() == "PXL_1~2" && TextInput::IsSelected());
  TypeName("Sonatina No. 1 ");
  Press(KeyEnter);
  CHECK(!library->m_rename.IsOpen() && library->m_message == "Renamed to Sonatina No. 1");
  CHECK(Exists(dir + "/Sonatina No. 1.mid") && Read(dir + "/Sonatina No. 1.musicxml") == "score" &&
        Read(dir + "/Sonatina No. 1.mscz") == "more");
  CHECK(!Exists(dir + "/PXL_1~2.mid") && !Exists(dir + "/PXL_1~2.musicxml") && Exists(dir + "/PXL_1~22.musicxml"));
  CHECK(HasTile("Own/Sonatina No. 1.mid"));
  CHECK(Uploads::List()[0].songs == vector<string>{ "Own/Sonatina No. 1.mid" });
  CHECK(FreePlayState::s_saved_path == dir + "/Sonatina No. 1.mid");

  // A folder, and what's in it
  ClickRename(dir);
  TypeName("Renamed folder");
  Press(KeyEnter);
  CHECK(Exists(music + "/Renamed folder/Sonatina No. 1.musicxml") && !Exists(dir));
  CHECK(Uploads::List()[0].songs == vector<string>{ "Renamed folder/Sonatina No. 1.mid" });
  CHECK(FreePlayState::s_saved_path == music + "/Renamed folder/Sonatina No. 1.mid");
  FreePlayState::s_saved_path = "";

  // Only what is the user's
  CHECK(!MyMusic::CanRename(music) && !MyMusic::CanRename(music + "/Sheet Music") && !MyMusic::CanRename(music + "/Recordings"));
  CHECK(MyMusic::CanRename(music + "/Recordings/a.mid") && !MyMusic::CanRename(Song(Clementi)));
  CHECK(!MyMusic::CanRename(music + "/../x.mid"));
  string to;
  CHECK(!MyMusic::Rename(Song(Clementi), "x", to).empty() && Exists(Song(Clementi)));
  library->OpenFolder(Song("Classical"));
  for (const auto &t : library->m_song_tiles)
    CHECK(!t.m_rename);

  // If one can't be moved, all stay
  const string fixed = music + "/Fixed";
  mkdir(fixed.c_str(), 0755);
  ofstream(fixed + "/a.mid") << "x";
  ofstream(fixed + "/a.mxl") << "x";
  chmod(fixed.c_str(), 0555);
  if (getuid() != 0)
    CHECK(!MyMusic::Rename(fixed + "/a.mid", "b", to).empty() && Exists(fixed + "/a.mid") && Exists(fixed + "/a.mxl"));
  chmod(fixed.c_str(), 0755);

  // Progress shows the new name, of the same song only
  REQUIRE(Progress::Open(TestDir() + "/rename.db"));
  const string id = Progress::SongId(Midi::ReadFromFile(Song(Clementi)).Notes());
  sqlite3 *db = 0;
  REQUIRE(sqlite3_open((TestDir() + "/rename.db").c_str(), &db) == SQLITE_OK);
  char *error = 0;
  const string columns = "profile_id,song_id,song_title,started_at,hand,mode,tracks,speed,completed,notes_total,notes_hit,"
                         "notes_missed,notes_correct,wrong_presses,on_time,early,late,timing_error_us,wait_us,replay_hits,replay_misses,"
                         "replay_wrong,replay_wait_us";
  const auto add = [&](const string &song, const string &title) {
    const string sql = "INSERT INTO attempts (" + columns + ") VALUES (1,'" + song + "','" + title + "',1,'','','',100,1,1,1,0,1,0,1,0,0,0,0,0,0,0,0)";
    CHECK(sqlite3_exec(db, sql.c_str(), 0, 0, &error) == SQLITE_OK);
    if (error) printf("SQL %s\n", error);
  };
  add(id, "Sonatina No. 1");
  add("another", "Sonatina No. 1");
  ClickRename(music + "/Renamed folder/Sonatina No. 1.mid");
  TypeName("New title");
  Press(KeyEnter);
  string titles;
  sqlite3_exec(db, "SELECT song_title FROM attempts ORDER BY id", [](void *out, int, char **v, char **) {
    *static_cast<string *>(out) += string(v[0]) + ";";
    return 0;
  }, &titles, 0);
  CHECK(titles == "New title;Sonatina No. 1;");
  sqlite3_close(db);
}

static void TestMissingPanel() {
  const string dir = TestDir() + "/missing", homr = TestDir() + "/later-homr", good = TestDir() + "/good.xml";
  mkdir(dir.c_str(), 0755);
  WritePicture(dir + "/Gate.png", 900, 1200, false);
  ofstream(dir + "/Song.mid") << Read(Song(Sonatina)) << "  ";
  setenv("LINTHESIA_HOMR", homr.c_str(), 1);
  Program(s_muse, "[ \"$1\" = --version ] && { echo MuseScore4 4.7.5; exit; }\ncp '" + Song(Clementi) + "' \"$2\"\n");
  ofstream(good) << Bars({ N(6), N(6), N(6), N(6), N(6) });

  // Told before anything is chosen
  Start(new SongLibState(NewState()));
  SongLibState *library = Is<SongLibState>();
  library->OpenFolder(MyMusic::Path());
  Frame();
  ClickAction(SongTile::AddMusic);
  REQUIRE(library->m_missing.IsOpen());
  CHECK(!FilePicker::IsOpen() && library->m_missing.m_rows.size() == 3);
  LeaveMouse();
  Screenshot("missing");
  for (const auto &r : library->m_missing.m_rows)
    CHECK(r.copy.y + r.copy.h < library->m_missing.m_again.y && r.copy.x + r.copy.w <= state_manager->GetStateWidth());

  Click(library->m_missing.m_rows[1].copy);
  char *text = SDL_GetClipboardText();
  CHECK(string(text) == PhotoScan::Commands()[1]);
  SDL_free(text);
  Click(library->m_missing.m_again);
  for (int i = 0; i < 100 && SheetMusic::IsSearching(); ++i)
    SDL_Delay(20);
  Frame();
  CHECK(library->m_missing.IsOpen() && library->m_missing.m_message.find("Still") == 0);
  Press(KeyEscape);
  CHECK(!library->m_missing.IsOpen() && Is<SongLibState>());

  // A dropped photo waits for it, but songs don't
  MyMusic::QueueDrop(dir + "/Gate.png");
  MyMusic::QueueDrop(dir + "/Song.mid");
  Frame();
  CHECK(library->m_missing.IsOpen() && library->m_missing.IsForDropped() && Exists(MyMusic::Path() + "/Song.mid"));
  CHECK(!ScoreImport::IsBusy());
  Frame();
  Program(homr, "cp '" + good + "' \"${1%.*}.musicxml\"\n");
  Click(library->m_missing.m_again);
  for (int i = 0; i < 300 && (library->m_missing.IsOpen() || ScoreImport::IsBusy()); ++i) {
    SDL_Delay(20);
    Frame();
  }
  CHECK(!library->m_missing.IsOpen() && Exists(MyMusic::Path() + "/Gate.mid"));

  // Not now: it's in the uploads, with the reason
  remove(homr.c_str());
  WritePicture(dir + "/Later.png", 900, 1200, false);
  MyMusic::QueueDrop(dir + "/Later.png");
  Frame();
  REQUIRE(library->m_missing.IsOpen());
  Click(library->m_missing.m_cancel);
  for (int i = 0; i < 300 && ScoreImport::IsBusy(); ++i) {
    SDL_Delay(20);
    Frame();
  }
  CHECK(Uploads::List()[0].status == Uploads::Missing && Uploads::List()[0].note.find("homr") == 0);

  // Both, and MuseScore alone for a score
  setenv("LINTHESIA_MUSESCORE", "/not/there", 1);
  SheetMusic::Forget();
  SheetMusic::SearchAgain();
  for (int i = 0; i < 250 && SheetMusic::IsSearching(); ++i)
    SDL_Delay(20);
  library->OpenFolder(MyMusic::Path());
  Frame();
  ClickAction(SongTile::AddMusic);
  Frame();
  CHECK(library->m_missing.m_rows.size() == 4);
  LeaveMouse();
  Screenshot("missing-both");
  CHECK(library->m_missing.m_rows[3].copy.y + 26 < library->m_missing.m_again.y - 32);
  Press(KeyEscape);
  ofstream(dir + "/S.musicxml") << "<score-partwise>";
  MyMusic::QueueDrop(dir + "/S.musicxml");
  Frame();
  Frame();
  CHECK(library->m_missing.IsOpen() && library->m_missing.m_rows.size() == 1);
  Press(KeyEscape);
  for (int i = 0; i < 300 && ScoreImport::IsBusy(); ++i) {
    SDL_Delay(20);
    Frame();
  }

  // With the source, one command for all that's missing
  const string source = TestDir() + "/the source";
  mkdir(source.c_str(), 0755);
  mkdir((source + "/extra").c_str(), 0755);
  setenv("LINTHESIA_SOURCE", source.c_str(), 1);
  CHECK(PhotoScan::MakeCommand("photos").empty());
  ofstream(source + "/Makefile") << "x";
  ofstream(source + "/extra/extras.sh") << "x";
  CHECK(PhotoScan::MakeCommand("photos") == "make -C '" + source + "' photos");
  library->OpenFolder(MyMusic::Path());
  Frame();
  ClickAction(SongTile::AddMusic);
  Frame();
  REQUIRE(library->m_missing.m_rows.size() == 1);
  CHECK(library->m_missing.m_rows[0].command == PhotoScan::MakeCommand("photos"));
  LeaveMouse();
  Screenshot("missing-make");
  Press(KeyEscape);
  MyMusic::QueueDrop(dir + "/S.musicxml");
  Frame();
  Frame();
  REQUIRE(library->m_missing.m_rows.size() == 1);
  CHECK(library->m_missing.m_rows[0].command == PhotoScan::MakeCommand("sheet-music"));
  Press(KeyEscape);
  for (int i = 0; i < 300 && ScoreImport::IsBusy(); ++i) {
    SDL_Delay(20);
    Frame();
  }
  setenv("LINTHESIA_SOURCE", "", 1);

  // Turned off isn't missing
  setenv("LINTHESIA_MUSESCORE", "", 1);
  setenv("LINTHESIA_HOMR", "", 1);
  CHECK(!MissingPanel::IsNeeded(true, true, true));
  setenv("LINTHESIA_MUSESCORE", s_muse.c_str(), 1);
  Works();
  SheetMusic::SearchAgain();
  for (int i = 0; i < 250 && !SheetMusic::Available(); ++i)
    SDL_Delay(20);
  REQUIRE(SheetMusic::Available());
}

static Attempt Tried(const string &song, long long at) {
  Attempt a;
  a.song_id = Progress::SongId(Midi::ReadFromFile(song).Notes());
  a.song_title = MyMusic::NameOf(song);
  a.hand = "both";
  a.mode = "learning";
  a.started_at = at;
  a.ended_at = at + 60;
  a.practice_us = 60000000;
  return a;
}

static int Tries(const string &song_id) {
  int attempts = 0;
  long long time = 0;
  Progress::History(song_id, attempts, time);
  return attempts;
}

// The song of a library one, with a note more, so it's nobody else's
static string Own(const string &path, const string &from, char note) {
  string midi = Read(Song(from));
  const size_t track = midi.find("MTrk", midi.find("MTrk") + 4);
  // A key that's pressed at the start of the second track, and let go
  const string more = string("\0\x90", 2) + note + string("\x40\x60\x80", 3) + note + string("\0", 1);
  unsigned long size = 0;
  for (int i = 4; i < 8; ++i)
    size = size << 8 | static_cast<unsigned char>(midi[track + i]);
  size += more.size();
  for (int i = 0; i < 4; ++i)
    midi[track + 4 + i] = static_cast<char>(size >> (24 - 8 * i) & 0xFF);
  midi.insert(track + 8, more);
  ofstream(path) << midi;
  return path;
}

static string IdOf(const string &path) { return Progress::SongId(Midi::ReadFromFile(path).Notes()); }

static void TestRemove() {
  const string music = MyMusic::Path(), dir = music + "/Removal", db = TestDir() + "/removal.db";
  const string library = Song("Classical");
  mkdir(dir.c_str(), 0755);
  REQUIRE(Progress::Open(db));
  REQUIRE(Progress::Create("First"));
  const long long first = Progress::Current().id;

  const string song = Own(dir + "/Gone.mid", Clementi, 100), neighbour = Own(dir + "/Gone too.mid", Clementi, 101);
  ofstream(dir + "/Gone.musicxml") << "<score-partwise>";
  ofstream(dir + "/Gone.mscz") << "PK";
  ofstream(dir + "/Gone.mp3") << "ID3";
  ofstream(dir + "/Gone too.musicxml") << "<score-partwise>";
  const string id = IdOf(song), other = IdOf(neighbour);
  REQUIRE(id != other);

  // Practiced in two profiles, with a session of its own and one with both
  CHECK(Progress::Save(Tried(song, 1000000)) && Progress::Save(Tried(song, 2000000)) && Progress::Save(Tried(neighbour, 2000100)));
  Section section;
  section.active = section.remember = true;
  SectionStore::Save(id, section);
  SectionStore::Save(other, section);
  const string first_dir = ProfileSettings::WritePath("");
  WriteSetting("tracks.ini", "[defaults]\nleft=3;0;\n[" + id + "]\nmodes=1;2;\n[" + other + "]\nmodes=1;2;\n");
  REQUIRE(Progress::Create("Second"));
  CHECK(Progress::Save(Tried(song, 3000000)));
  SectionStore::Save(id, section);
  CHECK(Tries(id) == 3 && Tries(other) == 1);

  // Its sheet music, and that of another
  const Midi midi = Midi::ReadFromFile(song);
  const string sheets = music + "/Sheet Music";
  g_mkdir_with_parents(sheets.c_str(), 0755);
  const Notation::Score score = Notation::FromMidi(midi, "Gone", SheetTracks::Choose(midi, TrackStore::Load(midi, true), false));
  CHECK(SheetMusic::FileOf(score).empty());
  ofstream(sheets + "/Gone.pdf") << "%PDF-1";
  ofstream(sheets + "/Gone (2).pdf") << "%PDF-1";
  const string all = Notation::ToMidi(score) + Notation::ToOptions(score) + Notation::ToStyle(score);
  gchar *sum = g_compute_checksum_for_string(G_CHECKSUM_SHA256, all.c_str(), static_cast<gssize>(all.size()));
  const string index = Read(sheets + "/.index.ini");
  ofstream(sheets + "/.index.ini") << "[files]\n" << sum << "=Gone.pdf\n";
  g_free(sum);
  CHECK(SheetMusic::FileOf(score) == sheets + "/Gone.pdf");

  // Only what belongs to it
  SongRemoval::Plan plan = SongRemoval::Find({ song }, library);
  CHECK(plan.files == vector<string>({ song, dir + "/Gone.mscz", dir + "/Gone.musicxml", sheets + "/Gone.pdf" }));
  CHECK(plan.songs == vector<string>({ song }) && plan.ids == vector<string>({ id }));
  CHECK(plan.attempts == 3 && plan.practice_us == 180000000 && plan.copies.empty());

  // Never anything else than songs and folders of the user
  for (const string &path : { music, sheets, sheets + "/Gone.pdf", music + "/Recordings", music + "/../x.mid", string("/etc/passwd"),
                              Song(Clementi), dir + "/Gone.mp3", dir + "/Gone.musicxml", dir + "/not there.mid", string("") })
    CHECK(SongRemoval::Find({ path }, library).Empty());

  // Asked in Uploads, with all of it. Escape and Enter leave it.
  Uploads::Clear();
  Uploads::Add("Gone.mp3", Uploads::AlreadyThere, "", { song });
  Uploads::Add("Several.mp3", Uploads::Added, "", { song, neighbour });
  Uploads::Add("Gone.mp3", Uploads::Added, "", { song });
  Uploads::Add("Bad.mp3", Uploads::Failed, "It couldn't be read");
  SharedState state = NewState();
  SongLibState::UseSong(state, new Midi(midi), song);
  Start(new UploadsState(state));
  UploadsState *uploads = Is<UploadsState>();
  REQUIRE(uploads && uploads->m_rows.size() >= 4);
  LeaveMouse();
  Screenshot("uploads-delete");
  Click(uploads->m_rows[1].remove);
  REQUIRE(uploads->m_removing);
  LeaveMouse();
  Screenshot("uploads-delete-ask");
  Press(KeyEnter);
  CHECK(uploads->m_removing && Exists(song));
  Press(KeyEscape);
  CHECK(!uploads->m_removing && Is<UploadsState>() && Exists(song) && Tries(id) == 3);
  Click(uploads->m_rows[1].remove);
  Click(uploads->m_remove_no);
  CHECK(!uploads->m_removing && Exists(song) && Exists(dir + "/Gone.musicxml"));

  // An entry without songs is just taken off
  Click(uploads->m_rows[0].remove);
  CHECK(!uploads->m_removing && uploads->m_entries[0].source == "Gone.mp3");

  // Deleted
  Click(uploads->m_rows[0].remove);
  REQUIRE(uploads->m_removing);
  Click(uploads->m_remove_yes);
  CHECK(uploads->m_message == "Gone was deleted.");
  CHECK(!Exists(song) && !Exists(dir + "/Gone.musicxml") && !Exists(dir + "/Gone.mscz") && !Exists(sheets + "/Gone.pdf"));
  CHECK(!uploads->m_state.midi && uploads->m_state.song_path.empty());

  // What isn't of it stays: the recording, its neighbour, and another's sheet
  CHECK(Exists(dir + "/Gone.mp3") && Exists(neighbour) && Exists(dir + "/Gone too.musicxml") && Exists(sheets + "/Gone (2).pdf"));
  CHECK(Tries(id) == 0 && Tries(other) == 1);
  CHECK(Read(first_dir + "sections.ini").find(id) == string::npos && Read(first_dir + "sections.ini").find(other) != string::npos);
  CHECK(Read(first_dir + "tracks.ini").find(id) == string::npos && Read(first_dir + "tracks.ini").find(other) != string::npos);
  CHECK(Read(first_dir + "tracks.ini").find("left=3;0;") != string::npos);
  CHECK(Read(ProfileSettings::WritePath("sections.ini")).find(id) == string::npos);
  CHECK(Progress::Sessions().empty());
  Progress::Select(first);
  CHECK(Progress::Sessions().size() == 1 && Progress::Sessions()[0].attempts == 1);

  // In the trash, so it can be had back
  // (On macOS it's the Trash of the user, wherever the home of the test is)
#ifndef __APPLE__
  const string trash = string(g_get_user_data_dir()) + "/Trash/files/";
  CHECK(Exists(trash + "Gone.mid") && Exists(trash + "Gone.musicxml") && Exists(trash + "Gone.pdf"));
#endif

  // The list: those only of it are gone, of several it's the rest
  vector<Uploads::Entry> list = Uploads::List();
  list.erase(remove_if(list.begin(), list.end(), [](const Uploads::Entry &e) { return e.Active(); }), list.end());
  CHECK(list.size() == 1 && list[0].source == "Several.mp3" && list[0].songs == vector<string>({ "Removal/Gone too.mid" }));

  // With the same notes elsewhere, practice and sheet music are still needed
  const string copy = dir + "/A copy.mid";
  ofstream(copy) << Read(neighbour);
  plan = SongRemoval::Find({ neighbour }, library);
  CHECK(plan.ids.empty() && plan.copies == vector<string>({ copy }) && plan.attempts == 0);
  CHECK(SongRemoval::Apply(plan).empty() && !Exists(neighbour) && Exists(copy) && Tries(other) == 1);
  // Also one of the library
  const string fur = dir + "/Elise.mid";
  ofstream(fur) << Read(Song("Classical/Fur_Elise-Beethoven.mid"));
  plan = SongRemoval::Find({ fur }, library);
  CHECK(plan.ids.empty() && plan.copies.size() == 1 && SongRemoval::Find({ fur }, "").ids.size() == 1);
  // Both copies at once are all there is
  const string twin = dir + "/Twin.mid";
  ofstream(twin) << Read(copy);
  CHECK(SongRemoval::Find({ copy, twin }, library).ids == vector<string>({ other }));

  // If it can't go to the trash, nothing is forgotten
  plan = SongRemoval::Find({ copy, twin }, library);
  chmod(dir.c_str(), 0555);
  const string error = SongRemoval::Apply(plan);
  chmod(dir.c_str(), 0755);
  if (getuid() != 0)
    CHECK(error.find("couldn't be moved to the trash") != string::npos && Exists(copy) && Exists(twin) && Tries(other) == 1);

  // A folder, with the songs in it. Not what a link in it leads to.
  const string folder = dir + "/Album", outside = TestDir() + "/outside";
  mkdir(folder.c_str(), 0755);
  mkdir(outside.c_str(), 0755);
  const string inside = Own(folder + "/One.mid", Clementi, 102), far = Own(outside + "/Far.mid", Clementi, 103);
  CHECK(symlink(outside.c_str(), (folder + "/link").c_str()) == 0);
  CHECK(Progress::Save(Tried(inside, 4000000)) && Progress::Save(Tried(far, 4000100)));
  const string inside_id = IdOf(inside), far_id = IdOf(far);
  plan = SongRemoval::Find({ folder }, library);
  CHECK(plan.files == vector<string>({ folder }) && plan.songs == vector<string>({ inside }) &&
        plan.ids == vector<string>({ inside_id }));
  Uploads::Add("Album", Uploads::Added, "", { folder });
  Start(new UploadsState(NewState()));
  uploads = Is<UploadsState>();
  Click(uploads->m_rows[0].remove);
  REQUIRE(uploads->m_removing);
  LeaveMouse();
  Screenshot("uploads-delete-folder");
  Click(uploads->m_remove_yes);
  CHECK(!Exists(folder) && Exists(dir) && Exists(copy) && Exists(far) && Tries(inside_id) == 0 && Tries(far_id) == 1);

  // Several songs of one upload never take the folder around them along
  const string a = Own(dir + "/Page 1.mid", Clementi, 104), b = Own(dir + "/Page 2.mid", Clementi, 105);
  Uploads::Add("pages.jpg", Uploads::Added, "", { a, b });
  Start(new UploadsState(NewState()));
  uploads = Is<UploadsState>();
  Click(uploads->m_rows[0].remove);
  REQUIRE(uploads->m_removing && uploads->m_plan.files == vector<string>({ a, b }));
  Click(uploads->m_remove_yes);
  CHECK(!Exists(a) && !Exists(b) && Exists(copy) && Exists(dir));

  // One that's being read can't be deleted
  Uploads::Add("Now.mp3", Uploads::Working);
  Start(new UploadsState(NewState()));
  Click(Is<UploadsState>()->m_rows[0].remove);
  CHECK(!Is<UploadsState>()->m_removing && Uploads::List()[0].source == "Now.mp3");

  ofstream(sheets + "/.index.ini") << index;
  Progress::Close();
}

static void TestAudio() {
  const string dir = TestDir() + "/audio", program = TestDir() + "/listen", music = MyMusic::Path();
  mkdir(dir.c_str(), 0755);
  const auto write = [&](const string &name, const string &start = "ID3") {
    ofstream(dir + "/" + name) << start << "0123456789012345";
    return dir + "/" + name;
  };
  Uploads::Clear();
  Start(new SongLibState(NewState()));
  SongLibState *library = Is<SongLibState>();
  library->OpenFolder(music);

  // What it says, as far as it came
  CHECK(AudioScan::Percent("") == 0 && AudioScan::Percent("progress 7\nprogress 1") == 7);
  CHECK(AudioScan::Percent("progress 900\n") == 100);
  const AudioScan::Reading said = AudioScan::Understand("progress 1\ncheck one\ncheck two\nfailed too long\n");
  CHECK(said.checks == vector<string>({ "one", "two" }) && said.reason == "too long");

  // Only what looks like it
  CHECK(MyMusic::IsAudioName("A.MP3") && MyMusic::IsAudioName("a.flac") && !MyMusic::IsAudioName(".mp3") && !MyMusic::IsAudioName("mp3"));
  for (const string &start : { string("ID3"), string("fLaC"), string("OggS"), string("RIFF....WAVE"), string("\xff\xfb") })
    CHECK(MyMusic::IsAudio(write("x", start)));
  CHECK(!MyMusic::IsAudio(write("x", "text")) && !MyMusic::IsAudio(write("x", "RIFF....AVI ")) && !MyMusic::IsAudio(dir));
  CHECK(Imported({ write("Text.mp3", "text") }) == "1 not usable");

  // Without it
  CHECK(Imported({ write("Waltz.mp3") }) == "1 recording needs linthesia-audio. See Audio in Help.");
  CHECK(Uploads::List()[0].status == Uploads::Missing);

  // MuseScore isn't needed. It's told what's missing, and only that.
  setenv("LINTHESIA_MUSESCORE", "/not/there", 1);
  SheetMusic::Forget();
  SheetMusic::SearchAgain();
  for (int i = 0; i < 250 && SheetMusic::IsSearching(); ++i)
    SDL_Delay(20);
  setenv("LINTHESIA_AUDIO", program.c_str(), 1);
  MyMusic::QueueDrop(dir + "/Waltz.mp3");
  Frame();
  Frame();
  REQUIRE(library->m_missing.IsOpen());
  CHECK(library->m_missing.m_audio_y > 0 && library->m_missing.m_muse_y == 0 && library->m_missing.m_homr_y == 0);
  LeaveMouse();
  Screenshot("missing-audio");
  const string works = "echo progress 50\ncp '" + Song(Clementi) + "' \"$2\"\n";
  Program(program, works);
  Click(library->m_missing.m_again);
  Frame();
  REQUIRE(library->m_audio.IsOpen() && !ScoreImport::IsBusy());
  Click(library->m_audio.m_piano);
  for (int i = 0; i < 300 && (library->m_missing.IsOpen() || ScoreImport::IsBusy()); ++i) {
    SDL_Delay(20);
    Frame();
  }
  CHECK(!library->m_missing.IsOpen() && Read(music + "/Waltz.mid") == Read(Song(Clementi)));
  CHECK(Uploads::List()[0].status == Uploads::Added && Uploads::List()[0].songs == vector<string>{ "Waltz.mid" });
  {
    // Graded as it's added, and the size of the MIDI file
    Start(new UploadsState(NewState()));
    const string info = Is<UploadsState>()->m_rows[0].info;
    gchar *size = g_format_size(Read(music + "/Waltz.mid").size());
    CHECK(info == string(size) + ", " + Playability::Text(Playability::OfFile(music + "/Waltz.mid")));
    g_free(size);
    LeaveMouse();
    Screenshot("uploads-grade");
    Start(new SongLibState(NewState()));
    library = Is<SongLibState>();
    library->OpenFolder(music);
  }
  CHECK(Imported({ dir + "/Waltz.mp3" }) == "1 already there");
  CHECK(!Exists(SheetMusic::Folder() + "/Working"));

  // Kept beside the songs. Not those inside of a folder.
  ofstream(music + "/Mine.flac") << "fLaC0123456789";
  CHECK(Imported({ music + "/Mine.flac" }) == "Added 1 song" && Exists(music + "/Mine.mid"));
  CHECK(Imported({ dir }) == "Drop recordings by themselves, not in a folder");

  // What to check
  Program(program, "echo check the bars may be wrong\n" + works);
  CHECK(Imported({ write("Rubato.ogg", "OggS") }) == "Added 1 song. Check Rubato: the bars may be wrong");
  CHECK(Uploads::List()[0].status == Uploads::Check && Uploads::List()[0].note == "The bars may be wrong");

  // What fails, with the reason, even if it wrote something
  Program(program, works + "echo failed no notes\nexit 1\n");
  CHECK(Imported({ write("Silence.wav", "RIFF....WAVE") }) == "1 recording couldn't be read");
  CHECK(Uploads::List()[0].status == Uploads::Failed && Uploads::List()[0].note.find("no notes") != string::npos);
  Program(program, "echo text > \"$2\"\n");
  CHECK(Imported({ dir + "/Silence.wav" }) == "1 recording couldn't be read" && !Exists(music + "/Silence.mid"));

  // Cancelled: one that's read, and one that waits
  const string pid = TestDir() + "/listening";
  Program(program, "echo progress 40\necho $$ > '" + pid + "'\nexec sleep 60\n");
  MyMusic::QueueDrop(write("First.mp3"));
  MyMusic::QueueDrop(write("Second.mp3"));
  Frame();
  Frame();
  Click(Is<SongLibState>()->m_audio.m_piano);
  Start(new UploadsState(NewState()));
  UploadsState *uploads = Is<UploadsState>();
  for (int i = 0; i < 200 && (uploads->m_entries[1].note != "40 %" || Lines(pid) == 0); ++i) {
    SDL_Delay(20);
    Frame();
  }
  CHECK(uploads->m_entries[1].source == "First.mp3" && uploads->m_entries[1].note == "40 %");
  REQUIRE(uploads->m_rows[0].can_cancel && uploads->m_rows[1].can_cancel && !uploads->m_rows[2].can_cancel);
  LeaveMouse();
  Screenshot("uploads-cancel");
  Click(uploads->m_rows[0].cancel);
  CHECK(uploads->m_entries[0].status == Uploads::Cancelled && !uploads->m_rows[0].can_cancel);
  Click(uploads->m_rows[1].cancel);
  for (int i = 0; i < 200 && ScoreImport::IsBusy(); ++i) {
    SDL_Delay(20);
    Frame();
  }
  CHECK(!ScoreImport::IsBusy() && Uploads::List()[1].status == Uploads::Cancelled);
  CHECK(kill(atoi(Read(pid).c_str()), 0) != 0);
  CHECK(!Exists(music + "/First.mid") && !Exists(SheetMusic::Folder() + "/Working"));
  Start(new SongLibState(NewState()));
  CHECK(Imported({}) == "2 cancelled");

  // Asked what it is. Another that's dropped meanwhile is asked about too.
  const string heard = TestDir() + "/heard";
  Program(program, "echo \"$@\" >> '" + heard + "'\n[ \"$1\" = --cover ] && shift\n" + works);
  library = Is<SongLibState>();
  MyMusic::QueueDrop(write("Band.mp3"));
  Frame();
  Frame();
  REQUIRE(library->m_audio.IsOpen());
  CHECK(!ScoreImport::IsBusy() && !Exists(heard));
  MyMusic::QueueDrop(write("Choir.mp3"));
  Frame();
  Frame();
  CHECK(library->m_audio.IsOpen() && library->m_audio.dropped.scores.size() == 2);
  LeaveMouse();
  Screenshot("audio-ask");
  for (const ButtonState *b : { &library->m_audio.m_piano, &library->m_audio.m_cover, &library->m_audio.m_cancel })
    CHECK(b->x > 0 && b->x + b->w < state_manager->GetStateWidth() && b->y + b->h < state_manager->GetStateHeight());
  Click(library->m_audio.m_cover);
  CHECK(Imported({}) == "Added 2 songs");
  CHECK(Exists(music + "/Band (piano cover).mid") && Exists(music + "/Choir (piano cover).mid") && !Exists(music + "/Band.mid"));
  CHECK(Lines(heard) == 2 && Read(heard).find("--cover " + Held) == 0);

  // As a piano, it's another song
  CHECK(Imported({ dir + "/Band.mp3" }) == "Added 1 song" && Exists(music + "/Band.mid"));
  CHECK(Read(heard).find("\n" + Held) != string::npos);

  // Not now: nothing of it, but what else was dropped
  MyMusic::QueueDrop(write("Never.mp3"));
  ofstream(dir + "/Beside.musicxml") << "<score-partwise>";
  setenv("LINTHESIA_MUSESCORE", "", 1);
  SheetMusic::Forget();
  MyMusic::QueueDrop(dir + "/Beside.musicxml");
  Frame();
  Frame();
  REQUIRE(library->m_audio.IsOpen());
  Press(KeyEscape);
  CHECK(!library->m_audio.IsOpen() && Is<SongLibState>());
  CHECK(Imported({}).find("1 score needs MuseScore") == 0 && Lines(heard) == 3);

  // An older program doesn't know covers
  Program(program, "exit 2\n");
  MyMusic::QueueDrop(dir + "/Band.mp3");
  Frame();
  Frame();
  Click(library->m_audio.m_cover);
  CHECK(Imported({}) == "1 recording couldn't be read");
  CHECK(Uploads::List()[0].note.find("run make audio again") != string::npos);

  // Moved or deleted while it waits, it's read anyway, and only its file is held
  Program(program, "[ \"$1\" = --cover ] && shift\nsleep 0.3\ncase \"$1\" in " + Held + "*) ;; *) exit 1;; esac\n"
                   "grep -q '^ID3' \"$1\" || exit 1\n" + works);
  for (const char *name : { "Wait 1.mp3", "Wait 2.mp3", "Wait 3.mp3" })
    MyMusic::QueueDrop(write(name));
  Frame();
  Frame();
  Click(library->m_audio.m_cover);
  CHECK(rename((dir + "/Wait 2.mp3").c_str(), (dir + "/Moved.mp3").c_str()) == 0);
  remove((dir + "/Wait 3.mp3").c_str());
#ifdef __APPLE__
  // There, what's held is read by where it is now: moved, it's found, but
  // deleted, there's nothing left to read
  CHECK(Imported({}).find("Added 2 songs") == 0);
  CHECK(Exists(music + "/Wait 2 (piano cover).mid") && !Exists(music + "/Wait 3 (piano cover).mid"));
#else
  CHECK(Imported({}) == "Added 3 songs");
  CHECK(Exists(music + "/Wait 2 (piano cover).mid") && Exists(music + "/Wait 3 (piano cover).mid"));
#endif
  int held = 0;
  if (DIR *fds = opendir("/proc/self/fd")) {
    while (struct dirent *f = readdir(fds)) {
      gchar *to = g_file_read_link((string("/proc/self/fd/") + f->d_name).c_str(), 0);
      held += to && string(to).find("/audio/") != string::npos;
      g_free(to);
    }
    closedir(fds);
  }
  CHECK(held == 0);

  // The reason it gives is told
  Program(program, "echo failed LibsndfileError: no such file\nexit 1\n");
  MyMusic::QueueDrop(dir + "/Band.mp3");
  Frame();
  Frame();
  Click(library->m_audio.m_cover);
  Imported({});
  CHECK(Uploads::List()[0].note.find("It couldn't be read: LibsndfileError: no such file") == 0);

  // Where each is from, also of older entries, and after it's read again
  typedef Uploads::Entry Entry;
  Entry entry;
  CHECK(Uploads::Of(music + "/Band (piano cover).mid", entry) && Uploads::OriginText(entry) == "From audio: piano cover");
  CHECK(Uploads::Of(music + "/Band.mid", entry) && Uploads::OriginText(entry) == "From audio: piano");
  CHECK(Read(string(getenv("XDG_DATA_HOME")) + "/linthesia/uploads.ini").find("origin=cover") != string::npos);
  const auto origin = [](const string &source, Uploads::Origin o) {
    Entry e;
    e.source = source;
    e.origin = o;
    return Uploads::OriginText(e);
  };
  CHECK(origin("a.mp3", Uploads::Unknown) == "From audio" && origin("a.JPG", Uploads::Unknown) == "From a photo");
  CHECK(origin("a.mxl", Uploads::Unknown) == "From a score" && origin("a.mid", Uploads::Unknown).empty());
  CHECK(origin("Pages (2 pages)", Uploads::Photo) == "From a photo" && origin("a", Uploads::Score) == "From a score");

  // 30 seconds of it. Without an output it's told.
  Program(program, "[ \"$1\" = --cover ] && shift\n" + works);
  Start(new UploadsState(NewState()));
  UploadsState *heard_in = Is<UploadsState>();
  size_t at = 0;
  while (at < heard_in->m_rows.size() && !heard_in->m_rows[at].song)
    ++at;
  REQUIRE(at < heard_in->m_rows.size());
  Click(heard_in->m_rows[at].sample);
  CHECK(!heard_in->m_sample && !heard_in->m_message.empty());
  heard_in->BeginSample(heard_in->m_rows[at].path);
  REQUIRE(heard_in->m_sample.get());
  Frame();
  LeaveMouse();
  Screenshot("uploads-sample");
  microseconds_t played = 0;
  for (; heard_in->m_sample && played < 60000000; played += 100000)
    heard_in->PlaySample(100000);
  CHECK(!heard_in->m_sample && heard_in->m_sample_path.empty() && played > 29000000 && played < 30600000);
  // Again stops it, and so does leaving
  heard_in->BeginSample(heard_in->m_rows[at].path);
  Click(heard_in->m_rows[at].sample);
  CHECK(!heard_in->m_sample);
  heard_in->BeginSample("/not/there.mid");
  CHECK(!heard_in->m_sample && !heard_in->m_message.empty());
  heard_in->BeginSample(heard_in->m_rows[at].path);
  heard_in->StopSample();
  for (const auto &r : heard_in->m_rows)
    CHECK(r.sample.x > 0 && r.sample.x + r.sample.w <= r.open.x && r.remove.x + r.remove.w <= state_manager->GetStateWidth());
  Start(new SongLibState(NewState()));

  // Goes on with the next ones
  Program(program, works);
  CHECK(Imported({ dir + "/Second.mp3" }) == "Added 1 song");
  setenv("LINTHESIA_AUDIO", "", 1);
  setenv("LINTHESIA_MUSESCORE", s_muse.c_str(), 1);
  SheetMusic::SearchAgain();
  for (int i = 0; i < 250 && !SheetMusic::Available(); ++i)
    SDL_Delay(20);
  REQUIRE(SheetMusic::Available());
}

// Waits for the reading of recordings, and says how it went
static string ReadAll(SongLibState *library) {
  for (int i = 0; i < 500 && (ScoreImport::IsBusy() || AudioLink::IsBusy()); ++i) {
    SDL_Delay(20);
    Frame();
  }
  Frame();
  return library->m_message;
}

static void TestEasyAndSources() {
  const string dir = TestDir() + "/sources", bin = dir + "/bin", program = dir + "/listen", music = MyMusic::Path();
  const string path = getenv("PATH");
  mkdir(dir.c_str(), 0755);
  mkdir(bin.c_str(), 0755);
  const string works = "[ \"$1\" = --cover ] && shift\necho progress 50\ncp '" + Song(Clementi) + "' \"$2\"\n";
  Program(program, works);
  setenv("LINTHESIA_AUDIO", program.c_str(), 1);
  Start(new SongLibState(NewState()));
  SongLibState *library = Is<SongLibState>();
  library->OpenFolder(music);

  // A cover and its simpler version, and the recording stays beside them
  ofstream(dir + "/Duet.mp3") << "ID3" << string(100, 'x');
  MyMusic::QueueDrop(dir + "/Duet.mp3");
  Frame();
  Frame();
  REQUIRE(library->m_audio.IsOpen());
  CHECK(library->m_audio.m_cover_easy.y + library->m_audio.m_cover_easy.h < library->m_audio.m_cancel.y);
  Click(library->m_audio.m_cover_easy);
  CHECK(ReadAll(library) == "Added 2 songs");
  CHECK(Exists(music + "/Duet (piano cover).mid") && Exists(music + "/Duet (piano cover, simpler).mid"));
  CHECK(Read(music + "/Duet.mp3") == Read(dir + "/Duet.mp3"));

  // Dropped again: asked what to make of it
  MyMusic::QueueDrop(music + "/Duet (piano cover).mid");
  Frame();
  Frame();
  REQUIRE(library->m_songs.IsOpen() && library->m_songs.m_recordings == 1);
  LeaveMouse();
  Screenshot("song-again");
  Click(library->m_songs.m_simpler);
  CHECK(!library->m_songs.IsOpen() && library->m_message == "Already there: Duet (piano cover, simpler)");

  // Read again as a piano, from the recording that was kept
  const string heard = dir + "/heard";
  Program(program, "echo \"$@\" >> '" + heard + "'\n" + works);
  MyMusic::QueueDrop(music + "/Duet (piano cover).mid");
  Frame();
  Frame();
  REQUIRE(library->m_songs.IsOpen());
  Click(library->m_songs.m_piano);
  CHECK(ReadAll(library) == "Added 1 song" && Exists(music + "/Duet.mid"));
  CHECK(Lines(heard) == 1 && Read(heard).find("--cover") == string::npos);

  // Without its recording it can't
  ofstream(music + "/Lone (piano cover).mid") << Read(Song(Clementi));
  MyMusic::QueueDrop(music + "/Lone (piano cover).mid");
  Frame();
  Frame();
  REQUIRE(library->m_songs.IsOpen() && library->m_songs.m_recordings == 0);
  Click(library->m_songs.m_piano);
  CHECK(library->m_songs.IsOpen());
  Press(KeyEscape);
  CHECK(!library->m_songs.IsOpen() && Lines(heard) == 1);

  // Simpler, below a hard song
  string hard;
  for (const char *name : { "Classical", "Learning/5_-_Harder" }) {
    if (DIR *d = opendir(Song(name).c_str())) {
      while (struct dirent *ent = readdir(d))
        if (hard.empty() && MyMusic::IsMidiName(ent->d_name) &&
            Playability::OfFile(Song(name) + "/" + ent->d_name).level >= Playability::Grade::Hard)
          hard = Song(name) + "/" + ent->d_name;
      closedir(d);
    }
  }
  REQUIRE(!hard.empty());
  ofstream(music + "/Hard.mid") << Read(hard);
  // Only those that are shown are graded
  const auto grade_all = [&]() {
    vector<bool> shown;
    for (auto &t : library->m_song_tiles) {
      shown.push_back(t.IsVisible());
      t.SetVisible(true);
    }
    for (size_t i = 0; i < 2 * library->m_song_tiles.size(); ++i)
      library->LoadNextDuration();
    for (size_t i = 0; i < shown.size(); ++i)
      library->m_song_tiles[i].SetVisible(shown[i]);
  };
  library->UpdateSongTiles();
  grade_all();
  const auto shown_hard = [&]() {
    for (auto &t : library->m_song_tiles)
      if (t.GetPath() == music + "/Hard.mid")
        return t.IsVisible();
    return false;
  };
  for (int i = 0; i < 20 && !shown_hard(); ++i)
    Press(KeyRight);
  grade_all();
  bool clicked = false;
  for (auto &t : library->m_song_tiles)
    if (t.GetPath() == music + "/Hard.mid") {
      CHECK(t.m_version == Versions::Simpler);
      if (!t.IsVisible())
        break;
      Click(t.GetX() + t.ButtonVersion().x + 5, t.GetY() + t.ButtonVersion().y + 5);
      clicked = true;
      // It changes the tiles
      break;
    }
  if (!clicked)
    library->MakeVersion(music + "/Hard.mid", Versions::Simpler);
  for (int i = 0; i < 5; ++i)
    Frame();
  CHECK(Exists(music + "/Hard (simpler).mid"));
  {
    int easy = 0;
    for (const Uploads::Entry &e : Uploads::List())
      easy += e.origin == Uploads::Simpler && e.source == "Hard.mid";
    CHECK(clicked && easy == 1);
    // Again, it's only told
    library->MakeVersion(music + "/Hard.mid", Versions::Simpler);
    CHECK(library->m_message == "Already there: Hard (simpler)");
    easy = 0;
    for (const Uploads::Entry &e : Uploads::List())
      easy += e.origin == Uploads::Simpler && e.source == "Hard.mid";
    CHECK(easy == 1);
  }
  CHECK(Playability::OfFile(music + "/Hard (simpler).mid").level < Playability::OfFile(music + "/Hard.mid").level);
  library->UpdateSongTiles();
  grade_all();
  for (auto &t : library->m_song_tiles)
    if (t.GetPath() == music + "/Hard (simpler).mid" || t.GetPath() == music + "/Hard.mid")
      CHECK(t.m_version < 0);
  // Fuller, below one that isn't hard: more notes, a level harder, and none taken away
  ofstream(music + "/Plain.mid") << Read(Song("Learning/2_-_Easy/America,_the_Beautiful.mid"));
  library->UpdateSongTiles();
  grade_all();
  bool fuller = false;
  for (auto &t : library->m_song_tiles)
    if (t.GetPath() == music + "/Plain.mid")
      fuller = t.m_version == Versions::Fuller;
  CHECK(fuller);
  library->MakeVersion(music + "/Plain.mid", Versions::Fuller);
  CHECK(library->m_message == "Added Plain (fuller)");
  {
    const Midi plain = Midi::ReadFromFile(music + "/Plain.mid"), full = Midi::ReadFromFile(music + "/Plain (fuller).mid");
    CHECK(full.Notes().size() > plain.Notes().size());
    CHECK(Playability::OfFile(music + "/Plain (fuller).mid").level > Playability::OfFile(music + "/Plain.mid").level);
    Uploads::Entry e;
    CHECK(Uploads::Of(music + "/Plain (fuller).mid", e) && e.origin == Uploads::Fuller && Uploads::OriginText(e) == "Fuller version of a song");
  }
  library->UpdateSongTiles();
  grade_all();
  for (auto &t : library->m_song_tiles)
    if (t.GetPath() == music + "/Plain.mid" || t.GetPath() == music + "/Plain (fuller).mid")
      CHECK(t.m_version < 0);

  // Turned to, to be seen
  const auto shown = [&]() {
    for (auto &t : library->m_song_tiles)
      if (t.GetPath() == music + "/Hard.mid")
        return t.IsVisible();
    return false;
  };
  for (int i = 0; i < 20 && !shown(); ++i)
    Press(KeyRight);
  for (int i = 0; i < 100; ++i)
    Frame();
  LeaveMouse();
  Screenshot("library-versions");

  // Recording: each program is tried, in its order, until one keeps going
  for (const char *tool : { "sh", "nice", "cp", "head", "sleep", "cat", "printf" })
    symlink(g_find_program_in_path(tool), (bin + "/" + tool).c_str());
  setenv("PATH", bin.c_str(), 1);
  AudioCapture::ResetDevices();
  CHECK(AudioCapture::Tools(AudioCapture::Playback).empty() && AudioCapture::Tools(AudioCapture::Microphone).empty());
  CHECK(AudioCapture::Start(AudioCapture::Playback, dir, "x") == AudioCapture::Missing(AudioCapture::Playback));
  Program(bin + "/arecord", "exit 1\n");
  CHECK(AudioCapture::Tools(AudioCapture::Playback).empty() && AudioCapture::Tools(AudioCapture::Microphone) == vector<string>{ "arecord" });
  CHECK(AudioCapture::Start(AudioCapture::Microphone, dir, "x").find("could start") != string::npos && !AudioCapture::IsBusy());

  // Raw sound, faster than it plays: seconds of silence, of noise, and of silence again
  const string recorded = dir + "/recorded";
  const auto records = [&](int before, int sound, int after) {
    return STRING("echo \"$0 $*\" >> '" << recorded << "'\ntrap 'exit 0' INT\n"
                  "head -c " << before * 176400 << " /dev/zero\nhead -c " << sound * 176400 << " /dev/urandom\n"
                  "head -c " << after * 176400 << " /dev/zero\nwhile :; do sleep 0.05; done\n");
  };
  const auto wait_record = [&]() {
    for (int i = 0; i < 300 && AudioCapture::IsBusy(); ++i) {
      SDL_Delay(20);
      Frame();
    }
    // Then it's handed over, and asked about
    Frame();
    Frame();
  };
  Program(bin + "/pw-record", "exit 1\n");
  // Only noise: it goes on until it's stopped
  Program(bin + "/parecord", records(0, 30, 0));
  library->m_record.Open();
  Frame();
  Frame();
  LeaveMouse();
  Screenshot("record-ask");
  Click(library->m_record.m_playback);
  REQUIRE(AudioCapture::IsRecording() && AudioCapture::Tool() == "parecord");
  for (int i = 0; i < 100 && AudioCapture::Seconds() < 30; ++i) {
    SDL_Delay(20);
    Frame();
  }
  CHECK(AudioCapture::IsRecording() && AudioCapture::Heard() && AudioCapture::Silence() < 1);
  LeaveMouse();
  Screenshot("record-going");
  Click(library->m_record.m_stop);
  wait_record();
  CHECK(!AudioCapture::IsBusy() && !library->m_record.IsOpen());
  CHECK(Read(recorded).find("@DEFAULT_MONITOR@") != string::npos && Read(recorded).find("--raw") != string::npos);
  Frame();
  REQUIRE(library->m_audio.IsOpen());
  Press(KeyEscape);
  // Kept as WAV without anything to make it smaller, of all that was heard
  string made;
  for (const string &f : Files(music))
    if (f.compare(0, 9, "Recorded ") == 0)
      made = music + "/" + f;
  REQUIRE(MyMusic::IsAudio(made) && made.substr(made.size() - 4) == ".wav");
  CHECK(Read(made).size() == 44 + 30 * 176400u);
  for (const string &f : Files(music))
    CHECK(f.find(".raw") == string::npos);
  remove(made.c_str());

  // Ends by itself 8 seconds after the song, which can begin late. The silence is cut, but for a second.
  Program(bin + "/parecord", records(20, 5, 30));
  library->m_record.Open();
  Frame();
  Click(library->m_record.m_microphone);
  wait_record();
  CHECK(!library->m_record.IsOpen() && library->m_audio.IsOpen());
  Press(KeyEscape);
  made = "";
  for (const string &f : Files(music))
    if (f.compare(0, 9, "Recorded ") == 0)
      made = music + "/" + f;
  REQUIRE(!made.empty());
  CHECK(Read(made).size() == 44 + 7 * 176400u);
  remove(made.c_str());

  // Only silence is nothing
  Program(bin + "/parecord", records(12, 0, 0));
  library->m_record.Open();
  Frame();
  Click(library->m_record.m_microphone);
  for (int i = 0; i < 20; ++i)
    Frame();
  Click(library->m_record.m_stop);
  wait_record();
  CHECK(library->m_record.IsOpen() && library->m_record.m_message.find("Nothing was heard") == 0);
  Press(KeyEscape);

  // Smaller, with flac. Then read like a dropped recording.
  Program(bin + "/flac", "printf fLaC > \"$3\"\ncat \"$4\" >> \"$3\"\n");
  Program(bin + "/parecord", records(1, 5, 9));
  library->m_record.Open();
  Frame();
  Click(library->m_record.m_playback);
  wait_record();
  REQUIRE(library->m_audio.IsOpen());
  Click(library->m_audio.m_piano);
  CHECK(ReadAll(library) == "Added 1 song");
  REQUIRE(!Uploads::List().empty() && Uploads::List()[0].songs.size() == 1);
  const string song = Uploads::List()[0].songs[0];
  const string base = music + "/" + song.substr(0, song.size() - 4);
  CHECK(song.compare(0, 9, "Recorded ") == 0 && MyMusic::IsAudio(base + ".flac") && !Exists(base + ".wav"));

  // Cancelled, nothing is left
  remove(recorded.c_str());
  Program(bin + "/parecord", records(0, 30, 0));
  library->m_record.Open();
  Frame();
  Click(library->m_record.m_microphone);
  REQUIRE(AudioCapture::IsRecording());
  Click(library->m_record.m_cancel);
  CHECK(!AudioCapture::IsBusy() && !library->m_record.IsOpen() && Exists(recorded));
  CHECK(Read(recorded).find("@DEFAULT_MONITOR@") == string::npos);
  for (int i = 0; i < 50; ++i) {
    SDL_Delay(20);
    Frame();
  }
  for (const string &f : Files(music))
    CHECK(f.compare(0, 9, "Recorded ") != 0 || f == song || f == song.substr(0, song.size() - 4) + ".flac");
  for (const char *tool : { "flac", "parecord", "pw-record", "arecord" })
    remove((bin + "/" + tool).c_str());
  setenv("PATH", path.c_str(), 1);

  // Links: needs yt-dlp and ffmpeg
  setenv("PATH", bin.c_str(), 1);
  CHECK(AudioLink::Program().empty() && AudioLink::Missing() == "yt-dlp and ffmpeg");
  CHECK(AudioLink::IsLink("https://example.com/a") && !AudioLink::IsLink("example.com/a") && !AudioLink::IsLink("https://a b"));
  const string asked = dir + "/asked";
  Program(bin + "/ffmpeg", "exit 1\n");
  Program(bin + "/yt-dlp",
          "echo \"$*\" > '" + asked + "'\nwhile [ $# -gt 1 ]; do [ \"$1\" = -o ] && out=$2; shift; done\n"
          "[ \"$1\" = https://example.com/fails ] && { echo 'ERROR: [generic] fails: Unable to download webpage: HTTP Error 404: Not Found (caused by <HTTPError 404>)' >&2; exit 1; }\n"
          "file=\"${out%/*}/Linked.mp3\"\nprintf ID3xxxxxxxxxxxxxxxx > \"$file\"\necho 'progress  50.0%'\necho \"file $file\"\n");
  setenv("PATH", (bin + ":" + path).c_str(), 1);
  library->m_link.Open();
  Frame();
  TextInput::Begin("not a link", 500, false);
  Click(library->m_link.m_take);
  CHECK(library->m_link.m_message.find("isn't a link") != string::npos);
  TextInput::Begin("https://example.com/fails", 500, false);
  Click(library->m_link.m_take);
  ReadAll(library);
  Frame();
  CHECK(library->m_link.IsOpen() && library->m_link.m_message == "yt-dlp: Unable to download webpage: HTTP Error 404: Not Found");
  // As yt-dlp reads it
  CHECK(Read(asked).find("--match-filter duration <=? 1200 ") != string::npos);
  LeaveMouse();
  Screenshot("link-failed");
  TextInput::Begin("https://example.com/song", 500, false);
  Click(library->m_link.m_take);
  for (int i = 0; i < 200 && library->m_link.IsOpen(); ++i) {
    SDL_Delay(20);
    Frame();
  }
  CHECK(!library->m_link.IsOpen() && Read(asked).find("-- https://example.com/song") != string::npos);
  Frame();
  REQUIRE(library->m_audio.IsOpen());
  // A name of its own: on macOS names are the same whatever their case, and
  // "A song.mid" is there already
  CHECK(!Exists(music + "/Linked.mid"));
  Click(library->m_audio.m_piano);
  CHECK_SAME(ReadAll(library), "Added 1 song");
  CHECK(Exists(music + "/Linked.mid") && MyMusic::IsAudio(music + "/Linked.mp3"));
  CHECK(!Exists(STRING(music << "/.linthesia-link-" << getpid())));

  // Matched to a recording: the one kept beside it, or one from a link
  const string follows = dir + "/follows";
  Program(program, "if [ \"$1\" = --follow ]; then echo \"$@\" >> '" + follows + "'\necho progress 50\n"
                   "echo check 1 note was changed to what was heard\ncp \"$2\" \"$4\"\nexit 0\nfi\n" + works);
  MyMusic::QueueDrop(music + "/Duet (piano cover).mid");
  Frame();
  Frame();
  REQUIRE(library->m_songs.IsOpen());
  Click(library->m_songs.m_match);
  REQUIRE(library->m_songs.IsMatching() && library->m_match == music + "/Duet (piano cover).mid");
  Frame();
  LeaveMouse();
  Screenshot("match-where");
  for (const ButtonState *b : { &library->m_songs.m_file, &library->m_songs.m_record, &library->m_songs.m_link, &library->m_songs.m_kept })
    CHECK(b->y + b->h < library->m_songs.m_cancel.y);
  Click(library->m_songs.m_kept);
  CHECK(!library->m_songs.IsOpen() && library->m_match.empty());
  CHECK(ReadAll(library) == "Added 1 song. Check Duet (piano cover) (as played): 1 note was changed to what was heard");
  CHECK(Read(music + "/Duet (piano cover) (as played).mid") == Read(music + "/Duet (piano cover).mid"));
  CHECK(Read(follows).find("--follow " + music + "/Duet (piano cover).mid " + Held) == 0);
  CHECK(MyMusic::RecordingPath(music + "/Duet (piano cover) (as played).mid") == music + "/Duet.mp3");
  {
    Uploads::Entry e;
    CHECK(Uploads::Of(music + "/Duet (piano cover) (as played).mid", e) && e.origin == Uploads::Matched);
  }

  // Without a kept one, from a link. With the button beside it, not dropped again.
  library->UpdateSongTiles();
  bool has_match = false;
  for (auto &t : library->m_song_tiles) {
    const string name = MyMusic::NameOf(t.GetPath());
    if (name == "Duet (piano cover) (as played)" || name == "Duet (piano cover, simpler)")
      CHECK(!t.m_match);
    if (t.GetPath() != music + "/Lone (piano cover).mid")
      continue;
    has_match = t.m_match;
    for (int i = 0; i < 20 && !t.IsVisible(); ++i)
      Press(KeyRight);
  }
  REQUIRE(has_match);
  for (auto &t : library->m_song_tiles)
    if (t.GetPath() == music + "/Lone (piano cover).mid") {
      REQUIRE(t.IsVisible());
      Frame();
      LeaveMouse();
      Screenshot("library-match");
      Click(t.GetX() + t.ButtonMatch().x + 5, t.GetY() + t.ButtonMatch().y + 5);
      break;
    }
  REQUIRE(library->m_songs.IsMatching() && library->m_match == music + "/Lone (piano cover).mid");
  Frame();
  Click(library->m_songs.m_kept);
  CHECK(library->m_songs.IsMatching());
  Click(library->m_songs.m_link);
  REQUIRE(library->m_link.IsOpen());
  Frame();
  TextInput::Begin("https://example.com/played", 500, false);
  Click(library->m_link.m_take);
  for (int i = 0; i < 200 && (library->m_link.IsOpen() || !library->m_match.empty()); ++i) {
    SDL_Delay(20);
    Frame();
  }
  CHECK(!library->m_audio.IsOpen());
  CHECK(ReadAll(library).find("Added 1 song") == 0 && Exists(music + "/Lone (piano cover) (as played).mid"));
  CHECK(Lines(follows) == 2);

  // Read again and named as the song of before: that entry lets go of it, and deleting it keeps the song
  {
    const string song = music + "/Again [rec].mid";
    ofstream(song) << Read(Song(Clementi));
    const string old_id = Uploads::Add("Again.flac", Uploads::Check, "", { song }, Uploads::Piano);
    remove(song.c_str());  // gone outside of the game
    const string fresh = music + "/Again read.mid";
    ofstream(fresh) << Read(Song("Learning/2_-_Easy/America,_the_Beautiful.mid"));
    SDL_Delay(1100);  // a newer entry
    const string new_id = Uploads::Add("Again.flac", Uploads::Added, "", { fresh }, Uploads::Piano);
    CHECK(rename(fresh.c_str(), song.c_str()) == 0);
    Uploads::Renamed(fresh, song);
    Uploads::Entry old_entry, new_entry;
    for (const Uploads::Entry &e : Uploads::List()) {
      if (e.id == old_id) old_entry = e;
      if (e.id == new_id) new_entry = e;
    }
    CHECK(old_entry.songs.empty() && new_entry.songs == vector<string>{ "Again [rec].mid" });

    // Even if an older entry still lists it, as entries kept from before do
    const string stale_id = Uploads::Add("Again.flac", Uploads::Check, "", {}, Uploads::Piano);
    {
      // As it would be read from the file
      Uploads::Entry stale;
      for (const Uploads::Entry &e : Uploads::List())
        if (e.id == stale_id) stale = e;
      stale.songs = { "Again [rec].mid" };
      stale.when = old_entry.when;
      CHECK(Uploads::Replaced(stale) && !Uploads::Replaced(new_entry));
      Start(new UploadsState(NewState()));
      Is<UploadsState>()->AskRemove(stale);
      CHECK(!Is<UploadsState>()->m_removing && Exists(song));
      CHECK(Is<UploadsState>()->m_message.find("Forgot it") == 0);
    }
    bool kept = false;
    for (const Uploads::Entry &e : Uploads::List())
      kept = kept || (e.id == new_id && e.songs == vector<string>{ "Again [rec].mid" });
    CHECK(kept);
    Start(new SongLibState(NewState()));
    library = Is<SongLibState>();
    library->OpenFolder(music);
  }

  setenv("PATH", path.c_str(), 1);
  setenv("LINTHESIA_AUDIO", "", 1);
}

// While paused, a right click or a double click on a falling note gives it to the other hand, in the file
static void TestHands() {
  const string music = MyMusic::Path(), path = music + "/Hands.mid";
  string data;
  REQUIRE(MyMusic::ReadMidi(Song(Clementi), data));
  const string two = Versions::Make(data);
  REQUIRE(g_file_set_contents(path.c_str(), two.data(), two.size(), 0));
  const string before = Read(path), id = Progress::SongId(Midi::ReadFromFile(path).Notes());

  SharedState state = NewState();
  state.midi = new Midi(Midi::ReadFromFile(path));
  state.song_path = path;
  state.track_properties = TrackStore::Load(*state.midi, true);
  // Played by itself, so nothing is kept of the choice for the next songs
  for (Track::Properties &t : state.track_properties)
    t.mode = Track::ModePlayedAutomatically;
  s_play = new PlayingState(state);
  s_play->m_manager = state_manager;
  s_play->Init();
  state_manager->m_current_state = s_play;
  Step();
  Step();
  s_play->m_state.midi->GoTo(s_play->m_state.midi->TimeOfBeat(8));
  s_play->applyTracks(s_play->m_state.track_properties);
  s_play->m_paused = true;
  Step();
  CHECK(s_play->m_hands_editable == 1 && !s_play->m_hand_editing);
  MoveMouse(10, 10);
  Step();
  // Over the pause
  Screenshot("hands-button");
  Click(s_play->m_hands_button);
  CHECK(s_play->m_hand_editing && s_play->m_paused);
  // Beside Sheet, and those of a section move over
  CHECK(s_play->m_hands_button.x >= s_play->m_sheet_button.x + s_play->m_sheet_button.w || !SheetMusic::Available());
  CHECK(s_play->m_repeat_button.x >= s_play->m_hands_button.x + s_play->m_hands_button.w);

  // A falling note, somewhere on the screen
  const auto find = [&](int &x, int &y) -> const TranslatedNote * {
    for (y = s_play->m_notes_top + 5; y < s_play->m_keyboard->KeysTop(s_play->m_notes_top); y += 4)
      for (x = Layout::ScreenMarginX; x < state_manager->GetStateWidth() - Layout::ScreenMarginX; x += 3)
        if (const TranslatedNote *n = s_play->m_keyboard->FallingNoteAt(Layout::ScreenMarginX, s_play->m_notes_top, s_play->m_notes,
                                                                         s_play->m_show_duration, s_play->m_state.midi->GetSongPositionInMicroseconds(), x, y))
          return n;
    return nullptr;
  };
  int x = 0, y = 0;
  const TranslatedNote *found = find(x, y);
  REQUIRE(found);
  const TranslatedNote note = *found;
  const size_t was = note.track_id;
  const microseconds_t position = s_play->m_state.midi->GetSongPositionInMicroseconds();
  LeaveMouse();
  Screenshot("hands-paused");

  MoveMouse(x, y);
  state_manager->MousePress(MouseRight); Step();
  state_manager->MouseRelease(MouseRight); Step();
  CHECK(s_play->m_hand_message.find("hand's now") != string::npos);
  CHECK(HandEdit::HasBackup(path) && Read(HandEdit::Backup(path)) == before && Read(path) != before);
  CHECK(s_play->m_paused && llabs(s_play->m_state.midi->GetSongPositionInMicroseconds() - position) < 1000);
  LeaveMouse();
  Screenshot("hands-moved");

  // In the file: the same notes at the same times, so all that's known of the song stays with it
  {
    const Midi midi = Midi::ReadFromFile(path);
    CHECK(Progress::SongId(midi.Notes()) == id);
    int moved = 0;
    for (const TranslatedNote &n : midi.Notes())
      if (n.start == note.start && n.note_id == note.note_id)
        moved += n.track_id != was;
    CHECK(moved == 1);
  }

  // And back, with a double click
  int x2 = 0, y2 = 0;
  const TranslatedNote *again = nullptr;
  for (y2 = s_play->m_notes_top + 5; !again && y2 < s_play->m_keyboard->KeysTop(s_play->m_notes_top); y2 += 4)
    for (x2 = Layout::ScreenMarginX; !again && x2 < state_manager->GetStateWidth() - Layout::ScreenMarginX; x2 += 3) {
      const TranslatedNote *n = s_play->m_keyboard->FallingNoteAt(Layout::ScreenMarginX, s_play->m_notes_top, s_play->m_notes,
                                                                   s_play->m_show_duration, s_play->m_state.midi->GetSongPositionInMicroseconds(), x2, y2);
      if (n && n->start == note.start && n->note_id == note.note_id)
        again = n;
    }
  REQUIRE(again);
  MoveMouse(x2 - 3, y2 - 4);
  state_manager->MousePress(MouseLeft); Step();
  state_manager->MouseRelease(MouseLeft); Step();
  state_manager->MousePress(MouseLeft); Step();
  state_manager->MouseRelease(MouseLeft); Step();
  CHECK(Read(path) == before);

  // Not while it plays, and not of the game's own songs
  s_play->m_paused = false;
  MoveMouse(x2 - 3, y2 - 4);
  state_manager->MousePress(MouseRight); Step();
  state_manager->MouseRelease(MouseRight); Step();
  CHECK(Read(path) == before && !s_play->m_hand_editing);
  // Nor while paused, until Hands is chosen again
  s_play->m_paused = true;
  Step();
  state_manager->MousePress(MouseRight); Step();
  state_manager->MouseRelease(MouseRight); Step();
  CHECK(Read(path) == before);
  CHECK(!HandEdit::Why(Midi::ReadFromFile(Song(Clementi)), Song(Clementi)).empty());

  // Back as it was read at first, all of it at once
  s_play->m_paused = true;
  Step();
  Click(s_play->m_hands_button);
  MoveMouse(x, y);
  state_manager->MousePress(MouseRight); Step();
  state_manager->MouseRelease(MouseRight); Step();
  CHECK(Read(path) != before && HandEdit::HasBackup(path));
  LeaveMouse();
  Screenshot("hands-undo");
  Click(s_play->m_hands_undo);
  CHECK(!HandEdit::HasBackup(path) && Read(path) == before && s_play->m_hand_message.find("as they were") != string::npos);

  // Deleted with its song
  g_file_set_contents(HandEdit::Backup(path).c_str(), "x", 1, 0);
  const SongRemoval::Plan plan = SongRemoval::Find({ path }, "");
  CHECK(std::find(plan.files.begin(), plan.files.end(), HandEdit::Backup(path)) != plan.files.end());
  unlink(HandEdit::Backup(path).c_str());

  // A click on Zoom or Octave puts it back as it was at first
  const microseconds_t shown = s_play->m_show_duration;
  s_play->m_paused = false;
  MoveMouse(10, 10);
  Step();
  Click(s_play->m_zoom_in);
  Click(s_play->m_octave_up);
  CHECK(s_play->m_show_duration < shown && s_play->m_note_offset == 12);
  Click(s_play->m_zoom_box);
  Click(s_play->m_octave_box);
  CHECK(s_play->m_show_duration == shown && s_play->m_note_offset == 0);
  s_play->m_paused = true;
}

// A section of a song of the user's can be all that's kept of it, such as a
// recording that caught the start of the next song. Asked first, and undone while paused.
static void TestTrim() {
  const string music = MyMusic::Path(), path = music + "/Trim.mid";
  REQUIRE(g_file_set_contents(path.c_str(), Read(Song(Clementi)).data(), Read(Song(Clementi)).size(), 0));
  const string before = Read(path);
  CHECK(!SongTrim::Why(Song(Clementi)).empty() && SongTrim::Why(path).empty());

  SharedState state = NewState();
  state.midi = new Midi(Midi::ReadFromFile(path));
  state.song_path = path;
  state.track_properties = TrackStore::Load(*state.midi, true);
  for (Track::Properties &t : state.track_properties)
    t.mode = Track::ModePlayedAutomatically;
  s_play = new PlayingState(state);
  s_play->m_manager = state_manager;
  s_play->Init();
  state_manager->m_current_state = s_play;
  Step();
  Step();
  MoveMouse(10, 10);
  Step();
  // Only with a section
  CHECK(s_play->m_trimmable == 1 && s_play->m_trim_button.w == 0);

  const size_t first = 2, last = 5;
  s_play->selectSection(first, last);
  const microseconds_t from = s_play->barStart(first), to = s_play->barEnd(last);
  size_t kept = 0;
  for (const TranslatedNote &n : s_play->m_state.midi->Notes())
    kept += n.start >= from && n.start < to;
  const size_t all = s_play->m_state.midi->Notes().size();
  REQUIRE(kept > 0 && kept < all);
  MoveMouse(10, 10);
  Step();
  REQUIRE(s_play->m_trim_button.w > 0);
  CHECK(s_play->m_trim_button.x >= s_play->m_remember_button.x + s_play->m_remember_button.w);

  // Asked first
  Click(s_play->m_trim_button);
  CHECK(s_play->m_trim_sure && Read(path) == before);
  CHECK(s_play->m_trim_message.find("Bars 3 to 6") != string::npos);
  Screenshot("trim-sure");
  // Another section asks again
  s_play->selectSection(first, last + 1);
  Step();
  CHECK(!s_play->m_trim_sure);
  s_play->selectSection(first, last);
  Step();
  Click(s_play->m_trim_button);
  REQUIRE(s_play->m_trim_sure);
  MoveMouse(s_play->m_trim_button.x + 5, s_play->m_trim_button.y + 5);
  MouseDown();
  MouseUp();
  Frame();
  Frame();
  s_play = Is<PlayingState>();
  REQUIRE(s_play);
  Step();

  // Only the notes that began in it, from the start
  CHECK(SongTrim::HasBackup(path) && Read(SongTrim::Backup(path)) == before && Read(path) != before);
  {
    const Midi midi = Midi::ReadFromFile(path);
    CHECK(midi.Notes().size() == kept);
    CHECK(midi.Tracks().size() == Midi::ReadFromFile(Song(Clementi)).Tracks().size());
    CHECK(midi.Notes().begin()->start - midi.TimeOfBeat(0) < to - from);
  }
  CHECK(!s_play->m_state.section.active && s_play->m_trim_message_left > 0);
  CHECK(s_play->m_trim_message.find("Trimmed") == 0);
  CHECK(s_play->m_state.midi->Notes().size() == kept);

  // Undone while paused, all of it
  s_play->m_paused = true;
  MoveMouse(10, 10);
  Step();
  REQUIRE(s_play->m_trim_button.w > 0);
  Screenshot("trim-undo");
  MoveMouse(s_play->m_trim_button.x + 5, s_play->m_trim_button.y + 5);
  MouseDown();
  MouseUp();
  Frame();
  Frame();
  s_play = Is<PlayingState>();
  REQUIRE(s_play);
  CHECK(!SongTrim::HasBackup(path) && Read(path) == before);
  CHECK(s_play->m_state.midi->Notes().size() == all);

  // Deleted with its song
  g_file_set_contents(SongTrim::Backup(path).c_str(), "x", 1, 0);
  const SongRemoval::Plan plan = SongRemoval::Find({ path }, "");
  CHECK(std::find(plan.files.begin(), plan.files.end(), SongTrim::Backup(path)) != plan.files.end());
  unlink(SongTrim::Backup(path).c_str());
  unlink(path.c_str());
}

// A track of a song of the user's can be played by another instrument, kept in the song
static void TestInstrument() {
  const string music = MyMusic::Path(), path = music + "/Instrument.mid";
  const string original = Read(Song(TEST_MUSIC "Band.mid"));
  REQUIRE(g_file_set_contents(path.c_str(), original.data(), original.size(), 0));

  SharedState state = NewState();
  state.midi = new Midi(Midi::ReadFromFile(path));
  state.song_path = path;
  Start(new TrackSelectionState(state));
  TrackSelectionState *tracks = Is<TrackSelectionState>();
  REQUIRE(tracks);

  // Not of drums
  TrackTile *tile = nullptr;
  for (TrackTile &t : tracks->m_track_tiles) {
    const MidiTrack &track = tracks->m_state.midi->Tracks()[t.GetTrackId()];
    CHECK(t.m_instrument_changeable == (!track.IsPercussion() && !track.Notes().empty()));
    if (!tile && t.m_instrument_changeable && track.InstrumentId() != 19)
      tile = &t;
  }
  REQUIRE(tile);
  const size_t id = tile->GetTrackId();
  // Various says which
  for (const MidiTrack &t : tracks->m_state.midi->Tracks())
    if (t.InstrumentId() == InstrumentIdVarious && !t.Programs().empty())
      CHECK(SongInstrument::Name(t).find("Various: " + InstrumentNames[t.Programs()[0]]) == 0);
  CHECK(!SongInstrument::Changed(path, *tracks->m_state.midi, id));
  const size_t notes = tracks->m_state.midi->Tracks()[id].Notes().size();

  const ButtonState b = tile->ButtonInstrument();
  Click(tile->GetX() + b.x + b.w / 2, tile->GetY() + b.y + b.h / 2);
  REQUIRE(tracks->m_instrument_track == static_cast<int>(id));
  Frame();
  LeaveMouse();
  Screenshot("instrument-picker");

  // Escape leaves it as it was
  Press(KeyEscape);
  CHECK(tracks->m_instrument_track == -1 && Read(path) == original);

  // The church organ, in the file
  Click(tile->GetX() + b.x + b.w / 2, tile->GetY() + b.y + b.h / 2);
  Frame();
  const vector<int> &choices = SongInstrument::Choices();
  const size_t organ = std::find(choices.begin(), choices.end(), 19) - choices.begin();
  REQUIRE(organ < choices.size() && organ < tracks->m_instrument_buttons.size());
  Click(tracks->m_instrument_buttons[organ]);
  CHECK(tracks->m_instrument_track == -1 && tracks->m_instrument_error.empty());
  CHECK(tracks->m_state.midi->Tracks()[id].InstrumentId() == 19);
  {
    const Midi midi = Midi::ReadFromFile(path);
    CHECK(midi.Tracks()[id].InstrumentId() == 19 && midi.Tracks()[id].Notes().size() == notes);
    CHECK(Progress::SongId(midi.Notes()) == Progress::SongId(Midi::ReadFromFile(Song(TEST_MUSIC "Band.mid")).Notes()));
  }
  LeaveMouse();
  Screenshot("instrument-changed");

  // And back as the song has it, which needs no copy any more
  CHECK(Read(SongInstrument::Backup(path)) == original && SongInstrument::Changed(path, *tracks->m_state.midi, id));
  {
    TrackTile &t = tracks->m_track_tiles[0];
    for (TrackTile &each : tracks->m_track_tiles)
      if (each.GetTrackId() == id)
        t = each;
    const ButtonState ib = t.ButtonInstrument();
    Click(t.GetX() + ib.x + ib.w / 2, t.GetY() + ib.y + ib.h / 2);
  }
  REQUIRE(tracks->m_instrument_track == static_cast<int>(id) && tracks->m_instrument_changed);
  Frame();
  Screenshot("instrument-revert");
  Click(tracks->m_instrument_revert);
  CHECK(tracks->m_instrument_track == -1 && tracks->m_instrument_error.empty());
  CHECK(Read(path) == original && !Exists(SongInstrument::Backup(path)));
  CHECK(tracks->m_state.midi->Tracks()[id].InstrumentId() != 19);

  // A song of the game: remembered, and the file is as it was
  {
    const string game = Song(Clementi), game_data = Read(game);
    Midi *midi = SongLibState::ReadSong(game);
    REQUIRE(midi);
    size_t hand = 0;
    while (hand < midi->Tracks().size() && midi->Tracks()[hand].Notes().empty())
      ++hand;
    REQUIRE(hand < midi->Tracks().size() && SongInstrument::Why(game, *midi, hand).empty() && !SongInstrument::InFile(game));
    CHECK(SongInstrument::Set(game, *midi, hand, 24).empty() && midi->Tracks()[hand].InstrumentId() == 24);
    CHECK(Read(game) == game_data && SongInstrument::Changed(game, *midi, hand));
    delete midi;
    midi = SongLibState::ReadSong(game);
    CHECK(midi->Tracks()[hand].InstrumentId() == 24);
    CHECK(SongInstrument::Revert(game, hand, *midi).empty() && !SongInstrument::Changed(game, *midi, hand));
    CHECK(!SongInstrument::AnyChanged(game, *midi));

    // All of them at once
    size_t other = hand + 1;
    while (other < midi->Tracks().size() && midi->Tracks()[other].Notes().empty())
      ++other;
    REQUIRE(other < midi->Tracks().size());
    CHECK(SongInstrument::Set(game, *midi, hand, 24).empty() && SongInstrument::Set(game, *midi, other, 40).empty());
    CHECK(SongInstrument::AnyChanged(game, *midi) && SongInstrument::RevertAll(game, *midi).empty());
    CHECK(!SongInstrument::AnyChanged(game, *midi) && Read(game) == game_data);
    delete midi;
    midi = SongLibState::ReadSong(game);
    CHECK(midi->Tracks()[hand].InstrumentId() != 24);
    delete midi;
  }

  // Hands linked, or each with its own instrument: split on one channel,
  // untied, the left hand gets one of its own
  {
    // The first song of the game with a piano track that can be split
    string game;
    Midi *midi = nullptr;
    size_t split = 0;
    for (const char *folder : { "Learning/1_-_Very_Easy/", "Learning/2_-_Easy/", "Learning/3_-_Medium/", "Classical/" }) {
      GDir *dir = g_dir_open(Song(folder).c_str(), 0, nullptr);
      while (const char *name = dir ? g_dir_read_name(dir) : nullptr) {
        delete midi;
        game = Song(string(folder) + name);
        try {
          midi = SongLibState::ReadSong(game);
        }
        catch (...) {
          midi = nullptr;
        }
        for (split = 0; midi && split < midi->Tracks().size() && !midi->CanSplit(split); ++split) {}
        if (midi && split < midi->Tracks().size())
          break;
      }
      if (dir)
        g_dir_close(dir);
      if (midi && split < midi->Tracks().size())
        break;
    }
    REQUIRE(midi && split < midi->Tracks().size() && midi->Split(split, 60));
    size_t right = 0, left = 0;
    REQUIRE(SongInstrument::Hands(*midi, right, left));
    const auto channel = [&](size_t t) { return midi->Tracks()[t].Notes().begin()->channel; };
    CHECK(channel(right) == channel(left) && SongInstrument::Linked(*midi));

    // Tied, both change
    CHECK(SongInstrument::Set(game, *midi, left, 24).empty());
    CHECK(midi->Tracks()[right].InstrumentId() == 24);
    CHECK(SongInstrument::RevertAll(game, *midi).empty());

    // Untied: the left hand moves, and keeps its own
    CHECK(SongInstrument::SetLinked(game, *midi, false).empty() && !SongInstrument::Linked(*midi));
    SongInstrument::ApplyHands(*midi);
    CHECK(midi->MovedChannel() >= 0 && channel(left) == midi->MovedChannel() && channel(right) != channel(left));
    CHECK(midi->Tracks()[left].InstrumentId() == midi->Tracks()[right].InstrumentId());
    CHECK(SongInstrument::Set(game, *midi, left, 40).empty());
    CHECK(midi->Tracks()[left].InstrumentId() == 40 && midi->Tracks()[right].InstrumentId() != 40);
    CHECK(SongInstrument::Changed(game, *midi, left) && !SongInstrument::Changed(game, *midi, right));
    // A voice from the piano goes only to the hand that's played
    vector<Track::Properties> tracks(midi->Tracks().size());
    tracks[right].mode = Track::ModeYouPlay;
    tracks[left].mode = Track::ModePlayedAutomatically;
    CHECK(TrackStore::PianoChannels(*midi, tracks) == set<int>{ channel(right) });
    CHECK(TrackStore::PartProgram(*midi, tracks) == midi->Tracks()[right].InstrumentId());

    // Read again, as it was left
    delete midi;
    midi = SongLibState::ReadSong(game);
    REQUIRE(midi->Split(split, 60));
    SongInstrument::ApplyHands(*midi);
    CHECK(SongInstrument::Hands(*midi, right, left) && midi->Tracks()[left].InstrumentId() == 40);

    // Tied again: one channel, one instrument
    CHECK(SongInstrument::SetLinked(game, *midi, true).empty() && SongInstrument::Linked(*midi));
    delete midi;
    midi = SongLibState::ReadSong(game);
    REQUIRE(midi->Split(split, 60));
    SongInstrument::ApplyHands(*midi);
    CHECK(SongInstrument::Hands(*midi, right, left) && channel(right) == channel(left));
    CHECK(midi->Tracks()[left].InstrumentId() == midi->Tracks()[right].InstrumentId());
    tracks.assign(midi->Tracks().size(), Track::Properties());
    tracks[right].mode = Track::ModeYouPlay;
    CHECK(TrackStore::PianoChannels(*midi, tracks) == set<int>{ channel(right) });
    CHECK(SongInstrument::RevertAll(game, *midi).empty());
    delete midi;
  }

  // Every track of a song of the user's back at once, as it was
  {
    Midi mine = Midi::ReadFromFile(path);
    vector<size_t> two;
    for (size_t i = 0; i < mine.Tracks().size() && two.size() < 2; ++i)
      if (SongInstrument::Why(path, mine, i).empty())
        two.push_back(i);
    REQUIRE(two.size() == 2);
    CHECK(SongInstrument::Set(path, mine, two[0], 19).empty() && SongInstrument::Set(path, mine, two[1], 40).empty());
    CHECK(SongInstrument::AnyChanged(path, mine) && Read(path) != original);
    CHECK(SongInstrument::RevertAll(path, mine).empty());
    CHECK(Read(path) == original && !SongInstrument::AnyChanged(path, mine));
  }

  // A song that never says which: from the start
  SongFile::File file;
  REQUIRE(SongFile::ReadFile(path, file));
  for (vector<SongFile::Event> &events : file.tracks)
    events.erase(std::remove_if(events.begin(), events.end(), [](const SongFile::Event &e) {
      return e.bytes.size() == 2 && (static_cast<unsigned char>(e.bytes[0]) & 0xF0) == 0xC0;
    }), events.end());
  REQUIRE(SongFile::Replace(path, SongFile::Write(file)));
  {
    Midi plain = Midi::ReadFromFile(path);
    CHECK(SongInstrument::Set(path, plain, id, 40).empty());
    CHECK(Midi::ReadFromFile(path).Tracks()[id].InstrumentId() == 40);
  }
  unlink(path.c_str());
  Start(new SongLibState(NewState()));
}

static void TestPicker() {
  const string dir = TestDir() + "/picked", picker = TestDir() + "/picker", music = MyMusic::Path();
  mkdir(dir.c_str(), 0755);
  ofstream(dir + "/Pick one.mid") << Read(Song(Sonatina)) << "   ";
  ofstream(dir + "/Pick two.mid") << Read(Song(Clementi)) << "   ";

  Start(new SongLibState(NewState()));
  SongLibState *library = Is<SongLibState>();
  library->OpenFolder(music);
  Frame();
  CHECK(!FilePicker::Start("/"));
  ClickAction(SongTile::AddMusic);
  CHECK(library->m_message.find("Drop files") == 0);

  const auto wait = [&] {
    for (int i = 0; i < 200 && FilePicker::IsOpen(); ++i)
      SDL_Delay(20);
    Frame();
  };
  setenv("LINTHESIA_PICKER", picker.c_str(), 1);
  Program(picker, "echo '" + dir + "/Pick one.mid'\necho '" + dir + "/Pick two.mid'\necho warning\n");
  ClickAction(SongTile::AddMusic);
  wait();
  CHECK(library->m_message == "Added 2 songs" && Exists(music + "/Pick one.mid") && Exists(music + "/Pick two.mid"));

  // Cancelled
  Program(picker, "echo '" + dir + "/Pick one.mid'\nexit 1\n");
  const size_t before = Uploads::List().size();
  library->OpenFolder(music);
  Frame();
  ClickAction(SongTile::AddMusic);
  wait();
  CHECK(Uploads::List().size() == before && FilePicker::Take().empty());
  setenv("LINTHESIA_PICKER", "", 1);
}

static void TestFolders() {
  // Different ones, that stay the same when others come and go
  const vector<string> shipped = { "Drills", "Classical", "Keyboard_Classics", "Learning" };
  const vector<int> colors = TileIcons::FolderColors(shipped);
  CHECK(set<int>(colors.begin(), colors.end()).size() == shipped.size() && !count(colors.begin(), colors.end(), TileIcons::NoColor));
  vector<string> more = shipped;
  for (const char *n : { "Jazz", "Opera", "Zither" })
    more.push_back(n);
  const vector<int> all = TileIcons::FolderColors(more);
  CHECK(set<int>(all.begin(), all.end()).size() == more.size() && equal(colors.begin(), colors.end(), all.begin()));
  CHECK(TileIcons::FolderColors({ "Learning" })[0] == colors[3]);
  for (int i = 0; i < 40; ++i)
    more.push_back(STRING("Folder " << i));
  for (int c : TileIcons::FolderColors(more))
    CHECK(c >= 0 && c < TileIcons::ColorCount);
  CHECK(TileIcons::FolderColors({}).empty());

  Start(new SongLibState(NewState(), true));
  SongLibState *library = Is<SongLibState>();
  set<int> seen;
  int folders = 0, special = 0;
  for (const auto &t : library->m_song_tiles) {
    special += t.m_my_music;
    CHECK(!t.m_my_music || t.GetPath() == MyMusic::Path());
    CHECK(t.HasOutside() == !t.GetPath().empty());
    if (t.IsDir() && !t.GetPath().empty() && !t.m_my_music) {
      ++folders;
      seen.insert(t.m_color);
    }
  }
  CHECK(special == 1 && folders >= 3 && static_cast<int>(seen.size()) == folders);
  LeaveMouse();
  Screenshot("home");
  const Appearance::Theme theme = Appearance::GetTheme();
  Appearance::SetTheme(Appearance::Light);
  Screenshot("home-light");
  Appearance::SetTheme(theme);

  // The arrow opens it there, and not in the game
  Program(TestDir() + "/" + Opener, "echo \"$@\" >> '" + s_opened + "'\n");
  ofstream(s_opened, ios::trunc).close();
  const auto find = [&](const string &path) -> SongTile & {
    library->m_current_page = 0;
    library->UpdateSongTilesPage();
    for (int page = 0; page < 20; ++page) {
      for (auto &t : library->m_song_tiles)
        if (t.IsVisible() && t.GetPath() == path)
          return t;
      Press(KeyRight);
    }
    REQUIRE(!"the tile is there");
    return library->m_song_tiles[0];
  };
  const auto open = [&](const string &path) {
    const SongTile &t = find(path);
    const ButtonState b = t.ButtonOutside();
    Click(t.GetX() + b.x + b.w / 2, t.GetY() + b.y + b.h / 2);
  };
  const string home = library->m_current_path;
  open(MyMusic::Path());
  CHECK(Opened(1) && Read(s_opened) == MyMusic::Path() + "\n" && library->m_current_path == home);
  CHECK(library->m_message == "Opened in the file manager");
  open(home + "/Drills");
  CHECK(Opened(2) && library->m_current_path == home);

  // Also inside, where it's beside Rename
  library->OpenFolder(MyMusic::Path());
  Frame();
  for (auto &t : library->m_song_tiles) {
    const ButtonState o = t.ButtonOutside(), r = t.ButtonRename();
    CHECK(o.y + o.h <= r.y);
    CHECK(!t.m_my_music && (t.HasOutside() == (t.IsDir() && !t.GetPath().empty())));
  }
  open(MyMusic::Path() + "/Many");
  CHECK(Opened(3) && library->m_current_path == MyMusic::Path() && !library->m_rename.IsOpen());

  // The rest of the tile still opens it here
  const SongTile &many = find(MyMusic::Path() + "/Many");
  Click(many.GetX() + 150, many.GetY() + 40);
  CHECK(library->m_current_path == MyMusic::Path() + "/Many" && Lines(s_opened) == 3);

  // Colors at every depth: folders differ from those beside them,
  // and songs have the one their folder had before it was opened
  size_t songs = 0, depth_reached = 0;
  const function<void(const string &, int, size_t)> walk = [&](const string &path, int expected, size_t depth) {
    library->OpenFolder(path);
    CHECK(library->FolderColor() == expected);
    depth_reached = max(depth_reached, depth);
    vector<pair<string, int> > inside;
    set<int> different;
    for (const auto &t : library->m_song_tiles) {
      if (t.GetPath().empty())
        CHECK(t.m_color == TileIcons::NoColor);
      else if (t.m_my_music)
        continue;
      else if (t.IsDir()) {
        CHECK(t.m_color >= 0 && t.m_color < TileIcons::ColorCount);
        inside.push_back(make_pair(t.GetPath(), t.m_color));
        different.insert(t.m_color);
      }
      else {
        CHECK(t.m_color == expected);
        ++songs;
      }
    }
    CHECK(different.size() == min<size_t>(inside.size(), TileIcons::ColorCount));
    for (const auto &f : inside)
      walk(f.first, f.second, depth + 1);
  };
  walk(MUSICDIR, TileIcons::NoColor, 0);
  walk(MyMusic::Path(), TileIcons::MyMusicColor, 0);
  CHECK(songs > 300 && depth_reached >= 2);

  // One that can't be read, or is gone
  library->OpenFolder("/not/there");
  CHECK(library->FolderColor() == TileIcons::NoColor && library->m_song_tiles.empty());

  for (const char *f : { "Drills", "Learning", "Classical" }) {
    library->OpenFolder(Song(f));
    Frame();
    LeaveMouse();
    Screenshot(STRING("colors-" << f));
  }
  library->OpenFolder(MyMusic::Path());
  Frame();
  Screenshot("colors-my-music");
}

int main(int argc, char **argv) {
  const string dir = TestDir();
  s_muse = dir + "/muse";
  s_log = dir + "/converted";
  s_opened = dir + "/opened";
  Works();
  Program(dir + "/" + Opener, "echo \"$@\" >> '" + s_opened + "'\n");
  setenv("PATH", (dir + ":" + getenv("PATH")).c_str(), 1);
  setenv("LINTHESIA_MUSESCORE", s_muse.c_str(), 1);

  TestSnap();
  TestKey();
  TestTape();
  int songs = 0;
  TestSongs(MUSICDIR, songs);
  CHECK(songs > 300);

  StartGame(argc, argv);
  for (int i = 0; i < 250 && !SheetMusic::Available(); ++i)
    SDL_Delay(20);
  REQUIRE(SheetMusic::Available());
  TestTracks();
  TestMake();
  TestFreePlay();
  TestLibrary();
  TestImport();
  TestPhotoCheck();
  TestGutter();
  TestPhotos();
  TestJoin();
  TestUploads();
  TestRename();
  TestMissingPanel();
  TestAudio();
  TestRemove();
  TestPicker();
  TestFolders();
  TestEasyAndSources();
  TestHands();
  TestMeasures();
  TestTimes();
  TestView();
  TestBundled();
  TestMissing();
  TestTrim();
  TestInstrument();
  Finish();
}
