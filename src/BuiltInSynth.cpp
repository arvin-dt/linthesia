// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include <cmath>
#include <cstring>
#include <iostream>
#include <mutex>
#include <thread>

#include <SDL.h>
#ifdef __ANDROID__
#include <aaudio/AAudio.h>
#endif

// TinySoundFont, by Bernhard Schelling (MIT): one header, fetched by make
// android. It reads through SDL, so a soundfont in the APK can be read.
#define TSF_IMPLEMENTATION
#define TSF_NO_STDIO
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpragmas"
#pragma GCC diagnostic ignored "-Wunknown-warning-option"
#pragma GCC diagnostic ignored "-Wnull-pointer-subtraction"
#include <tsf.h>
#pragma GCC diagnostic pop

#include "BuiltInSynth.h"

using namespace std;

namespace BuiltInSynth {

  // The soundfont plays loud: a chord of four at full velocity peaks at
  // about 1.3. Lowered, and the rest rounded off by Limit.
  static const float GainDb = -4.0f;
  static const int Channels = 16, Drums = 9;
  // Voices made beforehand: none is allocated while playing
  static const int Voices = 128;

  // Guards synth: the game, the metronome and the speakers use it
  static mutex synth_mutex;
  static tsf *synth = 0;

  static int Read(void *data, void *ptr, unsigned int size) {
    return static_cast<int>(SDL_RWread(static_cast<SDL_RWops *>(data), ptr, 1, size));
  }

  static int Skip(void *data, unsigned int count) {
    return SDL_RWseek(static_cast<SDL_RWops *>(data), count, RW_SEEK_CUR) >= 0;
  }

  // Loud peaks bent below 1 instead of clipped
  static inline float Limit(float x) {
    const float Knee = 0.7f, Room = 1.0f - Knee;
    const float a = fabsf(x);
    if (a <= Knee)
      return x;
    const float y = Knee + Room * tanhf((a - Knee) / Room);
    return x < 0 ? -y : y;
  }

  // Fills frames of stereo, or silence before the soundfont is there
  static void Render(float *out, int frames) {
    {
      lock_guard<mutex> lock(synth_mutex);
      if (!synth) {
        memset(out, 0, 2 * frames * sizeof(float));
        return;
      }
      tsf_render_float(synth, out, frames, 0);
    }
    for (int i = 0; i < 2 * frames; ++i)
      out[i] = Limit(out[i]);
  }

  // Its rate can change when it's opened again (headphones)
  static void SetRate(int rate) {
    lock_guard<mutex> lock(synth_mutex);
    if (synth)
      tsf_set_output(synth, TSF_STEREO_INTERLEAVED, rate, GainDb);
  }

#ifdef __ANDROID__
  // AAudio, asked for low latency: where Android has a fast path (most
  // phones), it's a few milliseconds. A Fire Max 11 has none: 113 ms, and
  // 135 ms through SDL's OpenSL ES. It's stopped in the background, so the
  // speakers can sleep.
  static mutex stream_mutex;
  static AAudioStream *stream = 0;
  static bool in_background = false;

  static aaudio_data_callback_result_t Play(AAudioStream *, void *, void *audio, int32_t frames) {
    Render(static_cast<float *>(audio), frames);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
  }

  static bool OpenStream();

  // Headphones plugged in or out: the stream is opened again, not from
  // AAudio's own thread
  static void Lost(AAudioStream *, void *, aaudio_result_t error) {
    if (error != AAUDIO_ERROR_DISCONNECTED)
      return;
    thread([] {
      lock_guard<mutex> lock(stream_mutex);
      if (stream) {
        AAudioStream_close(stream);
        stream = 0;
        OpenStream();
      }
    }).detach();
  }

  // Called with stream_mutex held
  static bool OpenStream() {
    AAudioStreamBuilder *builder = 0;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK)
      return false;
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_EXCLUSIVE);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(builder, 2);
    AAudioStreamBuilder_setUsage(builder, AAUDIO_USAGE_GAME);
    AAudioStreamBuilder_setContentType(builder, AAUDIO_CONTENT_TYPE_MUSIC);
    AAudioStreamBuilder_setDataCallback(builder, Play, 0);
    AAudioStreamBuilder_setErrorCallback(builder, Lost, 0);
    const aaudio_result_t opened = AAudioStreamBuilder_openStream(builder, &stream);
    AAudioStreamBuilder_delete(builder);
    if (opened != AAUDIO_OK) {
      cout << "WARNING :: cannot open the speakers: " << AAudio_convertResultToText(opened) << endl;
      stream = 0;
      return false;
    }

    // Two bursts: the least that doesn't crackle
    const int32_t burst = AAudioStream_getFramesPerBurst(stream);
    if (burst > 0)
      AAudioStream_setBufferSizeInFrames(stream, 2 * burst);
    SetRate(AAudioStream_getSampleRate(stream));
    if (!in_background)
      AAudioStream_requestStart(stream);
    cout << "Built-in synth: AAudio, " << AAudioStream_getSampleRate(stream) << " Hz, "
         << AAudioStream_getBufferSizeInFrames(stream) << " frames, "
         << (AAudioStream_getPerformanceMode(stream) == AAUDIO_PERFORMANCE_MODE_LOW_LATENCY ? "low latency" : "not low latency") << ", "
         << (AAudioStream_getSharingMode(stream) == AAUDIO_SHARING_MODE_EXCLUSIVE ? "exclusive" : "shared")
         << endl;
    return true;
  }

  // From SDL's Java thread, as it happens: the game waits meanwhile
  static int Watch(void *, SDL_Event *event) {
    if (event->type != SDL_APP_DIDENTERBACKGROUND && event->type != SDL_APP_WILLENTERFOREGROUND)
      return 0;
    lock_guard<mutex> lock(stream_mutex);
    in_background = event->type == SDL_APP_DIDENTERBACKGROUND;
    if (stream) {
      if (in_background)
        AAudioStream_requestStop(stream);
      else
        AAudioStream_requestStart(stream);
    }
    return 0;
  }

  static bool OpenSpeakers() {
    {
      lock_guard<mutex> lock(stream_mutex);
      if (!OpenStream())
        return false;
    }
    SDL_AddEventWatch(Watch, 0);
    return true;
  }

  static void CloseSpeakers() {
    SDL_DelEventWatch(Watch, 0);
    lock_guard<mutex> lock(stream_mutex);
    if (stream) {
      AAudioStream_requestStop(stream);
      AAudioStream_close(stream);
    }
    stream = 0;
  }
