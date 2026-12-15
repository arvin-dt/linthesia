// The beat is kept while the game is too slow, or stuck. Listens to it
// through the real ALSA sequencer, with a client of its own.

#include "harness.h"

#include <alsa/asoundlib.h>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

typedef chrono::steady_clock Clock;
const static microseconds_t Forever = numeric_limits<microseconds_t>::max();

struct Heard { double ms; int note; };
static vector<Heard> s_heard;
static mutex s_mutex;
static atomic<bool> s_quit(false);

static void Listen(snd_seq_t *seq) {
  const Clock::time_point start = Clock::now();
  while (!s_quit) {
    snd_seq_event_t *ev;
    while (snd_seq_event_input(seq, &ev) >= 0) {
      if (ev->type != SND_SEQ_EVENT_NOTEON || ev->data.note.velocity == 0)
        continue;
      lock_guard<mutex> lock(s_mutex);
      s_heard.push_back({ chrono::duration<double, milli>(Clock::now() - start).count(), ev->data.note.note });
    }
    usleep(200);
  }
}

// What was heard since the last time
static vector<Heard> Take() {
  usleep(20000);
  lock_guard<mutex> lock(s_mutex);
  vector<Heard> heard;
  heard.swap(s_heard);
  return heard;
}

static void TestBeat(Metronome &m, int frame_ms) {
  m.on = false;
  m.Sync(0, 1, Forever, 1);
  m.on = true;
  Take();

  m.Sync(0, 1, Forever, 1);
  const Clock::time_point start = Clock::now();
  const auto passed = [&] { return chrono::duration_cast<chrono::microseconds>(Clock::now() - start).count(); };
  while (passed() < 4900000) {
    m.Sync(passed(), 1, Forever, 1);
    usleep(frame_ms * 1000);
  }
  m.on = false;
  m.Sync(0, 1, Forever, 1);

  const vector<Heard> heard = Take();
  double worst = 0;
  bool accents = true;
  for (size_t i = 0; i < heard.size(); ++i) {
    accents &= ((heard[i].note == 76) == (i % 4 == 0));
    if (i > 0)
      worst = max(worst, fabs(heard[i].ms - heard[i - 1].ms - 200));
  }
  printf("%d ms frames: %zu beats, at most %.2f ms off\n", frame_ms, heard.size(), worst);
  CHECK(heard.size() >= 24 && heard.size() <= 26);
  CHECK(accents && worst < 20);
}

int main() {
  TestDir();
  snd_seq_t *seq;
  if (snd_seq_open(&seq, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK) < 0)
    Skip("There is no ALSA sequencer");

  const string name = STRING("linthesia-test-" << getpid());
  snd_seq_create_simple_port(seq, name.c_str(), SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE,
                             SND_SEQ_PORT_TYPE_APPLICATION);

  MidiCommOut::UpdateDeviceList();
  MidiCommOut *out = 0;
  for (const auto &device : MidiCommOut::GetDeviceList())
    if (device.name == name)
      out = new MidiCommOut(device.id);
  REQUIRE(out);

  thread listener(Listen, seq);
  listener.detach();

  Metronome m;
  m.on = true;
  m.bpm = 300;
  m.beats = 4;
  m.Start(out);
  TestBeat(m, 16);
  TestBeat(m, 1000);

  // Not past the end, even if nobody tells it to stop
  Take();
  m.on = true;
  m.Sync(0, 0.5, 600000, 1);
  usleep(2000000);
  CHECK(Take().size() == 4);

  // Restarted, used from two threads, and still there when MIDI ends
  for (int i = 0; i < 20; ++i) {
    m.Start(out);
    m.Sync(0, 1, Forever, 1);
  }
  for (int i = 0; i < 2000; ++i) {
    out->Write(MidiEvent::Build(MidiEventSimple(0x90, 60, 0)));
    if (i % 100 == 0)
      usleep(5000);
  }
  midiStop();
  usleep(500000);
  m.Stop();
  CHECK(!m.m_thread.joinable());

  s_quit = true;
  Finish();
}
