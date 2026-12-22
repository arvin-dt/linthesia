// What synths are sent: the voices of Yamaha's P-155, each channel's
// instrument, and keyboards without sound. Through the real ALSA sequencer.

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

  // General MIDI's own, elsewhere
  const Synths::Voice gm = Synths::For("FluidSynth", 0, 48);
  CHECK(gm.msb < 0 && gm.program == 48);

  // The P-155's voices, by bank
  Synths::Voice v = Synths::For("Digital Piano MIDI 1", 0, 0);
  CHECK(v.msb == 0 && v.lsb == 122 && v.program == 0);
  v = Synths::For("Digital Piano MIDI 1", 0, 49);
  CHECK(v.msb == 0 && v.lsb == 125 && v.program == 49);
  v = Synths::For("P-155", 0, 4);
  CHECK(v.lsb == 122 && v.program == 4);
  v = Synths::For("P-155", 0, 56);       // a trumpet: strings
  CHECK(v.lsb == 122 && v.program == 48);
  v = Synths::For("P-155", 0, 33);
  CHECK(v.program == 33);
  v = Synths::For("P-155", 9, 0);        // drums keep theirs
  CHECK(v.msb < 0 && v.program == 0);

  // A P-155 through a cable that calls it USB MIDI, known by its banks
  const string cable = "USB Midi MIDI 1";
  CHECK(!Synths::IsP155(cable) && Synths::PanelVoice(cable) < 0);
  CHECK(!Synths::Heard(cable, MidiEvent::Build(MidiEventSimple(0xB0, 0, 0))));
  CHECK(!Synths::Heard(cable, MidiEvent::Build(MidiEventSimple(0xB0, 32, 112))));
  CHECK(Synths::Heard(cable, MidiEvent::Build(MidiEventSimple(0xC0, 0, 0))));
  CHECK(Synths::IsP155(cable) && Synths::PanelVoice(cable) == 0);
  CHECK(Synths::For(cable, 0, 48).lsb == 122);
  // Another keyboard's programs teach nothing
  CHECK(Synths::Heard("Other", MidiEvent::Build(MidiEventSimple(0xC0, 5, 0))));
  CHECK(!Synths::IsP155("Other") && Synths::PanelVoice("Other") == 5);
}

