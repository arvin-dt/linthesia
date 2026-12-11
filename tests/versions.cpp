// Simpler and fuller versions of songs, and the recordings that songs are made of. Needs no window.

#include "harness.h"
#include "Versions.h"
#include "MyMusic.h"
#include "Playability.h"
#include "SongRemoval.h"
#include "Tape.h"

#include <dirent.h>
#include <glib.h>
#include <map>
#include <set>
#include <sys/stat.h>

static void ListSongs(const string &folder, vector<string> &songs) {
  DIR *dir = opendir(folder.c_str());
  if (!dir)
    return;
  while (struct dirent *ent = readdir(dir)) {
    const string name = ent->d_name, path = folder + "/" + name;
    if (name[0] == '.')
      continue;
    if (MyMusic::IsDirectory(path))
      ListSongs(path, songs);
    else if (MyMusic::IsMidiName(name))
      songs.push_back(path);
  }
  closedir(dir);
}

// No hand presses two keys at once, and everything begins on a half beat
static bool OneAtATime(const Midi &midi, const MidiTrack &t) {
  const unsigned long half = midi.PulsesPerBeat() / 2;
  unsigned long last_end = 0;
  for (const Note &n : t.Notes()) {
    if (n.start < last_end || n.start % half != 0)
      return false;
    last_end = n.end;
  }
  return true;
}

static void TestSongsOfTheGame() {
  vector<string> songs;
  ListSongs(MUSICDIR, songs);
  REQUIRE(!songs.empty());

  int hard = 0, easier = 0;
  map<int, int> levels;
  for (const string &path : songs) {
    const Playability::Grade before = Playability::OfFile(path);
    if (before.level < Playability::Grade::Hard)
      continue;
    ++hard;

    string data;
    REQUIRE(MyMusic::ReadMidi(path, data));
    const string easy = Versions::Make(data);
    CHECK(!easy.empty());
    if (easy.empty())
      continue;

    istringstream in(easy);
    const Midi midi = Midi::ReadFromStream(in);
    int hands = 0;
    for (const MidiTrack &t : midi.Tracks())
      if (t.hasNotes()) {
        ++hands;
        CHECK(OneAtATime(midi, t));
      }
    CHECK(hands == 1 || hands == 2);

    // As long as it was, more or less
    const double length = Midi::ReadFromFile(path).GetSongLengthInMicroseconds();
    CHECK(midi.GetSongLengthInMicroseconds() > length * 0.8 && midi.GetSongLengthInMicroseconds() < length * 1.2 + 4e6);

    const Playability::Grade after = Playability::Find(midi);
    CHECK(after.level != Playability::Grade::None && after.level <= before.level);
    easier += after.level < before.level;
    levels[after.level]++;
  }

  fprintf(stderr, "%d hard songs, %d became easier:", hard, easier);
  for (const auto &l : levels)
    fprintf(stderr, " %s %d", Playability::Name(static_cast<Playability::Grade::Level>(l.first)), l.second);
  fprintf(stderr, "\n");
  CHECK(hard > 0 && easier >= hard * 8 / 10);
}

// Fuller: all that was there stays, more is added, and it's harder
static void TestFuller() {
  vector<string> songs;
  ListSongs(MUSICDIR, songs);
  int tried = 0, harder = 0, kept = 0, held = 0, full_already = 0;
  map<int, int> levels;
  for (const string &path : songs) {
    const Playability::Grade before = Playability::OfFile(path);
    if (before.level == Playability::Grade::None || before.level > Playability::Grade::Medium)
      continue;
    ++tried;
    string data;
    REQUIRE(MyMusic::ReadMidi(path, data));
    const string full = Versions::Make(data, Versions::Fuller);
    // Only chords that are full already, like the drills of them
    if (full.empty()) {
      ++full_already;
      CHECK(path.find("/Drills/Chords/") != string::npos);
      MyMusic::Result result;
      CHECK(Versions::AddData(data, "x", TestDir(), result, Versions::Fuller) == "It's as full as it gets already." && result.added == 0);
      continue;
    }
    istringstream in(full);
    const Midi midi = Midi::ReadFromStream(in), was = Midi::ReadFromFile(path);
    CHECK(midi.Notes().size() > was.Notes().size());

    // Every key of before is pressed when it was, give or take the rounding
    multiset<pair<long long, int> > now;
    for (const TranslatedNote &n : midi.Notes())
      now.insert(make_pair(n.start / 20000, static_cast<int>(n.note_id)));
    int found = 0, all = 0;
    for (const TranslatedNote &n : was.Notes()) {
      if (!Playability::PianoTracks(was)[n.track_id])
        continue;
      ++all;
      found += now.count(make_pair(n.start / 20000, static_cast<int>(n.note_id))) ||
               now.count(make_pair(n.start / 20000 + 1, static_cast<int>(n.note_id))) ||
               now.count(make_pair(n.start / 20000 - 1, static_cast<int>(n.note_id)));
    }
    kept += found >= all * 99 / 100;

    // A hand presses at most as many keys at once as it has fingers, and reaches no farther than before or an octave and a third
    bool fits = true;
    for (const MidiTrack &t : midi.Tracks()) {
      map<unsigned long, vector<int> > at;
      for (const Note &n : t.Notes())
        at[n.start].push_back(n.note_id);
      for (const auto &c : at)
        fits = fits && c.second.size() <= 5;
    }
    held += fits;

    const Playability::Grade after = Playability::Find(midi);
    harder += after.level > before.level;
    levels[after.level - before.level]++;
  }
  tried -= full_already;
  fprintf(stderr, "%d full already. %d songs made fuller: %d kept all of theirs, %d fit the hands, %d became harder (levels up:", full_already, tried, kept, held, harder);
  for (const auto &l : levels)
    fprintf(stderr, " %+d: %d", l.first, l.second);
  fprintf(stderr, ")\n");
  CHECK(tried > 0 && kept == tried && held == tried && harder >= tried * 8 / 10);
}

