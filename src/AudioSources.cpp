// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "AudioSources.h"
#include "AudioScan.h"
#include "MyMusic.h"
#include "SheetMusic.h"
#include "StringUtil.h"

#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <fcntl.h>
#include <memory>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <dirent.h>
#include <mutex>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <sys/stat.h>
#include <sys/wait.h>
#include <algorithm>
#include <sstream>
#include <thread>
#include <unistd.h>

#include <glib.h>

using namespace std;

// Also where uv puts programs, which may not be searched when started from the desktop
static string FindProgram(const string &name) {
  gchar *path = g_find_program_in_path(name.c_str());
  string program = path ? path : "";
  g_free(path);
  const string local = string(g_get_home_dir()) + "/.local/bin/" + name;
  if (program.empty() && g_file_test(local.c_str(), G_FILE_TEST_IS_EXECUTABLE))
    program = local;
  return program;
}

static bool Exists(const string &path) {
  struct stat st;
  return lstat(path.c_str(), &st) == 0;
}

namespace AudioCapture {

  using Clock = chrono::steady_clock;

  // What every program is asked for
  const static int Rate = 44100, Channels = 2;
  const static long BytesPerSecond = Rate * Channels * 2;
  const static int Window = Rate / 10;  // frames, of which the level is measured

  struct Way {
    const char *tool;
    // Raw sound, 16 bits, to stdout
    vector<string> arguments;
  };

#ifdef __APPLE__
  // The sound devices ffmpeg sees, by AVFoundation: an index and a name each
  struct Device { int index; string name; bool loopback; };
  static vector<Device> s_devices;
  static bool s_devices_known = false;

  static bool IsLoopback(const string &name) {
    gchar *lower = g_ascii_strdown(name.c_str(), -1);
    const string text = lower;
    g_free(lower);
    for (const char *known : { "blackhole", "loopback", "soundflower", "vb-cable", "ground control" })
      if (text.find(known) != string::npos)
        return true;
    return false;
  }

  void Refresh() {
    s_devices.clear();
    s_devices_known = true;
    const string ffmpeg = FindProgram("ffmpeg");
    if (ffmpeg.empty())
      return;
    const gchar *argv[] = { ffmpeg.c_str(), "-hide_banner", "-f", "avfoundation", "-list_devices", "true", "-i", "", 0 };
    gchar *out = nullptr, *err = nullptr;
    gint status = 0;
    if (!g_spawn_sync(0, const_cast<gchar **>(argv), 0, G_SPAWN_STDIN_FROM_DEV_NULL, 0, 0, &out, &err, &status, 0)) {
      g_free(out);
      g_free(err);
      return;
    }
    // The list comes on stderr: the video devices, then "AVFoundation audio devices:" and theirs
    const string text = string(err ? err : "") + string(out ? out : "");
    g_free(out);
    g_free(err);
    bool audio = false;
    istringstream lines(text);
    for (string line; getline(lines, line);) {
      if (line.find("AVFoundation audio devices") != string::npos) {
        audio = true;
        continue;
      }
      const size_t open = line.find("] [");
      if (!audio || open == string::npos)
        continue;
      const size_t close = line.find("] ", open + 3);
      if (close == string::npos)
        continue;
      // Only a real "...] [<n>] <name>" line is a device; the format may change,
      // so anything without a numeric index and a name is skipped, not guessed at
      const string number = line.substr(open + 3, close - open - 3);
      const string name = close + 2 < line.size() ? line.substr(close + 2) : "";
      if (number.empty() || number.find_first_not_of("0123456789") != string::npos || name.empty())
        continue;
      Device device;
      device.index = atoi(number.c_str());
      device.name = name;
      device.loopback = IsLoopback(name);
      s_devices.push_back(device);
    }
  }

  static const vector<Device> &Devices() {
    if (!s_devices_known)
      Refresh();
    return s_devices;
  }

  void ResetDevices() { s_devices_known = false; }
#else
  void Refresh() {}
  void ResetDevices() {}
#endif