#else
  // SDL's audio, which pauses it in the background itself
  static SDL_AudioDeviceID speakers = 0;

  static void Play(void *, Uint8 *stream, int bytes) {
    Render(reinterpret_cast<float *>(stream), bytes / (2 * sizeof(float)));
  }

  static bool OpenSpeakers() {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
      cout << "WARNING :: no audio: " << SDL_GetError() << endl;
      return false;
    }
    // Short, so a key pressed is heard at once: 256 frames are 5 ms
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = 48000;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 256;
    want.callback = Play;
    speakers = SDL_OpenAudioDevice(0, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE | SDL_AUDIO_ALLOW_SAMPLES_CHANGE);
    if (!speakers) {
      cout << "WARNING :: cannot open the speakers: " << SDL_GetError() << endl;
      SDL_QuitSubSystem(SDL_INIT_AUDIO);
      return false;
    }
    SetRate(have.freq);
    SDL_PauseAudioDevice(speakers, 0);
    const char *driver = SDL_GetCurrentAudioDriver();
    cout << "Built-in synth: " << (driver ? driver : "?") << ", " << have.freq << " Hz, " << have.samples << " frames" << endl;
    return true;
  }

  static void CloseSpeakers() {
    if (!speakers)
      return;
    SDL_CloseAudioDevice(speakers);
    speakers = 0;
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
  }
#endif

  bool Start(const char *soundfont) {
    if (Started())
      return true;

    SDL_RWops *file = SDL_RWFromFile(soundfont, "rb");
    if (!file) {
      cout << "WARNING :: no soundfont at " << soundfont << ": " << SDL_GetError() << endl;
      return false;
    }
    tsf_stream reader = { file, Read, Skip };
    tsf *loaded = tsf_load(&reader);
    SDL_RWclose(file);
    if (!loaded) {
      cout << "WARNING :: cannot read the soundfont " << soundfont << endl;
      return false;
    }

    // The rate is the speakers', set when they're opened
    tsf_set_output(loaded, TSF_STEREO_INTERLEAVED, 48000, GainDb);
    tsf_set_max_voices(loaded, Voices);
    for (int c = 0; c < Channels; ++c)
      tsf_channel_set_presetnumber(loaded, c, 0, c == Drums);
    {
      lock_guard<mutex> lock(synth_mutex);
      synth = loaded;
    }
    if (!OpenSpeakers()) {
      Stop();
      return false;
    }
    return true;
  }

  void Stop() {
    CloseSpeakers();
    lock_guard<mutex> lock(synth_mutex);
    if (synth)
      tsf_close(synth);
    synth = 0;
  }

  bool Started() {
    lock_guard<mutex> lock(synth_mutex);
    return synth != 0;
  }

  void Send(unsigned char status, unsigned char b1, unsigned char b2) {
    const int channel = status & 0x0F;
    lock_guard<mutex> lock(synth_mutex);
    if (!synth)
      return;
    switch (status & 0xF0) {
    case 0x90:
      // Velocity 0 is a note off
      if (b2 > 0)
        tsf_channel_note_on(synth, channel, b1 & 0x7F, (b2 & 0x7F) / 127.0f);
      else
        tsf_channel_note_off(synth, channel, b1 & 0x7F);
      break;
    case 0x80:
      tsf_channel_note_off(synth, channel, b1 & 0x7F);
      break;
    case 0xB0:
      tsf_channel_midi_control(synth, channel, b1 & 0x7F, b2 & 0x7F);
      break;
    case 0xC0:
      tsf_channel_set_presetnumber(synth, channel, b1 & 0x7F, channel == Drums);
      break;
    case 0xE0:
      tsf_channel_set_pitchwheel(synth, channel, (b1 & 0x7F) | ((b2 & 0x7F) << 7));
      break;
    default:
      break;
    }
  }

  void AllOff() {
    lock_guard<mutex> lock(synth_mutex);
    if (synth)
      tsf_note_off_all(synth);
  }
}