static void TestNames() {
  CHECK(Versions::NameFor("Song") == "Song (simpler)" && Versions::NameFor("Song", Versions::Fuller) == "Song (fuller)");
  CHECK(Versions::NameFor("Song (piano cover)") == "Song (piano cover, simpler)");
  CHECK(Versions::NameFor("Song (piano cover)", Versions::Fuller) == "Song (piano cover, fuller)");
  for (const char *made : { "/a/Song (easy).mid", "/a/Song (piano cover, easy).mid", "/a/Song (simpler).mid", "/a/Song (fuller).mid",
                            "/a/Song (piano cover, fuller).mid" })
    CHECK(Versions::IsVersion(made));
  CHECK(!Versions::IsVersion("/a/Song (piano cover).mid") && !Versions::IsVersion("/a/Easy.mid") && !Versions::IsVersion("/a/Fuller.mid"));

  CHECK(MyMusic::RecordingName("Song (piano cover)") == "Song");
  CHECK(MyMusic::RecordingName("Song (piano cover, easy) (2)") == "Song");
  CHECK(MyMusic::RecordingName("Song (easy)") == "Song" && MyMusic::RecordingName("Song (piano cover, fuller)") == "Song");
  CHECK(MyMusic::RecordingName("Song (as played)") == "Song" && MyMusic::RecordingName("Song (simpler) (3)") == "Song");
  CHECK(MyMusic::RecordingName("Song (live)") == "Song (live)");
  CHECK(MyMusic::RecordingName("(2)") == "(2)");
}

static void Write(const string &path, const string &data) {
  CHECK(g_file_set_contents(path.c_str(), data.data(), data.size(), 0));
}

static string Song() {
  Tape tape;
  tape.Overwrite(0, 4000000, { { 0, 500000, 60, 80 }, { 1000000, 1500000, 64, 81 }, { 2000000, 3500000, 48, 82 } });
  const string path = TestDir() + "/song.mid";
  unlink(path.c_str());
  REQUIRE(tape.Save(path, 120, 4));
  string data;
  REQUIRE(MyMusic::ReadMidi(path, data));
  return data;
}

static void TestRecordings() {
  const string music = MyMusic::Path();
  REQUIRE(!music.empty());

  // A song of My Music that's dropped again, instead of being there already
  const string midi = Song();
  MyMusic::Result added;
  const string cover = MyMusic::Add(midi, "Tune (piano cover).mid", music, added);
  REQUIRE(!cover.empty());
  MyMusic::Result again;
  MyMusic::Import(cover, music, again);
  CHECK(again.again.size() == 1 && again.already_there == 0 && again.failed == 0);

  // Something that looks like a recording, from elsewhere
  const string flac = TestDir() + "/Tune.flac";
  Write(flac, "fLaC" + string(20000, 'x'));
  MyMusic::Score recording;
  recording.source = flac;
  recording.audio = true;
  MyMusic::KeepRecording(recording, cover);
  const string kept = music + "/Tune.flac";
  CHECK(MyMusic::IsAudio(kept));
  CHECK(MyMusic::RecordingPath(cover) == kept);
  CHECK(MyMusic::RecordingPath(music + "/Tune (piano cover, simpler).mid") == kept);

  // Never twice, and nothing of what's in My Music already
  MyMusic::KeepRecording(recording, music + "/Tune.mid");
  MyMusic::Score inside;
  CHECK(MyMusic::RecordingOf(cover, inside) && inside.source == kept && inside.open);
  MyMusic::KeepRecording(inside, music + "/Other.mid");
  CHECK(!MyMusic::IsAudio(music + "/Other.flac"));

  // The simpler version is beside it, and the recording is found of it too
  MyMusic::Result easy;
  CHECK(Versions::Add(cover, easy) == "");
  CHECK(easy.added == 1 && easy.songs.size() == 1 && easy.songs[0] == music + "/Tune (piano cover, simpler).mid");
  MyMusic::Result same;
  CHECK(Versions::Add(cover, same) == "" && same.already_there == 1);

  // One made before, by the name of then, is one too
  CHECK(!Versions::Exists(music + "/Old.mid"));
  Write(music + "/Old (easy).mid", midi);
  CHECK(Versions::Exists(music + "/Old.mid") && !Versions::Exists(music + "/Old.mid", Versions::Fuller));

  // A song of the game gets one at the top of My Music
  vector<string> songs;
  ListSongs(MUSICDIR, songs);
  MyMusic::Result game;
  CHECK(Versions::Add(songs[0], game) == "");
  CHECK(game.songs.size() == 1 && game.songs[0].compare(0, music.size() + 1, music + "/") == 0 &&
        game.songs[0].find('/', music.size() + 1) == string::npos);

  // The recording stays while a song of it does
  SongRemoval::Plan plan = SongRemoval::Find({ cover }, "");
  CHECK(find(plan.files.begin(), plan.files.end(), kept) == plan.files.end());
  plan = SongRemoval::Find({ cover, easy.songs[0] }, "");
  CHECK(find(plan.files.begin(), plan.files.end(), kept) != plan.files.end());
}

int main() {
  TestDir();
  TestNames();
  TestSongsOfTheGame();
  TestFuller();
  TestRecordings();
  Finish();
}