  // In the order they're tried
  static vector<Way> UnixWays(Source source) {
    if (source == Playback)
      return {
        { "pw-record", { "--raw", "--rate", "44100", "--channels", "2", "--format", "s16", "-P", "{ stream.capture.sink = true }", "-" } },
        { "parecord", { "--raw", "--format=s16le", "--rate=44100", "--channels=2", "-d", "@DEFAULT_MONITOR@" } },
        { "ffmpeg", { "-nostdin", "-loglevel", "error", "-f", "pulse", "-i", "@DEFAULT_MONITOR@", "-ac", "2", "-ar", "44100", "-f", "s16le", "-" } },
      };
    return {
      { "pw-record", { "--raw", "--rate", "44100", "--channels", "2", "--format", "s16", "-" } },
      { "parecord", { "--raw", "--format=s16le", "--rate=44100", "--channels=2" } },
      { "ffmpeg", { "-nostdin", "-loglevel", "error", "-f", "pulse", "-i", "default", "-ac", "2", "-ar", "44100", "-f", "s16le", "-" } },
      { "arecord", { "-q", "-f", "cd", "-t", "raw" } },
#ifdef __APPLE__
      // The first microphone
      { "ffmpeg", { "-nostdin", "-loglevel", "error", "-f", "avfoundation", "-i", ":0", "-ac", "2", "-ar", "44100", "-f", "s16le", "-" } },
#endif
    };
  }

  static vector<Way> Ways(Source source) {
    vector<Way> ways = UnixWays(source);
#ifdef __APPLE__
    // There's no PulseAudio on a Mac: ffmpeg records its devices instead. What the computer
    // plays goes through a loopback device, which has to be installed and be where the sound is sent.
    ways.erase(remove_if(ways.begin(), ways.end(), [](const Way &w) {
      return find(w.arguments.begin(), w.arguments.end(), "pulse") != w.arguments.end() ||
             find(w.arguments.begin(), w.arguments.end(), "avfoundation") != w.arguments.end();
    }), ways.end());
    for (const Device &device : Devices())
      if (device.loopback == (source == Playback)) {
        ways.push_back({ "ffmpeg", { "-nostdin", "-loglevel", "error", "-f", "avfoundation", "-i", ":" + to_string(device.index),
                                     "-ac", "2", "-ar", "44100", "-f", "s16le", "-" } });
        // One microphone is enough
        if (source == Microphone)
          break;
      }
#endif
    return ways;
  }

  // One recording. The thread that reads it has it too, and may outlive the panel.
  struct Session {
    mutex lock;
    GPid pid = 0;
    int fd = -1;
    string raw, base, tool;
    Clock::time_point started;

    // In frames
    long long frames = 0, first_loud = -1, last_loud = -1, loud = 0;
    double loudest = 0, quietest = 1;
    vector<float> levels;  // of each window

    bool eof = false, stopping = false, cancelled = false, finished = false;
    string path, why;
  };

  static shared_ptr<Session> s_session;

  static string Join(const vector<string> &names) {
    string text;
    for (const string &n : names)
      text += (text.empty() ? "" : ", ") + n;
    return text;
  }

  vector<string> Tools(Source source) {
    vector<string> found;
    for (const Way &w : Ways(source))
      if (!FindProgram(w.tool).empty() && find(found.begin(), found.end(), w.tool) == found.end())
        found.push_back(w.tool);
    return found;
  }

  string Missing(Source source) {
#ifdef __APPLE__
    if (FindProgram("ffmpeg").empty())
      return "Recording needs ffmpeg: brew install ffmpeg";
    return source == Playback ? "A Mac records what it plays only with a loopback device, such as BlackHole (brew install blackhole-2ch), "
                                "and its sound sent to it (a Multi-Output device in Audio MIDI Setup)."
                              : "No microphone, or other sound input, was found on this Mac.";
#endif
    return source == Playback ? "Recording what the computer plays needs pw-record (PipeWire), parecord (PulseAudio) or ffmpeg."
                              : "Recording a microphone needs pw-record (PipeWire), parecord (PulseAudio), ffmpeg or arecord (ALSA).";
  }

  // It ends with the game
  static void EndsWithParent(gpointer) {
#ifdef __linux__
    prctl(PR_SET_PDEATHSIG, SIGINT);
#endif
#if !GLIB_CHECK_VERSION(2, 74, 0)
    // Nothing to read, as G_SPAWN_STDIN_FROM_DEV_NULL does from GLib 2.74 (the AppImage is built with 2.72)
    const int null = open("/dev/null", O_RDONLY);
    if (null > 0) {
      dup2(null, 0);
      close(null);
    }
#endif
  }