int main(int argc, char **argv) {
  StartGame(argc, argv);
  TestNames();

  if (snd_seq_open(&s_piano, "default", SND_SEQ_OPEN_DUPLEX, 0) < 0)
    Skip("There is no ALSA sequencer");
  snd_seq_set_client_name(s_piano, "Digital Piano");
  s_piano_port = snd_seq_create_simple_port(s_piano, "Digital Piano MIDI 1",
                                            SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE,
                                            SND_SEQ_PORT_TYPE_MIDI_GENERIC);
  REQUIRE(s_piano_port >= 0);

  MidiCommOut::UpdateDeviceList();
  int id = -1;
  for (const MidiCommDescription &d : MidiCommOut::GetDeviceList())
    if (d.name == "Digital Piano MIDI 1" && d.client == snd_seq_client_id(s_piano))
      id = static_cast<int>(d.id);
  REQUIRE(id >= 0);
  MidiCommOut out(static_cast<unsigned int>(id));
  Received();

  // Strings 2, with its bank
  out.Write(MidiEvent::Build(MidiEventSimple(0xC2, 49, 0)));
  vector<array<int, 3> > got = Received();
  REQUIRE(got.size() == 3);
  CHECK((got[0] == array<int, 3>{ 0xB2, 0, 0 }));
  CHECK((got[1] == array<int, 3>{ 0xB2, 32, 125 }));
  CHECK((got[2] == array<int, 3>{ 0xC2, 49, 0 }));

  // Each channel with notes gets its instrument, the piano if it has none
  const Midi midi = Midi::ReadFromFile(Song(Clementi));
  set<int> channels;
  for (const TranslatedNote &n : midi.Notes())
    if (n.channel != 9)
      channels.insert(n.channel);
  Synths::SendPrograms(out, midi, 0, [](size_t) { return true; });
  got = Received();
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

  play->pianoVoice(48);
  got = Received();
  bool strings = false;
  for (const array<int, 3> &e : got)
    strings |= e[0] == (0xC0 | channel) && e[1] == 48;
  CHECK(strings);

  // A piano with its own sound plays its wrong keys itself
  play->m_state.midi_in->m_description.name = "Digital Piano MIDI 1";
  CHECK(!play->soundsWrongKeys());

  // The panel shows your part's instrument: panel data straight to the
  // piano, with its voice and check sum, and the piano telling of it back
  // isn't taken as a choice of its own
  Synths::Heard("Digital Piano MIDI 1", MidiEvent::Build(MidiEventSimple(0xB0, 32, 122)));
  Synths::Heard("Digital Piano MIDI 1", MidiEvent::Build(MidiEventSimple(0xC0, 0, 0)));
  Received();
  Synths::SetPanelVoice("Digital Piano MIDI 1", 48);
  SDL_Delay(50);
  vector<unsigned char> panel;
  while (snd_seq_event_input_pending(s_piano, 1) > 0) {
    snd_seq_event_t *ev;
    if (snd_seq_event_input(s_piano, &ev) < 0)
      break;
    if (ev->type == SND_SEQ_EVENT_SYSEX)
      panel.assign(static_cast<unsigned char *>(ev->data.ext.ptr), static_cast<unsigned char *>(ev->data.ext.ptr) + ev->data.ext.len);
  }
  REQUIRE(panel.size() == 57);
  CHECK(panel[0] == 0xF0 && panel[3] == 0x7C && panel[20] == 6 && panel.back() == 0xF7);
  unsigned sum = 0;
  for (size_t i = 6; i < panel.size() - 2; ++i)
    sum += panel[i];
  CHECK(((sum + panel[panel.size() - 2]) & 0x7F) == 0);
  CHECK(Synths::PanelVoice("Digital Piano MIDI 1") == 48);
  Synths::SetPanelVoice("Digital Piano MIDI 1", 48);   // shown already
  SDL_Delay(50);
  CHECK(Received().empty());
  CHECK(!Synths::Heard("Digital Piano MIDI 1", MidiEvent::Build(MidiEventSimple(0xB0, 32, 122))));
  CHECK(!Synths::Heard("Digital Piano MIDI 1", MidiEvent::Build(MidiEventSimple(0xC0, 48, 0))));

  // Panel data the piano sends is kept, and sent back with another voice
  panel[20] = 0;
  panel[panel.size() - 2] = static_cast<unsigned char>((0x80 - ((sum - 6) & 0x7F)) & 0x7F);
  Synths::HeardSysEx(panel.data(), panel.size());
  CHECK(UserSetting::Get(P155_PANEL_KEY, "").substr(40, 2) == "00");
  Synths::HeardSysEx(panel.data(), panel.size() - 3);   // not whole
  CHECK(UserSetting::Get(P155_PANEL_KEY, "").size() == 114);

  // After the song, as while playing: the lowest key and the second white
  // key above it start it again, the third goes back
  play->m_state.midi_in->m_description.name = "Linthesia Keyboard";
  SharedState after = play->m_state;
  after.keyboard = Keyboard::GetKeyboardDefaults(KeyboardSize("88"));
  const int lowest = PlayingState::LowestKey(after);
  CHECK(lowest == 21 && PlayingState::WhiteAbove(lowest, 24) == 2 && PlayingState::WhiteAbove(lowest, 22) == 0);
  Start(new StatsState(after));
  REQUIRE(Is<StatsState>());
  sendNote(static_cast<unsigned char>(lowest), true);
  sendNote(24, true);
  for (int i = 0; i < 20 && Is<StatsState>(); ++i) {
    SDL_Delay(10);
    Frame();
  }
  CHECK(Is<PlayingState>());
  sendNote(24, false);
  sendNote(static_cast<unsigned char>(lowest), false);

  // Midi Through makes no sound: not chosen while the one used before is
  // missing, and said on the song's screen if it's chosen
  UserSetting::Set(OUTPUT_DEVICE_KEY, "FluidSynth that isn't there");
  MidiCommOut *fallback = Devices::OpenLastOutput();
  REQUIRE(fallback);
  CHECK(!Devices::IsSilent(fallback->GetDeviceDescription().name));
  delete fallback;
  int through = -1;
  for (const MidiCommDescription &d : MidiCommOut::GetDeviceList())
    if (Devices::IsSilent(d.name))
      through = static_cast<int>(d.id);
  if (through >= 0) {
    SharedState song = NewState();
    song.midi = new Midi(Midi::ReadFromFile(Song(Clementi)));
    song.song_path = Song(Clementi);
    song.track_properties = TrackStore::Load(*song.midi, true);
    song.midi_out = new MidiCommOut(static_cast<unsigned int>(through));
    UserSetting::Set(OUTPUT_DEVICE_KEY, song.midi_out->GetDeviceDescription().name);
    Start(new TrackSelectionState(song));
    LeaveMouse();
    Frame();
    REQUIRE(Is<TrackSelectionState>());
    CHECK(Is<TrackSelectionState>()->m_tooltip.find("Midi Through makes no sound") == 0);
  }

  snd_seq_close(s_piano);
  Finish();
}
