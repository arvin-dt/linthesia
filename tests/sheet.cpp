// Sheet music, made by a program that stands in for MuseScore

#include "harness.h"
#include "Notation.h"
#include "SheetMusic.h"
#include "SheetPages.h"
#include "SheetView.h"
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
  const int keys_top = s_play->m_keyboard->KeysTop(s_play->m_notes_top), screen = state_manager->GetStateHeight();
  glReadPixels(20, screen - 1 - (s_play->m_notes_top + 10), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, above);
  CHECK(above[0] < 20 && above[1] < 20 && above[2] < 20);
  bool white = false;
  for (int x = 200; x < 300; ++x) {
    glReadPixels(x, screen - 1 - (s_play->CalcKeyboardHeight() - 6), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, keys);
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
  state_manager->KeyPress(KeySheet);
  Step();
  CHECK(!s_play->m_sheet.IsOn() && s_play->m_notes_top == 0 && s_play->m_keyboard->m_height == total);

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
  TestMeasures();
  TestTimes();
  TestView();
  TestMissing();
  Finish();
}