  // How loud a window must be to be more than the quiet of the room, or of a pause in the song.
  // The quietest is how quiet the room is, once it's clearly quieter than the loudest.
  static double Threshold(double quietest, double loudest) {
    const double room = quietest * 3.5 < loudest * 0.5 ? quietest * 3.5 : 0;
    return max(0.0015, max(room, loudest * 0.015));
  }

  static bool IsLoud(Session &s, double level) {
    if (s.frames > Rate / 2)
      s.quietest = min(s.quietest, level);
    s.loudest = max(s.loudest, level);
    s.levels.push_back(static_cast<float>(level));
    return level > Threshold(s.quietest, s.loudest);
  }

  static void Number(string &out, unsigned long value, int bytes) {
    for (int i = 0; i < bytes; ++i)
      out += static_cast<char>((value >> (8 * i)) & 0xFF);
  }

  // From a frame to another one, as a WAV file
  static bool WriteWav(const string &raw, const string &path, long long from, long long to) {
    const unsigned long size = static_cast<unsigned long>((to - from) * Channels * 2);
    string header = "RIFF";
    Number(header, 36 + size, 4);
    header += "WAVEfmt ";
    Number(header, 16, 4);
    Number(header, 1, 2);
    Number(header, Channels, 2);
    Number(header, Rate, 4);
    Number(header, BytesPerSecond, 4);
    Number(header, Channels * 2, 2);
    Number(header, 16, 2);
    header += "data";
    Number(header, size, 4);

    FILE *in = fopen(raw.c_str(), "rb");
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    FILE *out = fd < 0 ? 0 : fdopen(fd, "wb");
    bool ok = in && out && fseeko(in, from * Channels * 2, SEEK_SET) == 0 &&
              fwrite(header.data(), 1, header.size(), out) == header.size();
    char buffer[65536];
    unsigned long left = size;
    while (ok && left > 0) {
      const size_t n = fread(buffer, 1, min<unsigned long>(sizeof(buffer), left), in);
      ok = n > 0 && fwrite(buffer, 1, n, out) == n;
      left -= n;
    }
    if (in)
      fclose(in);
    if (out)
      ok = fclose(out) == 0 && ok;
    else if (fd >= 0)
      close(fd);
    if (!ok)
      unlink(path.c_str());
    return ok;
  }

  // Smaller, if something can make it so
  static string Compressed(const string &wav, const string &base) {
    const string flac = base + ".flac", encoder = FindProgram("flac"), ffmpeg = FindProgram("ffmpeg");
    if (Exists(flac) || (encoder.empty() && ffmpeg.empty()))
      return wav;
    const vector<string> command = !encoder.empty()
      ? vector<string>{ "nice", "-n", "10", encoder, "-s", "-o", flac, wav }
      : vector<string>{ "nice", "-n", "10", ffmpeg, "-nostdin", "-loglevel", "error", "-i", wav, flac };
    if (SheetMusic::Run(command, 600, 0) && MyMusic::IsAudio(flac)) {
      unlink(wav.c_str());
      return flac;
    }
    unlink(flac.c_str());
    return wav;
  }

