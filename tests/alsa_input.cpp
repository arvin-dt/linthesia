// Recording from the computer's keyboard, through the real ALSA sequencer

#include "harness.h"

#include <alsa/asoundlib.h>

static FreePlayState *s_free;

static void Wait(unsigned long ms) {
  const unsigned long start = Compatible::GetMicroseconds();
  while (Compatible::GetMicroseconds() - start < ms * 1000) {
    Frame();
    SDL_Delay(5);
  }
}

static bool Near(microseconds_t a, microseconds_t b) { return llabs(a - b) < 90000; }

int main(int argc, char **argv) {
  StartGame(argc, argv);

  snd_seq_t *seq;
  if (snd_seq_open(&seq, "default", SND_SEQ_OPEN_DUPLEX, 0) < 0)
    Skip("There is no ALSA sequencer");
  snd_seq_close(seq);

  // Nothing is sent to the user's devices
  UserSetting::Set(OUTPUT_DEVICE_KEY, "[no output device]");
  UserSetting::Set(INPUT_DEVICE_KEY, "nothing");
  Start(new FreePlayState(NewState()));
  s_free = Is<FreePlayState>();
  REQUIRE(s_free);
  REQUIRE(!s_free->m_state.midi_out);
  REQUIRE(s_free->m_state.midi_in && s_free->m_fallback_input);

  Wait(100);
  Click(s_free->m_record);
  CHECK(s_free->m_mode == FreePlayState::Armed);
  LeaveMouse();
  Wait(200);
  sendNote(60, true);
  Wait(400);
  CHECK(s_free->m_mode == FreePlayState::Recording);
  sendNote(60, false);
  Wait(300);
  sendNote(64, true);
  Wait(300);
  sendNote(64, false);
  Wait(100);
  Click(s_free->m_record);
  CHECK(s_free->m_mode == FreePlayState::Stopped);

  const Tape &tape = FreePlayState::s_tape;
  REQUIRE(tape.Notes().size() == 2);
  CHECK(tape.Notes()[0].start == 0 && Near(tape.Notes()[0].end, 400000));
  CHECK(Near(tape.Notes()[1].start, 700000) && Near(tape.Notes()[1].end, 1000000));

  // The octave is changed while a key is held
  s_free->m_note_offset = 12;
  s_free->Seek(tape.Length());
  Click(s_free->m_record);
  sendNote(60, true);
  Wait(100);
  s_free->m_note_offset = 0;
  sendNote(60, false);
  Wait(100);
  CHECK(s_free->m_held.empty() && s_free->m_open.empty());
  Click(s_free->m_record);
  CHECK(tape.Notes().back().note == 72);

  // Songs don't get this input, which wasn't chosen
  LeaveMouse();
  Press(KeyEscape);
  REQUIRE(Is<SongLibState>());
  CHECK(!Is<SongLibState>()->m_state.midi_in);
  Finish();
}
