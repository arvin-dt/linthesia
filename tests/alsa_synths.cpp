// What synths are sent: each channel's instrument, and the keys of keyboards
// without sound. Through the real ALSA sequencer.

#include "harness.h"
#include "Synths.h"

#include <alsa/asoundlib.h>
#include <array>
#include <set>

static snd_seq_t *s_piano;
static int s_piano_port;

// What the pretend piano received, as status and two bytes
static vector<array<int, 3> > Received() {
  vector<array<int, 3> > got;
  SDL_Delay(50);
  while (snd_seq_event_input_pending(s_piano, 1) > 0) {
    snd_seq_event_t *ev;
    if (snd_seq_event_input(s_piano, &ev) < 0)
      break;
    if (ev->type == SND_SEQ_EVENT_CONTROLLER)
      got.push_back({ 0xB0 | ev->data.control.channel, static_cast<int>(ev->data.control.param), ev->data.control.value });
    else if (ev->type == SND_SEQ_EVENT_PGMCHANGE)
      got.push_back({ 0xC0 | ev->data.control.channel, ev->data.control.value, 0 });
  }
  return got;
}

static void TestNames() {
  CHECK(Synths::IsController("Minilab3 Minilab3 MIDI"));
  CHECK(Synths::IsController("Arturia MiniLab 3"));
  CHECK(!Synths::IsController("Minilab3 DIN THRU"));
  CHECK(!Synths::IsController("Digital Piano MIDI 1"));
  CHECK(!Synths::IsController("FluidSynth"));
  CHECK(!Synths::MakesSound("Minilab3 Minilab3 MIDI"));
  CHECK(!Synths::MakesSound("Linthesia Keyboard"));
  CHECK(!Synths::MakesSound("Midi Through Port-0"));
  CHECK(Synths::MakesSound("Digital Piano MIDI 1"));
}

int main(int argc, char **argv) {
  StartGame(argc, argv);
  TestNames();

  if (snd_seq_open(&s_piano, "default", SND_SEQ_OPEN_DUPLEX, 0) < 0)
    Skip("There is no ALSA sequencer");
  snd_seq_set_client_name(s_piano, "Synth");
  s_piano_port = snd_seq_create_simple_port(s_piano, "Synth MIDI 1",
                                            SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE,
                                            SND_SEQ_PORT_TYPE_MIDI_GENERIC);
  REQUIRE(s_piano_port >= 0);

  MidiCommOut::UpdateDeviceList();
  int id = -1;
  for (const MidiCommDescription &d : MidiCommOut::GetDeviceList())
    if (d.name == "Synth MIDI 1" && d.client == snd_seq_client_id(s_piano))
      id = static_cast<int>(d.id);
  REQUIRE(id >= 0);
  MidiCommOut out(static_cast<unsigned int>(id));
  Received();

  // Each channel with notes gets its instrument, the piano if it has none
  const Midi midi = Midi::ReadFromFile(Song(Clementi));
  set<int> channels;
  for (const TranslatedNote &n : midi.Notes())
    if (n.channel != 9)
      channels.insert(n.channel);
  Synths::SendPrograms(out, midi, 0, [](size_t) { return true; });
  vector<array<int, 3> > got = Received();
  set<int> programmed;
  for (const array<int, 3> &e : got)
    if ((e[0] & 0xF0) == 0xC0)
      programmed.insert(e[0] & 0x0F);
  CHECK(!channels.empty() && programmed == channels);

  // None for the tracks left out
  Synths::SendPrograms(out, midi, 0, [](size_t) { return false; });
  CHECK(Received().empty());

  // Playing on a keyboard without sound: a wrong key is heard on the
  // output, on your part's channel, and so is the piano's voice
  SharedState state = NewState();
  state.midi = new Midi(Midi::ReadFromFile(Song(Clementi)));
  state.track_properties = TrackStore::Load(*state.midi, true);
  state.midi_out = new MidiCommOut(static_cast<unsigned int>(id));
  for (const MidiCommDescription &d : MidiCommIn::GetDeviceList())
    if (d.name == "Linthesia Keyboard")
      state.midi_in = new MidiCommIn(d.id);
  REQUIRE(state.midi_in);
  PlayingState *play = new PlayingState(state);
  play->m_manager = state_manager;
  play->Init();
  state_manager->m_current_state = play;
  Frame();
  Received();
  REQUIRE(play->soundsWrongKeys());
  const int channel = play->partChannel();
  play->HandleNote(MidiEvent::Build(MidiEventSimple(0x90, 30, 70)));
  play->HandleNote(MidiEvent::Build(MidiEventSimple(0x80, 30, 0)));
  SDL_Delay(50);
  int on = 0, off = 0;
  while (snd_seq_event_input_pending(s_piano, 1) > 0) {
    snd_seq_event_t *ev;
    if (snd_seq_event_input(s_piano, &ev) < 0)
      break;
    if (ev->type == SND_SEQ_EVENT_NOTEON && ev->data.note.note == 30 && ev->data.note.channel == channel)
      ++on;
    if (ev->type == SND_SEQ_EVENT_NOTEOFF && ev->data.note.note == 30 && ev->data.note.channel == channel)
      ++off;
  }
  CHECK(on == 1 && off == 1);

  // A piano with its own sound plays its wrong keys itself
  play->m_state.midi_in->m_description.name = "Digital Piano MIDI 1";
  CHECK(!play->soundsWrongKeys());

  snd_seq_close(s_piano);
  Finish();
}