  // Reads what the program records, until it ends, and then makes the file of it
  static void Read(shared_ptr<Session> s) {
    FILE *raw = fopen(s->raw.c_str(), "wb");
    vector<int16_t> buffer(Window * Channels);
    size_t filled = 0;
    while (raw) {
      const ssize_t n = read(s->fd, reinterpret_cast<char *>(buffer.data()) + filled, buffer.size() * 2 - filled);
      if (n < 0 && errno == EINTR)
        continue;
      if (n <= 0)
        break;
      filled += n;
      if (filled < buffer.size() * 2)
        continue;

      // A window of it
      double sum = 0;
      for (int16_t v : buffer)
        sum += static_cast<double>(v) * v;
      const double level = sqrt(sum / buffer.size()) / 32768;
      const bool written = fwrite(buffer.data(), 1, filled, raw) == filled;
      filled = 0;

      lock_guard<mutex> guard(s->lock);
      if (IsLoud(*s, level)) {
        if (s->first_loud < 0)
          s->first_loud = s->frames;
        s->last_loud = s->frames + Window;
        s->loud += Window;
      }
      s->frames += Window;

      // Once the song has played, the silence after it ends it. Before it, any is fine.
      const bool silent = s->loud >= HeardSeconds * Rate && s->frames - s->last_loud >= SilentSeconds * Rate;
      if (!s->stopping && (!written || silent || s->frames >= static_cast<long long>(MaxSeconds) * Rate)) {
        s->stopping = true;
        s->why = !written ? "It couldn't be written." : silent ? "" : STRING("It stopped after " << MaxSeconds / 60 << " minutes.");
        kill(s->pid, SIGINT);
      }
    }
    close(s->fd);
    if (raw)
      fclose(raw);

    // It may need a moment to end
    int status = 0;
    const auto end = Clock::now() + chrono::seconds(3);
    while (waitpid(s->pid, &status, WNOHANG) == 0) {
      if (Clock::now() > end) {
        kill(s->pid, SIGKILL);
        waitpid(s->pid, &status, 0);
        break;
      }
      this_thread::sleep_for(chrono::milliseconds(20));
    }
    g_spawn_close_pid(s->pid);

    long long from, to;
    bool cancelled;
    {
      lock_guard<mutex> guard(s->lock);
      s->eof = true;
      cancelled = s->cancelled;
      // Of all of it, which is known better now. With a second of what was before and after it.
      const double threshold = Threshold(s->quietest, s->loudest);
      long long first = -1, last = -1;
      for (size_t i = 0; i < s->levels.size(); ++i)
        if (s->levels[i] > threshold) {
          if (first < 0)
            first = i;
          last = i + 1;
        }
      from = first < 0 ? 0 : max(0LL, first * Window - Rate);
      to = first < 0 ? 0 : min(s->frames, last * Window + Rate);
    }

    string path, why;
    if (!cancelled) {
      if (to - from < Rate)
        why = "Nothing was heard. Was something playing, and not muted?";
      else if (!WriteWav(s->raw, s->base + ".wav", from, to))
        why = "It couldn't be written.";
      else
        path = Compressed(s->base + ".wav", s->base);
    }
    unlink(s->raw.c_str());

    lock_guard<mutex> guard(s->lock);
    s->path = path;
    if (!why.empty())
      s->why = why;
    s->finished = true;
  }

  string Start(Source source, const string &folder, const string &name) {
    if (IsBusy())
      return "It's recording already.";

    bool any = false;
    for (const Way &w : Ways(source)) {
      const string program = FindProgram(w.tool);
      if (program.empty())
        continue;
      any = true;

      // Another one may have begun in the same second
      string base = folder + "/" + name;
      for (int i = 2; i < 100 && (Exists(base + ".wav") || Exists(base + ".flac")); ++i)
        base = STRING(folder << "/" << name << " (" << i << ")");
      if (Exists(base + ".wav") || Exists(base + ".flac"))
        return "There's already a recording with that name.";

      vector<string> command(1, program);
      command.insert(command.end(), w.arguments.begin(), w.arguments.end());
      vector<gchar *> args;
      for (const string &c : command)
        args.push_back(const_cast<gchar *>(c.c_str()));
      args.push_back(0);

      shared_ptr<Session> s = make_shared<Session>();
      const GSpawnFlags flags = static_cast<GSpawnFlags>(G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDERR_TO_DEV_NULL
#if GLIB_CHECK_VERSION(2, 74, 0)
                                                         | G_SPAWN_STDIN_FROM_DEV_NULL
#endif
                                                         );
      if (!g_spawn_async_with_pipes(0, args.data(), 0, flags, EndsWithParent, 0, &s->pid, 0, &s->fd, 0, 0))
        continue;
      fcntl(s->fd, F_SETFD, FD_CLOEXEC);
      s->base = base;
      s->tool = w.tool;
      // Hidden, beside where it goes
      s->raw = folder + "/." + base.substr(folder.size() + 1) + ".raw";
      s->started = Clock::now();
      thread(Read, s).detach();

      // Such as pw-record without PipeWire: the next one may work. Not one that was ended.
      const auto end = Clock::now() + chrono::milliseconds(600);
      bool ended = false;
      while (!ended && Clock::now() < end) {
        this_thread::sleep_for(chrono::milliseconds(20));
        lock_guard<mutex> guard(s->lock);
        ended = s->eof && !s->stopping;
      }
      if (ended) {
        {
          lock_guard<mutex> guard(s->lock);
          s->cancelled = true;
        }
        continue;
      }

      s_session = s;
      return "";
    }
#ifdef __APPLE__
    if (any)
      return "None of the programs that record could start: " + Join(Tools(source)) + ". Is the game allowed to use the microphone? "
             "Check System Settings, Privacy and Security, Microphone.";
#endif
    return any ? "None of the programs that record could start: " + Join(Tools(source)) + ". Is there sound on this computer?"
               : Missing(source);
  }

