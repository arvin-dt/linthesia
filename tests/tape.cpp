// What Free Play records on, and the arithmetic of the metronome. Needs no window.

#include "harness.h"
#include "Tape.h"

static void TestEdits(const Tape &tape) {
  CHECK(tape.Length() == 4000000 && tape.Notes().size() == 3);

  Tape t = tape;
  t.EraseBetween(900000, 1600000);
  CHECK(t.Notes().size() == 2 && t.Length() == 4000000);

  // Held into what is erased
  t = tape;
  t.EraseFrom(3000000);
  CHECK(t.Length() == 3000000 && t.Notes().size() == 3 && t.Notes()[2].end == 3000000);

  t = tape;
  t.Overwrite(900000, 1600000, { { 1100000, 1200000, 70, 90 } });
  CHECK(t.Notes().size() == 3 && t.Notes()[1].note == 70 && t.Length() == 4000000);

  t = tape;
  t.Overwrite(3900000, 6000000, { { 5000000, 5100000, 70, 90 } });
  CHECK(t.Length() == 6000000 && t.Notes().size() == 4);
}

// Read again by the game's own reader
static void TestSave(const Tape &tape) {
  for (int bpm : { 30, 97, 100, 300 }) {
    const string path = STRING(TestDir() << "/" << bpm << ".mid");
    CHECK(tape.Save(path, bpm, 3));
    CHECK(!tape.Save(path, bpm, 3));  // never replaced

    const Midi midi = Midi::ReadFromFile(path);
    REQUIRE(midi.Notes().size() == tape.Notes().size());
    auto read = midi.Notes().begin();
    for (const TapeNote &n : tape.Notes()) {
      CHECK(llabs(read->start - n.start) < 5000 && llabs(read->end - n.end) < 5000);
      CHECK(static_cast<int>(read->note_id) == n.note && read->velocity == n.velocity);
      ++read;
    }
    vector<Track::Properties> tracks = TrackStore::Load(midi, true);
    CHECK(TrackStore::MakeAutomatic(tracks));
  }
}

static void TestBeats() {
  Metronome m;
  m.bpm = 100;
  m.beats = 4;
  CHECK(m.BeatAt(0) == 0 && m.BeatAt(-1) == 3 && m.BeatAt(-2400000) == 0 && m.BeatAt(600000) == 1);
  CHECK(m.BeatCount(-1) == -1 && m.BeatCount(-600000) == -1 && m.BeatCount(-600001) == -2);

  int beats = 0;
  for (microseconds_t t = -1; t < 6000000; t += 16000)
    beats += (m.BeatCount(t + 16000) > m.BeatCount(t));
  CHECK(beats == 11);

  m.ChangeBpm(9999);
  CHECK(m.bpm == 300);
  m.ChangeBpm(-9999);
  CHECK(m.bpm == 30);
  m.beats = 6;
  m.NextBeats();
  CHECK(m.beats == 2);
}

int main() {
  TestDir();
  Tape tape;
  tape.Overwrite(0, 4000000, { { 0, 500000, 60, 80 }, { 1000000, 1500000, 62, 81 }, { 2000000, 3500000, 64, 82 } });
  TestEdits(tape);
  TestSave(tape);
  TestBeats();
  Finish();
}
