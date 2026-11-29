// Sheet music, made by a program that stands in for MuseScore

#include "harness.h"
#include "Notation.h"
#include "SheetMusic.h"
#include <dirent.h>
#include <random>
#include <sstream>
#include <sys/stat.h>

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
  Program(TestDir() + "/xdg-open", "sleep 2\necho closed >> '" + s_opened + "-viewer'\n");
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
  library->OpenFolder(Song("Keyboard_Classics"));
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

  // The folder isn't one of songs
  library->OpenFolder(MyMusic::Path());
  for (const auto &t : library->m_song_tiles)
    CHECK(t.GetPath().find("Sheet Music") == string::npos);
}

int main(int argc, char **argv) {
  const string dir = TestDir();
  s_muse = dir + "/muse";
  s_log = dir + "/converted";
  s_opened = dir + "/opened";
  Works();
  Program(dir + "/xdg-open", "echo \"$@\" >> '" + s_opened + "'\n");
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
  TestMake();
  TestFreePlay();
  TestLibrary();
  Finish();
}