  bool IsRecording() {
    if (!s_session)
      return false;
    lock_guard<mutex> guard(s_session->lock);
    return !s_session->stopping && !s_session->eof;
  }

  bool IsBusy() {
    if (!s_session)
      return false;
    lock_guard<mutex> guard(s_session->lock);
    return !s_session->finished;
  }

  string Tool() {
    return s_session ? s_session->tool : "";
  }

  double Seconds() {
    if (!s_session)
      return 0;
    lock_guard<mutex> guard(s_session->lock);
    return static_cast<double>(s_session->frames) / Rate;
  }

  double Silence() {
    if (!s_session)
      return 0;
    lock_guard<mutex> guard(s_session->lock);
    return s_session->last_loud < 0 ? 0 : static_cast<double>(s_session->frames - s_session->last_loud) / Rate;
  }

  bool Heard() {
    if (!s_session)
      return false;
    lock_guard<mutex> guard(s_session->lock);
    return s_session->loud >= HeardSeconds * Rate;
  }

  void Stop() {
    if (!s_session)
      return;
    lock_guard<mutex> guard(s_session->lock);
    if (!s_session->stopping && !s_session->eof)
      kill(s_session->pid, SIGINT);
    s_session->stopping = true;
  }

  void Cancel() {
    if (!s_session)
      return;
    {
      lock_guard<mutex> guard(s_session->lock);
      s_session->cancelled = true;
      if (!s_session->eof)
        kill(s_session->pid, SIGINT);
      s_session->stopping = true;
    }
    s_session.reset();
  }

  bool Take(string &path, string &why) {
    if (!s_session)
      return false;
    {
      lock_guard<mutex> guard(s_session->lock);
      if (!s_session->finished)
        return false;
      path = s_session->path;
      why = s_session->why;
    }
    s_session.reset();
    return true;
  }
};

namespace AudioLink {

  const static int Timeout = 3600;  // seconds
  const static int MaxSeconds = 20 * 60;

  struct Shared {
    mutex lock;
    bool busy = false, ended = false, cancelled = false;
    int percent = 0;
    string path, why;
  };

  // Never deleted, since the thread may be running when the game ends
  static Shared &State() {
    static Shared *state = new Shared;
    return *state;
  }

  string Program() {
    return FindProgram("ffmpeg").empty() ? "" : FindProgram("yt-dlp");
  }

  string Missing() {
    const bool ytdlp = FindProgram("yt-dlp").empty(), ffmpeg = FindProgram("ffmpeg").empty();
    if (ytdlp && ffmpeg)
      return "yt-dlp and ffmpeg";
    return ytdlp ? "yt-dlp" : ffmpeg ? "ffmpeg" : "";
  }

  bool IsLink(const string &text) {
    return (text.compare(0, 7, "http://") == 0 || text.compare(0, 8, "https://") == 0) && text.size() > 10 &&
           text.find_first_of(" \t\n\r") == string::npos;
  }

  static void RemoveAll(const string &folder) {
    if (DIR *dir = opendir(folder.c_str())) {
      while (struct dirent *ent = readdir(dir))
        if (string(ent->d_name) != "." && string(ent->d_name) != "..")
          unlink((folder + "/" + ent->d_name).c_str());
      closedir(dir);
    }
    rmdir(folder.c_str());
  }

  // What yt-dlp said last of it
  static string Said(const string &said, const string &key) {
    string found;
    size_t at = 0;
    while ((at = said.find(key + " ", at)) != string::npos) {
      if (at == 0 || said[at - 1] == '\n') {
        const size_t end = said.find('\n', at);
        if (end == string::npos)
          break;
        found = said.substr(at + key.size() + 1, end - at - key.size() - 1);
      }
      at += key.size();
    }
    return found;
  }

  // Like "yt-dlp: HTTP Error 404: Not Found", from its last error
  static string TheError(const string &said) {
    const string generic = "Its sound couldn't be taken. Is it a page with a song, that can be seen without signing in?";
    const size_t at = said.rfind("ERROR: ");
    if (at == string::npos || (at > 0 && said[at - 1] != '\n'))
      return generic;
    string error = said.substr(at + 7, said.find('\n', at) - at - 7);
    // Without where it came from: "[generic] id: ", and "(caused by ...)"
    if (error.compare(0, 1, "[") == 0 && error.find("] ") != string::npos) {
      error.erase(0, error.find("] ") + 2);
      const size_t colon = error.find(": ");
      if (colon != string::npos && colon < 60 && error.find(' ') > colon)
        error.erase(0, colon + 2);
    }
    const size_t cause = error.find(" (caused by");
    if (cause != string::npos)
      error.erase(cause);
    if (error.size() > 140)
      error = error.substr(0, 137) + "...";
    return error.empty() ? generic : "yt-dlp: " + error;
  }

  static void Fetch(const string &program, const string &url, const string &folder) {
    // Hidden, so the library doesn't show what's left of it
    const string working = STRING(folder << "/.linthesia-link-" << getpid());
    RemoveAll(working);
    g_mkdir_with_parents(working.c_str(), 0700);

    string said;
    // What goes wrong is told on stderr, so it's read too
    const vector<string> command = {
      "nice", "-n", "10", "sh", "-c", "exec \"$0\" \"$@\" 2>&1", program, "--no-playlist", "--no-overwrites", "--newline", "--progress",
      "--progress-delta", "1", "--progress-template", "download:progress %(progress._percent_str)s",
      "--match-filter", STRING("duration <=? " << MaxSeconds), "--max-filesize", "500M",
      "-x", "--audio-format", "mp3", "--audio-quality", "2",
      "-o", working + "/%(title).120B.%(ext)s", "--print", "after_move:file %(filepath)s", "--", url
    };
    const bool ok = SheetMusic::Run(command, Timeout, &said, [&] {
      lock_guard<mutex> guard(State().lock);
      State().percent = AudioScan::Percent(said);
      return !State().cancelled;
    });

    string path, why;
    const string got = Said(said, "file");
    bool cancelled;
    {
      lock_guard<mutex> guard(State().lock);
      cancelled = State().cancelled;
    }
    if (cancelled)
      why = "Cancelled";
    else if (!ok || got.empty() || !MyMusic::IsAudio(got))
      why = said.find("does not pass filter") != string::npos ? STRING("It's longer than " << MaxSeconds / 60 << " minutes")
                                                               : TheError(said);
    else {
      // Beside the other songs, by its title
      const string name = got.substr(got.find_last_of('/') + 1);
      const size_t dot = name.find_last_of('.');
      for (int i = 1; i < 100 && path.empty(); ++i) {
        const string to = folder + "/" + (i == 1 ? name : STRING(name.substr(0, dot) << " (" << i << ")" << name.substr(dot)));
        if (!Exists(to) && rename(got.c_str(), to.c_str()) == 0)
          path = to;
      }
      if (path.empty())
        why = "It couldn't be put into My Music";
    }
    RemoveAll(working);

    lock_guard<mutex> guard(State().lock);
    State().path = path;
    State().why = why;
    State().ended = true;
    State().busy = false;
  }

  bool Start(const string &url, const string &folder) {
    const string program = Program();
    if (program.empty() || !IsLink(url))
      return false;

    lock_guard<mutex> guard(State().lock);
    if (State().busy)
      return false;
    State().busy = true;
    State().ended = State().cancelled = false;
    State().percent = 0;
    thread(Fetch, program, url, folder).detach();
    return true;
  }

  bool IsBusy() {
    lock_guard<mutex> guard(State().lock);
    return State().busy;
  }

  void Cancel() {
    lock_guard<mutex> guard(State().lock);
    State().cancelled = true;
  }

  int Percent() {
    lock_guard<mutex> guard(State().lock);
    return State().percent;
  }

  bool Take(string &path, string &why) {
    lock_guard<mutex> guard(State().lock);
    if (!State().ended)
      return false;
    State().ended = false;
    path = State().path;
    why = State().why;
    return true;
  }
};
