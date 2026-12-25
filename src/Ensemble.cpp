// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "Ensemble.h"
#include "Session.h"
#include "UserSettings.h"
#include "Progress.h"
#include "MyMusic.h"
#include "Playlists.h"
#include "DataPaths.h"
#include "SheetPages.h"
#include "SheetView.h"
#include "TrackStore.h"
#include "libmidi/Midi.h"

#include <algorithm>
#include <cstring>
#include <deque>
#include <iostream>
#include <map>
#include <sstream>

#include <glib.h>

using namespace std;

namespace Ensemble {

  // For the others to have opened the song, when it starts
  static const int64_t StartDelay = 2 * G_USEC_PER_SEC;

  typedef Net::Session::Fields Fields;

  struct Clock {
    bool playing = false, paused = false, over = false;
    int64_t at = 0;      // The host's time when it's at base, and goes on
    int64_t base = 0;
    int speed = 100;
    int run = 0;
    string by, by_name;  // Who paused it
    int beats = 0;       // Counted before it goes on, up to at
    int64_t beat = 0;
    int64_t from = 0, to = 0;  // The section, if any
  };

  // The screen of the song says so each update, or it isn't open
  static const int64_t OpenFor = G_USEC_PER_SEC;

  static Clock s_clock;

  // The song shared: here, and as it's sent
  static string s_path, s_name, s_data, s_checksum;

  static bool s_song_pending = false, s_sheet_pending = false;
  static Fields s_sheet;           // Host: as it's sent
  static int s_started = 0;        // The run that was taken

  static map<string, int> s_roles;  // This device's part, by hand
  static deque<Gift> s_gifts;        // Songs sent here
  // Those the last was sent to from here, and whether through the session
  struct Sent { string id, name; bool in_session; };
  static vector<Sent> s_sent;
  // Playlists that are still coming, song by song, by who sent them
  static map<string, Gift> s_lists;
  static Player s_own;               // What's played here
  static map<string, Player> s_parts;  // Host: by member
  static string s_presses;           // Not told yet
  static deque<Press> s_pressed;     // By others, not taken yet
  static Score s_score;              // This one's
  static Fields s_score_told;
  static map<string, Score> s_scores;  // Of all, by id: the host's are told
  static Fields s_scores_told;
  static int64_t s_scored = 0;
  static vector<Player> s_players;   // Guest: as the host told, itself first
  static string s_part_told;         // Guest
  static Fields s_players_told;      // Host
  static bool s_anyone = false, s_open = false;  // Guest: as the host told
  static int64_t s_opened = 0;       // Host
  static bool s_cued = false;
  static bool s_pause_asked = false, s_pause = false;  // Host
  static string s_pause_by;
  static map<string, int> s_colors;  // Host: by member, itself 0
  static Jam s_jam;                  // Host: its own, guest: the host's
  static bool s_jam_pending = false; // Guest

  static Net::Session &Session() { return Net::LocalSession(); }

  void Reset() {
    s_clock = Clock();
    s_path = s_name = s_data = s_checksum = s_part_told = "";
    s_song_pending = s_sheet_pending = false;
    s_sheet.clear();
    s_started = 0;
    s_parts.clear();
    s_roles.clear();
    s_presses = "";
    s_pressed.clear();
    s_score = Score();
    s_score_told.clear();
    s_scores.clear();
    s_scores_told.clear();
    s_players.clear();
    s_players_told.clear();
    s_colors.clear();
    s_own.color = 0;
    s_anyone = s_open = s_cued = s_pause_asked = false;
    s_opened = 0;
    s_jam = Jam();
    s_jam_pending = false;
  }

  bool Hosting() { return Session().GetRole() == Net::Session::Hosting; }
  bool Following() { return Session().GetRole() == Net::Session::Joined; }
  bool Remote() { return Session().Remote(); }
  string HostName() { return Session().HostName(); }

  static int64_t Number(const Fields &fields, const char *key) {
    const auto i = fields.find(key);
    return i == fields.end() ? 0 : g_ascii_strtoll(i->second.c_str(), nullptr, 10);
  }

  static string Value(const Fields &fields, const char *key) {
    const auto i = fields.find(key);
    return i == fields.end() ? "" : i->second;
  }

  static string Checksum(const string &data) {
    gchar *sum = g_compute_checksum_for_data(G_CHECKSUM_SHA256,
                                             reinterpret_cast<const guchar *>(data.data()), data.size());
    const string result = sum;
    g_free(sum);
    return result;
  }

  static Fields SongFields() {
    gchar *text = g_base64_encode(reinterpret_cast<const guchar *>(s_data.data()), s_data.size());
    const Fields fields = { { "name", s_name }, { "midi", text } };
    g_free(text);
    return fields;
  }

  static Fields ClockFields() {
    return { { "playing", s_clock.playing ? "1" : "0" }, { "paused", s_clock.paused ? "1" : "0" },
             { "over", s_clock.over ? "1" : "0" }, { "at", to_string(s_clock.at) },
             { "base", to_string(s_clock.base) }, { "speed", to_string(s_clock.speed) },
             { "run", to_string(s_clock.run) }, { "by", s_clock.by }, { "byname", s_clock.by_name },
             { "beats", to_string(s_clock.beats) }, { "beat", to_string(s_clock.beat) },
             { "from", to_string(s_clock.from) }, { "to", to_string(s_clock.to) } };
  }

  static string MyId() {
    const string &id = Net::Local().Id();
    return id.empty() ? Net::DeviceId() : id;
  }

  // Who plays here: the profile, unless it was never given a name
  static string OwnName() {
    static string name;
    static int64_t read = 0;
    const int64_t now = g_get_monotonic_time();
    if (!read || now - read > G_USEC_PER_SEC) {
      read = now;
      name = Progress::Current().name;
      if (name == "Player 1")
        name = "";
    }
    if (!name.empty())
      return name;
    return Net::Local().Name().empty() ? Net::DeviceName() : Net::Local().Name();
  }

  static string List(const set<size_t> &tracks) {
    string list;
    for (const size_t track : tracks)
      list += (list.empty() ? "" : " ") + to_string(track);
    return list;
  }

  static set<size_t> Tracks(const string &list) {
    set<size_t> tracks;
    istringstream in(list);
    for (size_t track; in >> track;)
      tracks.insert(track);
    return tracks;
  }

  static bool IsOpen() { return s_opened && g_get_monotonic_time() - s_opened < OpenFor; }

  // Host: who plays what, and whether they may start it, when it changed
  static void TellPlayers() {
    Fields fields = { { "anyone", AnyoneStarts() ? "1" : "0" }, { "open", IsOpen() ? "1" : "0" } };
    vector<Player> players = Others();
    s_own.id = MyId();
    s_own.name = OwnName();
    players.insert(players.begin(), s_own);
    fields["players"] = to_string(players.size());
    for (size_t i = 0; i < players.size(); ++i) {
      const string n = to_string(i);
      fields["id" + n] = players[i].id;
      fields["name" + n] = players[i].name;
      fields["part" + n] = players[i].part;
      fields["tracks" + n] = List(players[i].tracks);
      fields["of" + n] = to_string(players[i].track_count);
      fields["color" + n] = to_string(players[i].color);
      fields["away" + n] = players[i].away ? "1" : "0";
      fields["playing" + n] = players[i].playing ? "1" : "0";
      fields["free" + n] = players[i].free_play ? "1" : "0";
    }
    if (fields == s_players_told)
      return;
    s_players_told = fields;
    Session().TellAll("players", fields);
  }

  static void ReadPlayers(const Fields &fields) {
    s_anyone = Number(fields, "anyone") != 0;
    s_open = Number(fields, "open") != 0;
    s_players.clear();
    const int64_t count = min<int64_t>(64, Number(fields, "players"));
    for (int64_t i = 0; i < count; ++i) {
      const string n = to_string(i);
      Player player;
      player.id = Value(fields, ("id" + n).c_str());
      player.name = Value(fields, ("name" + n).c_str());
      player.part = Value(fields, ("part" + n).c_str());
      player.tracks = Tracks(Value(fields, ("tracks" + n).c_str()));
      player.track_count = static_cast<size_t>(Number(fields, ("of" + n).c_str()));
      player.away = Number(fields, ("away" + n).c_str()) != 0;
      player.playing = Number(fields, ("playing" + n).c_str()) != 0;
      player.free_play = Number(fields, ("free" + n).c_str()) != 0;
      player.color = static_cast<int>(max<int64_t>(0, Number(fields, ("color" + n).c_str())) % ColorCount);
      if (player.id != MyId())
        s_players.push_back(player);
      else
        s_own.color = player.color;
    }
  }

  vector<Player> Others() {
    if (!Hosting())
      return Following() ? s_players : vector<Player>();
    vector<Player> others;
    for (const Net::Session::Member &member : Session().Members()) {
      Player player;
      const auto part = s_parts.find(member.id);
      if (part != s_parts.end())
        player = part->second;
      player.id = member.id;
      // With the device, if others have the same
      const auto named = [&](const string &id) {
        const auto i = s_parts.find(id);
        return i == s_parts.end() ? string() : i->second.name;
      };
      const string own = named(member.id);
      bool same = own == OwnName();
      for (const Net::Session::Member &other : Session().Members())
        same = same || (other.id != member.id && named(other.id) == own);
      player.name = own.empty() ? member.name : same && own != member.name ? own + " (" + member.name + ")" : own;
      player.away = member.away;
      // The first that's free, and then it stays
      if (!s_colors.count(member.id)) {
        int color = 1;
        while (color < ColorCount && any_of(s_colors.begin(), s_colors.end(),
                                            [&](const pair<const string, int> &c) { return c.second == color; }))
          ++color;
        s_colors[member.id] = color % ColorCount;
      }
      player.color = s_colors[member.id];
      others.push_back(player);
    }
    // Those of who left are free again
    for (auto i = s_colors.begin(); i != s_colors.end();)
      i = any_of(others.begin(), others.end(), [&](const Player &p) { return p.id == i->first; }) ? next(i) : s_colors.erase(i);
    return others;
  }

  int OwnColor() { return s_own.color; }

  vector<Player> PlayersOf(size_t track, size_t track_count) {
    vector<Player> players;
    if (!Hosting() && !Following())
      return players;
    if (s_own.tracks.count(track) && s_own.track_count == track_count) {
      players.push_back(s_own);
      players.back().name = "You";
    }
    for (const Player &player : Others())
      if (!player.away && player.track_count == track_count && player.tracks.count(track))
        players.push_back(player);
    return players;
  }

  bool Sees() { return UserSetting::Get(SEE_ENSEMBLE_KEY, "off") == "on"; }
  bool Hears() { return UserSetting::Get(HEAR_ENSEMBLE_KEY, "off") == "on"; }
  void SetSees(bool on) { UserSetting::Set(SEE_ENSEMBLE_KEY, on ? "on" : "off"); }
  bool HearsWrong() { return UserSetting::Get(HEAR_WRONG_KEY, "off") == "on"; }
  void SetHearsWrong(bool on) { UserSetting::Set(HEAR_WRONG_KEY, on ? "on" : "off"); }

  void SetHears(bool on) { UserSetting::Set(HEAR_ENSEMBLE_KEY, on ? "on" : "off"); }

  bool BarLate() { return UserSetting::Get("ensemble_bar_late", "off") == "on"; }
  void SetBarLate(bool on) { UserSetting::Set("ensemble_bar_late", on ? "on" : "off"); }

  void Played(int note, int velocity, int channel, bool hit, int64_t position, int program) {
    if (!Hosting() && !Following())
      return;
    s_presses += (s_presses.empty() ? "" : ";") + to_string(note) + " " + to_string(velocity) + " " +
                 to_string(channel) + " " + (hit ? "1" : "0") + " " + to_string(position);
    // Earlier versions read up to the position
    if (program >= 0)
      s_presses += " " + to_string(program & 0x7F);
  }

  bool TakePress(Press &press) {
    if (s_pressed.empty())
      return false;
    press = s_pressed.front();
    s_pressed.pop_front();
    return true;
  }

  static void ReadPresses(const string &from, const string &list) {
    if (from == MyId())
      return;
    int color = 0;
    for (const Player &player : Others())
      if (player.id == from)
        color = player.color;
    istringstream all(list);
    for (string one; getline(all, one, ';');) {
      Press press;
      int hit = 0;
      istringstream in(one);
      if (!(in >> press.note >> press.velocity >> press.channel >> hit) || press.note < 0 || press.note > 127 ||
          press.velocity < 0 || press.velocity > 127 || press.channel < 0 || press.channel > 15)
        continue;
      // Earlier versions don't tell it
      long long position = 0;
      if (in >> position)
        press.position = position;
      int program = -1;
      if (in >> program && program >= 0 && program < 128)
        press.program = program;
      press.player = from;
      press.color = color;
      press.hit = hit != 0;
      s_pressed.push_back(press);
    }
    // Nobody takes them, away from the song
    while (s_pressed.size() > 512)
      s_pressed.pop_front();
  }

  // What was played here since the last update
  static void TellPresses() {
    if (s_presses.empty())
      return;
    if (Hosting())
      Session().TellAll("pressed", { { "from", MyId() }, { "keys", s_presses } });
    else
      Session().TellHost("press", { { "keys", s_presses } });
    s_presses = "";
  }

  static void ForgetScores() {
    s_score = Score();
    s_score_told.clear();
    s_scores.clear();
    s_scores_told.clear();
  }

  static Fields ScoreFields(const Score &s, const string &n) {
    return { { "id" + n, s.id }, { "name" + n, s.name }, { "part" + n, s.part }, { "color" + n, to_string(s.color) },
             { "hits" + n, to_string(s.hits) }, { "played" + n, to_string(s.played) }, { "total" + n, to_string(s.total) },
             { "wrong" + n, to_string(s.wrong) }, { "streak" + n, to_string(s.streak) },
             { "points" + n, to_string(s.points) }, { "over" + n, s.over ? "1" : "0" } };
  }

  static Score ReadScore(const Fields &fields, const string &n) {
    const auto number = [&](const char *key) {
      return static_cast<int>(max<int64_t>(0, min<int64_t>(1000000000, Number(fields, (key + n).c_str()))));
    };
    Score s;
    s.id = Value(fields, ("id" + n).c_str());
    s.name = Value(fields, ("name" + n).c_str());
    s.part = Value(fields, ("part" + n).c_str());
    s.color = number("color") % ColorCount;
    s.hits = number("hits");
    s.played = number("played");
    s.total = number("total");
    s.wrong = number("wrong");
    s.streak = number("streak");
    s.points = number("points");
    s.over = number("over") != 0;
    return s;
  }

  void SetScore(const Score &score) {
    if (!Hosting() && !Following())
      return;
    s_score = score;
    s_score.id = MyId();
    s_score.name = OwnName();
    s_score.color = s_own.color;
    if (s_score.total > 0)
      s_scores[s_score.id] = s_score;
    if (s_score.over)
      s_scored = 0;
  }

  // Not each note: a few times in a second
  static void TellScores() {
    const int64_t now = g_get_monotonic_time();
    if (s_scored && now - s_scored < G_USEC_PER_SEC / 4)
      return;
    s_scored = now;
    if (Hosting()) {
      Fields fields = { { "scores", to_string(s_scores.size()) } };
      int i = 0;
      for (const auto &score : s_scores) {
        const Fields one = ScoreFields(score.second, to_string(i++));
        fields.insert(one.begin(), one.end());
      }
      if (fields != s_scores_told && !s_scores.empty())
        Session().TellAll("scores", s_scores_told = fields);
    } else if (s_score.total > 0) {
      const Fields fields = ScoreFields(s_score, "");
      if (fields != s_score_told)
        Session().TellHost("score", s_score_told = fields);
    }
  }

  vector<Score> Scores() {
    vector<Score> scores;
    for (const auto &score : s_scores) {
      if (score.first != MyId()) {
        scores.push_back(score.second);
        continue;
      }
      scores.insert(scores.begin(), score.second);
      scores.front().name = "You";
    }
    return scores;
  }

  string PartName(const Midi &midi, const set<size_t> &tracks) {
    if (tracks.empty())
      return "listens";
    size_t left = 0, right = 0;
    for (const size_t track : tracks) {
      left += midi.Tracks()[track].Hand() == HandLeft;
      right += midi.Tracks()[track].Hand() == HandRight;
    }
    if (left == tracks.size())
      return "left hand";
    if (right == tracks.size())
      return "right hand";
    if (left && right && left + right == tracks.size())
      return "both hands";
    return tracks.size() == 1 ? "one track" : to_string(tracks.size()) + " tracks";
  }

  bool AnyoneStarts() {
    return Following() ? s_anyone : UserSetting::Get(ANYONE_STARTS_KEY, "off") == "on";
  }

  void SetAnyoneStarts(bool anyone) { UserSetting::Set(ANYONE_STARTS_KEY, anyone ? "on" : "off"); }

  void SetOpen(const string &path) {
    if (Hosting() && IsShared(path))
      s_opened = g_get_monotonic_time();
  }

  bool CanCue(const string &path) {
    return Following() && Session().Connected() && s_anyone && s_open && !s_song_pending &&
           IsShared(path) && (!s_clock.playing || s_clock.over);
  }

  void Cue() { Session().TellHost("cue", {}); }

  bool TakeCue() {
    const bool cued = s_cued;
    s_cued = false;
    return cued;
  }

  bool CanPause(const string &path) {
    return Session().Connected() && s_anyone && IsPlaying(path);
  }

  void AskPause(bool pause) { Session().TellHost("pause", { { "paused", pause ? "1" : "0" } }); }

  bool TakePause(bool &pause, string &by) {
    if (!s_pause_asked)
      return false;
    s_pause_asked = false;
    pause = s_pause;
    by = s_pause_by;
    return true;
  }

  static void ForgetScores();

  static Fields JamFields() {
    return { { "on", s_jam.on ? "1" : "0" }, { "metronome", s_jam.metronome ? "1" : "0" },
             { "bpm", to_string(s_jam.bpm) }, { "beats", to_string(s_jam.beats) }, { "at", to_string(s_jam.at) } };
  }

  int64_t Now() { return Session().HostNow(); }

  void SetJam(const Jam &jam) {
    if (!Hosting())
      return;
    // The bar is found again each update: a little off isn't told
    const bool same = jam.on == s_jam.on && jam.metronome == s_jam.metronome && jam.bpm == s_jam.bpm &&
                      jam.beats == s_jam.beats && llabs(jam.at - s_jam.at) < 2000;
    if (same)
      return;
    // The song that comes next is sent again, though it may be the same
    if (jam.on && !s_jam.on) {
      s_path = s_name = s_data = s_checksum = "";
      s_sheet.clear();
    }
    s_jam = jam;
    Session().TellAll("jam", JamFields());
  }

  static void ReadJam(const Fields &fields) {
    Jam jam;
    jam.on = Number(fields, "on") != 0;
    jam.metronome = Number(fields, "metronome") != 0;
    jam.bpm = static_cast<int>(max<int64_t>(30, min<int64_t>(300, Number(fields, "bpm"))));
    jam.beats = static_cast<int>(max<int64_t>(1, min<int64_t>(16, Number(fields, "beats"))));
    jam.at = Number(fields, "at");
    if (jam.on && !s_jam.on) {
      s_jam_pending = true;
      // The host's next song comes again, also the one it had
      s_checksum = "";
      // In Free Play it follows along, elsewhere it's only told
      if (!s_own.free_play)
        Session().Notice(HostName() + " is in Free Play.");
    }
    if (!jam.on)
      s_jam_pending = false;
    s_jam = jam;
  }

  Jam HostJam() { return Following() && Session().ClockKnown() ? s_jam : Jam(); }

  bool TakeJam() {
    const bool pending = s_jam_pending && Following();
    s_jam_pending = false;
    return pending;
  }

  static void TellClock() {
    if (Hosting())
      Session().TellAll("clock", ClockFields());
  }

  void Share(const string &path, bool again) {
    if (!Hosting() || path.empty() || (path == s_path && !again))
      return;
    gchar *contents = nullptr;
    gsize length = 0;
    if (!g_file_get_contents(path.c_str(), &contents, &length, nullptr))
      return;
    s_path = path;
    gchar *name = g_path_get_basename(path.c_str());
    s_name = name;
    g_free(name);
    s_data.assign(contents, length);
    g_free(contents);

    const string checksum = Checksum(s_name + "\n" + s_data);
    if (checksum == s_checksum)
      return;
    s_checksum = checksum;
    s_sheet.clear();
    Session().TellAll("song", SongFields());
  }

  // Less than what a message may be, in base64
  static const size_t LargestSheet = 5 * 1024 * 1024;

  void ShareSheet(const string &key) {
    if (!Hosting() || Value(s_sheet, "key") == key)
      return;
    const SheetJob::FileData files = SheetJob::Kept(key);
    Fields fields = { { "key", key }, { "files", to_string(files.size()) } };
    size_t size = 0, i = 0;
    for (const auto &file : files) {
      gchar *text = g_base64_encode(reinterpret_cast<const guchar *>(file.second.data()), file.second.size());
      fields["name" + to_string(i)] = file.first;
      fields["data" + to_string(i)] = text;
      g_free(text);
      size += file.second.size();
      ++i;
    }
    if (files.empty() || size > LargestSheet)
      return;
    s_sheet = fields;
    Session().TellAll("sheet", s_sheet);
  }

  static void ReceiveSheet(const Fields &fields) {
    SheetJob::FileData files;
    const int64_t count = min<int64_t>(1000, Number(fields, "files"));
    for (int64_t i = 0; i < count; ++i) {
      gsize length = 0;
      guchar *bytes = g_base64_decode(Value(fields, ("data" + to_string(i)).c_str()).c_str(), &length);
      files[Value(fields, ("name" + to_string(i)).c_str())] = string(reinterpret_cast<const char *>(bytes), length);
      g_free(bytes);
    }
    if (SheetJob::Keep(Value(fields, "key"), files))
      s_sheet_pending = true;
    else
      cout << "WARNING :: the sheet music from " << HostName() << " can't be kept" << endl;
  }

  bool TakeSheet() {
    const bool came = s_sheet_pending;
    s_sheet_pending = false;
    return came;
  }

  bool IsSongKept() {
    string there, shared;
    return !s_name.empty() && MyMusic::ReadMidi(MyMusic::Where() + "/" + s_name, there) &&
           MyMusic::ReadMidi(s_path, shared) && there == shared;
  }

  // The path of a file called name with exactly this data, under folder, or empty
  static string FindIn(const string &folder, const string &name, const string &data, int depth) {
    GDir *dir = depth > 0 ? g_dir_open(folder.c_str(), 0, nullptr) : nullptr;
    if (!dir)
      return "";
    string found;
    for (const gchar *entry; found.empty() && (entry = g_dir_read_name(dir));) {
      const string path = folder + "/" + entry;
      string there;
      if (name == entry) {
        if (MyMusic::ReadMidi(path, there) && there == data)
          found = path;
      }
      else if (!strchr(entry, '.') || g_file_test(path.c_str(), G_FILE_TEST_IS_DIR))
        found = FindIn(path, name, data, depth - 1);
    }
    g_dir_close(dir);
    return found;
  }

  static bool IsIn(const string &folder, const string &name, const string &data, int depth) {
    return !FindIn(folder, name, data, depth).empty();
  }

  bool IsSongOfGame() {
    // Looked for once
    static string checked;
    static bool result = false;
    if (s_checksum != checked) {
      string data;
      checked = s_checksum;
      result = MyMusic::ReadMidi(s_path, data) && IsIn(DataPaths::Music(), s_name, data, 5);
    }
    return result;
  }

  string KeepSong() {
    string data;
    if (s_path.empty() || !MyMusic::ReadMidi(s_path, data))
      return "The song can't be read.";
    MyMusic::Result result;
    const string path = MyMusic::Add(data, s_name, MyMusic::Where(), result);
    if (path.empty())
      return "The song couldn't be kept.";
    return result.added ? "Kept in My Music." : "It's in My Music already.";
  }

  void Go(int64_t position, int speed, int64_t delay) {
    s_clock.playing = true;
    s_clock.paused = s_clock.over = false;
    s_clock.at = Session().HostNow() + delay;
    s_clock.base = position;
    s_clock.speed = speed;
    s_clock.beats = 0;
    TellClock();
  }

  void GoCounted(int64_t position, int speed, int beats, int64_t beat_length, int64_t before) {
    // A little before the first of them, for the others to hear of it
    const int64_t Before = max<int64_t>(before, G_USEC_PER_SEC * 3 / 10);
    s_clock.playing = true;
    s_clock.paused = s_clock.over = false;
    s_clock.at = Session().HostNow() + Before + beats * beat_length;
    s_clock.base = position;
    s_clock.speed = speed;
    s_clock.beats = beats;
    s_clock.beat = beat_length;
    TellClock();
  }

  void SetSection(int64_t from, int64_t to) {
    if (from == s_clock.from && to == s_clock.to)
      return;
    s_clock.from = from;
    s_clock.to = to;
    TellClock();
  }

  bool Section(int64_t &from, int64_t &to) {
    from = s_clock.from;
    to = s_clock.to;
    return Following() && s_clock.playing && to > from;
  }

  void ChangeSpeed(int64_t position, int speed) {
    if (Session().HostNow() < s_clock.at) {
      s_clock.speed = speed;
      TellClock();
    } else
      Go(position, speed, 0);
  }

  void Pause(int64_t position, const string &by) {
    s_clock.paused = true;
    s_clock.base = position;
    s_clock.beats = 0;
    s_clock.by = by.empty() ? MyId() : by;
    s_clock.by_name = OwnName();
    for (const Player &player : Others())
      if (player.id == by)
        s_clock.by_name = player.name;
    TellClock();
  }

  void MovePaused(int64_t position) {
    s_clock.base = position;
    TellClock();
  }

  string PausedBy() {
    if (s_clock.by == MyId())
      return "you";
    return s_clock.by_name.empty() ? HostName() : s_clock.by_name;
  }

  int CountedBeat() {
    if (!s_clock.playing || s_clock.paused || s_clock.beats <= 0 || s_clock.beat <= 0)
      return 0;
    const int64_t left = s_clock.at - Session().HostNow();
    if (left <= 0 || left > s_clock.beats * s_clock.beat)
      return 0;
    return s_clock.beats - static_cast<int>((left - 1) / s_clock.beat);
  }

  void Begin(int64_t position, int speed) {
    // Not from 1: a host that was started again would count the same
    if (s_clock.run == 0)
      s_clock.run = g_random_int_range(1, 1000000000);
    ++s_clock.run;
    ForgetScores();
    Go(position, speed, StartDelay);
  }

  void End(bool over) {
    if (!s_clock.playing)
      return;
    s_pause_asked = false;
    s_clock.playing = false;
    s_clock.over = over;
    TellClock();
  }

  // A name for the file, from another device: never a path, nor hidden
  static string SafeName(const string &sent) {
    string name;
    for (const char c : sent)
      name += (static_cast<unsigned char>(c) < 32 || strchr("/\\:*?\"<>|", c)) ? '_' : c;
    while (!name.empty() && name[0] == '.')
      name.erase(0, 1);
    if (name.size() > 120 || !g_utf8_validate(name.c_str(), -1, nullptr))
      name = "";
    if (name.size() < 5)
      name = "Shared.mid";
    const string end = name.substr(name.size() - 4);
    return g_ascii_strcasecmp(end.c_str(), ".mid") == 0 ? name : name + ".mid";
  }

  // The host's song, into the cache: only what can be read as one
  static void Receive(const Fields &fields) {
    const string text = Value(fields, "midi");
    gsize length = 0;
    guchar *bytes = g_base64_decode(text.c_str(), &length);
    const string data(reinterpret_cast<const char *>(bytes), length);
    g_free(bytes);

    const string name = SafeName(Value(fields, "name"));
    const string checksum = Checksum(name + "\n" + data);
    // Sent again when the connection comes back
    if (checksum == s_checksum)
      return;

    try {
      istringstream in(data);
      Midi::ReadFromStream(in);
    }
    catch (const exception &) {
      cout << "WARNING :: the song from " << HostName() << " can't be read" << endl;
      return;
    }

    const string folder = string(g_get_user_cache_dir()) + "/linthesia/shared";
    const string path = folder + "/" + name;
    g_mkdir_with_parents(folder.c_str(), 0700);
    if (!g_file_set_contents(path.c_str(), data.data(), data.size(), nullptr)) {
      cout << "WARNING :: can't write " << path << endl;
      return;
    }
    s_path = path;
    s_name = name;
    s_checksum = checksum;
    s_song_pending = true;
    // In the middle of another, it isn't taken there
    if (s_own.playing)
      Session().Notice(HostName() + " opened another song: " + name);
  }

  // The song and, if it was made, its sheet: as a song of the session goes
  static bool GiftFields(const string &path, Fields &fields) {
    gchar *contents = nullptr;
    gsize length = 0;
    if (!g_file_get_contents(path.c_str(), &contents, &length, nullptr))
      return false;
    const string data(contents, length);
    g_free(contents);
    gchar *name = g_path_get_basename(path.c_str());
    gchar *text = g_base64_encode(reinterpret_cast<const guchar *>(data.data()), data.size());
    fields = { { "name", name }, { "midi", text }, { "from", OwnName() },
               { "device", Net::Local().Name().empty() ? Net::DeviceName() : Net::Local().Name() } };
    g_free(name);
    g_free(text);

    try {
      istringstream in(data);
      Midi midi = Midi::ReadFromStream(in);
      const Notation::Score score = SheetView::ScoreOf(midi, TrackStore::Load(midi, true));
      if (!SheetJob::IsBundled(score) && SheetJob::IsKept(score)) {
        const SheetJob::FileData files = SheetJob::Kept(SheetJob::Key(score));
        size_t size = 0, i = 0;
        for (const auto &file : files)
          size += file.second.size();
        if (size <= LargestSheet) {
          fields["key"] = SheetJob::Key(score);
          fields["files"] = to_string(files.size());
          for (const auto &file : files) {
            gchar *encoded = g_base64_encode(reinterpret_cast<const guchar *>(file.second.data()), file.second.size());
            fields["name" + to_string(i)] = file.first;
            fields["data" + to_string(i)] = encoded;
            g_free(encoded);
            ++i;
          }
        }
      }
    }
    catch (const exception &) {
      return false;
    }
    return true;
  }

  // A playlist can't be longer, nor can one be received longer
  static const int64_t MostSongs = 200;

  void SendTo(const vector<Recipient> &to, const vector<string> &paths, const string &list) {
    s_sent.clear();
    vector<Fields> gifts;
    for (const string &path : paths) {
      Fields fields;
      if (gifts.size() < static_cast<size_t>(MostSongs) && GiftFields(path, fields))
        gifts.push_back(fields);
    }
    if (gifts.empty())
      return;
    if (!list.empty())
      for (size_t i = 0; i < gifts.size(); ++i) {
        gifts[i]["list"] = list;
        gifts[i]["pos"] = to_string(i + 1);
        gifts[i]["count"] = to_string(gifts.size());
      }

    Net::Session &session = Session();
    for (const Recipient &r : to) {
      s_sent.push_back({ r.id, r.name, r.in_session });
      if (r.in_session) {
        for (const Fields &gift : gifts) {
          if (session.GetRole() == Net::Session::Hosting)
            session.TellMember(r.id, "gift", gift);
          else
            session.TellHost("gift", gift);
        }
        continue;
      }
      Net::Session::Says says;
      for (const Fields &gift : gifts)
        says.push_back(make_pair(string("gift"), gift));
      Net::Peer peer = r.peer;
      peer.id = r.id;
      session.VisitWithAll(peer, says);
    }
  }

  void SendSong(const Net::Peer &peer, const string &path) {
    Recipient r;
    r.id = peer.id;
    r.name = peer.name;
    r.peer = peer;
    SendTo(vector<Recipient>(1, r), vector<string>(1, path));
  }

  vector<Recipient> Recipients() {
    vector<Recipient> found;
    const auto known = [&](const string &id) {
      return any_of(found.begin(), found.end(), [&](const Recipient &r) { return r.id == id; });
    };
    const Net::Session &session = Session();
    if (session.GetRole() == Net::Session::Hosting)
      for (const Net::Session::Member &member : session.Members()) {
        if (member.away || known(member.id))
          continue;
        Recipient r;
        r.id = member.id;
        r.name = member.name;
        r.in_session = true;
        found.push_back(r);
      }
    if (session.GetRole() == Net::Session::Joined && session.Connected() && !session.HostId().empty()) {
      Recipient r;
      r.id = session.HostId();
      r.name = session.HostName();
      r.in_session = true;
      found.push_back(r);
    }
    for (const Net::Peer &peer : Net::Local().Peers()) {
      if (peer.port <= 0 || known(peer.id))
        continue;
      Recipient r;
      r.id = peer.id;
      r.name = peer.name;
      r.peer = peer;
      found.push_back(r);
    }
    return found;
  }

  bool AtAddress(const string &text, Recipient &recipient) {
    Net::Peer peer;
    if (!Net::ParseAddress(text, peer))
      return false;
    peer.id = "address:" + peer.address + ":" + to_string(peer.port);
    recipient = Recipient();
    recipient.id = peer.id;
    recipient.name = peer.name;
    recipient.peer = peer;
    return true;
  }

  string Sending() {
    if (s_sent.empty())
      return "";
    const auto visits = Session().Visits();
    size_t waiting = 0, failed = 0;
    string unreached;
    for (const Sent &sent : s_sent) {
      if (sent.in_session)
        continue;
      const auto visit = visits.find(sent.id);
      if (visit == visits.end() || visit->second == Net::Session::Visiting)
        ++waiting;
      else if (visit->second == Net::Session::Failed) {
        ++failed;
        unreached += (unreached.empty() ? "" : ", ") + sent.name;
      }
    }
    if (s_sent.size() == 1) {
      const Sent &sent = s_sent[0];
      if (!sent.in_session && visits.find(sent.id) == visits.end())
        return "";
      return waiting ? "Sending it to " + sent.name + "..." : failed ? sent.name + " couldn't be reached." : "Sent to " + sent.name + ".";
    }
    const string count = to_string(s_sent.size()) + " devices";
    if (waiting)
      return "Sending it to " + count + "...";
    if (!failed)
      return "Sent to " + count + ".";
    return "Sent to " + to_string(s_sent.size() - failed) + " of " + count + ". Couldn't reach " + unreached + ".";
  }

  // As a song of the session, but kept apart until it's chosen
  static void ReceiveGift(const Fields &fields) {
    const string text = Value(fields, "midi");
    gsize length = 0;
    guchar *bytes = g_base64_decode(text.c_str(), &length);
    const string data(reinterpret_cast<const char *>(bytes), length);
    g_free(bytes);
    try {
      istringstream in(data);
      Midi::ReadFromStream(in);
    }
    catch (const exception &) {
      return;
    }
    Gift gift;
    gift.name = SafeName(Value(fields, "name"));
    gift.from = Value(fields, "from").substr(0, 60);
    gift.device = Value(fields, "device").substr(0, 60);
    string folder = string(g_get_user_cache_dir()) + "/linthesia/received";
    g_mkdir_with_parents(folder.c_str(), 0700);
    const string list = Value(fields, "list").substr(0, 60);
    const int64_t pos = Number(fields, "pos"), count = Number(fields, "count");
    if (!list.empty()) {
      if (count < 1 || count > MostSongs || pos < 1 || pos > count)
        return;
      // Each in a folder of its own: songs of a playlist may have the same name
      folder += "/" + Checksum(gift.from + "\n" + gift.device + "\n" + list) + "/" + to_string(pos);
      g_mkdir_with_parents(folder.c_str(), 0700);
    }
    gift.path = folder + "/" + gift.name;
    if (!g_file_set_contents(gift.path.c_str(), data.data(), data.size(), nullptr))
      return;

    if (!Value(fields, "key").empty()) {
      SheetJob::FileData files;
      const int64_t count = min<int64_t>(1000, Number(fields, "files"));
      for (int64_t i = 0; i < count; ++i) {
        gsize size = 0;
        guchar *file = g_base64_decode(Value(fields, ("data" + to_string(i)).c_str()).c_str(), &size);
        files[Value(fields, ("name" + to_string(i)).c_str())] = string(reinterpret_cast<const char *>(file), size);
        g_free(file);
      }
      gift.sheet = SheetJob::Keep(Value(fields, "key"), files);
    }
    if (!list.empty()) {
      const string key = gift.from + "\n" + gift.device + "\n" + list;
      // A few at once at most
      if (s_lists.size() > 3 && !s_lists.count(key))
        s_lists.clear();
      Gift &whole = s_lists[key];
      if (whole.paths.empty()) {
        whole = gift;
        whole.list = list;
      }
      whole.sheet = whole.sheet || gift.sheet;
      whole.paths.resize(static_cast<size_t>(count));
      whole.paths[static_cast<size_t>(pos - 1)] = gift.path;
      if (any_of(whole.paths.begin(), whole.paths.end(), [](const string &path) { return path.empty(); }))
        return;
      whole.path = whole.paths[0];
      gift = whole;
      s_lists.erase(key);
    }

    // A few at most, the last ones
    s_gifts.push_back(gift);
    while (s_gifts.size() > 5)
      s_gifts.pop_front();
  }

  bool PeekGift(Gift &gift) {
    if (s_gifts.empty())
      return false;
    gift = s_gifts.front();
    return true;
  }

  void DropGift() {
    if (!s_gifts.empty())
      s_gifts.pop_front();
  }

  string KeepGift() {
    Gift gift;
    string data;
    if (PeekGift(gift) && !gift.list.empty()) {
      const string name = Playlists::Check(gift.list).empty() ? gift.list : "Shared playlist";
      string first;
      for (const string &path : gift.paths) {
        string midi;
        if (!MyMusic::ReadMidi(path, midi))
          continue;
        gchar *base = g_path_get_basename(path.c_str());
        const string song = base;
        g_free(base);
        // A song that's already in the game's library is kept referenced there,
        // not copied into My Music. My Music itself is deduplicated by Add.
        string kept = FindIn(DataPaths::Music(), song, midi, 5);
        if (kept.empty()) {
          MyMusic::Result result;
          kept = MyMusic::Add(midi, song, MyMusic::Where(), result);
        }
        if (kept.empty())
          continue;
        Playlists::Add(name, kept);
        if (first.empty())
          first = kept;
      }
      if (!first.empty())
        DropGift();
      return first;
    }
    if (!PeekGift(gift) || !MyMusic::ReadMidi(gift.path, data))
      return "";
    DropGift();
    MyMusic::Result result;
    return MyMusic::Add(data, gift.name, MyMusic::Where(), result);
  }

  void Update() {
    Session().profile = OwnName();
    static Net::Session::Role s_role = Net::Session::Alone;
    static string s_host;
    const Net::Session::Role role = Session().GetRole();
    if (role != s_role || Session().HostId() != s_host) {
      s_role = role;
      s_host = Session().HostId();
      Reset();
      // Joining a remote session (Invite or VPN), this device plays the parts
      // itself by default, as the host's own output isn't nearby to be heard.
      // Still adjustable with Hear in the Network panel.
      if (role == Net::Session::Joined && Session().Remote())
        SetHears(true);
    }

    Net::Session::Message message;
    while (Session().Take(message)) {
      const Fields &fields = message.fields;
      // From anybody, in a session or not
      if (message.verb == "gift") {
        ReceiveGift(fields);
        continue;
      }
      if (role == Net::Session::Hosting) {
        if (message.verb == "joined") {
          s_parts.erase(message.from);
          s_players_told.clear();
          if (!s_checksum.empty())
            Session().TellMember(message.from, "song", SongFields());
          if (!s_sheet.empty())
            Session().TellMember(message.from, "sheet", s_sheet);
          if (s_clock.playing)
            Session().TellMember(message.from, "clock", ClockFields());
          if (s_jam.on)
            Session().TellMember(message.from, "jam", JamFields());
        } else if (message.verb == "part") {
          Player part;
          part.track_count = static_cast<size_t>(Number(fields, "count"));
          part.tracks = Tracks(Value(fields, "tracks"));
          part.part = Value(fields, "name");
          part.name = Value(fields, "player");
          part.playing = Number(fields, "playing") != 0;
          part.free_play = Number(fields, "free") != 0;
          s_parts[message.from] = part;
        } else if (message.verb == "left") {
          const bool free_play = Number(fields, "free") != 0;
          if (free_play ? s_own.free_play : s_own.playing)
            for (const Player &player : Others())
              if (player.id == message.from)
                Session().Notice(player.name + " left " + (free_play ? "Free Play." : "the song."));
        } else if (message.verb == "press") {
          ReadPresses(message.from, Value(fields, "keys"));
          // And to the others. Theirs own come back to them, and are left out.
          Session().TellAll("pressed", { { "from", message.from }, { "keys", Value(fields, "keys") } });
        } else if (message.verb == "score" && s_clock.run) {
          // By the name and color it has here
          Score score = ReadScore(fields, "");
          score.id = message.from;
          for (const Player &player : Others())
            if (player.id == message.from) {
              score.name = player.name;
              score.color = player.color;
            }
          if (score.total > 0)
            s_scores[score.id] = score;
        } else if (message.verb == "cue")
          // It may have been too late: not kept for the next song
          s_cued = AnyoneStarts() && IsOpen() && (!s_clock.playing || s_clock.over);
        else if (message.verb == "pause" && AnyoneStarts() && s_clock.playing) {
          s_pause_asked = true;
          s_pause = Number(fields, "paused") != 0;
          s_pause_by = message.from;
        }
      } else if (role == Net::Session::Joined) {
        if (message.verb == "song")
          Receive(fields);
        else if (message.verb == "sheet")
          ReceiveSheet(fields);
        else if (message.verb == "pressed")
          ReadPresses(Value(fields, "from"), Value(fields, "keys"));
        else if (message.verb == "scores") {
          const int64_t count = min<int64_t>(64, Number(fields, "scores"));
          for (int64_t i = 0; i < count; ++i) {
            const Score score = ReadScore(fields, to_string(i));
            // Its own is known better here
            if (!score.id.empty() && score.id != MyId())
              s_scores[score.id] = score;
          }
        }
        else if (message.verb == "players")
          ReadPlayers(fields);
        else if (message.verb == "jam")
          ReadJam(fields);
        else if (message.verb == "clock") {
          s_clock.playing = Number(fields, "playing") != 0;
          s_clock.paused = Number(fields, "paused") != 0;
          s_clock.over = Number(fields, "over") != 0;
          s_clock.at = Number(fields, "at");
          s_clock.base = Number(fields, "base");
          s_clock.speed = static_cast<int>(max<int64_t>(0, min<int64_t>(400, Number(fields, "speed"))));
          const int run = static_cast<int>(Number(fields, "run"));
          if (run != s_clock.run)
            ForgetScores();
          s_clock.run = run;
          s_clock.by = Value(fields, "by");
          s_clock.by_name = Value(fields, "byname");
          s_clock.beats = static_cast<int>(max<int64_t>(0, min<int64_t>(16, Number(fields, "beats"))));
          s_clock.beat = max<int64_t>(0, min<int64_t>(10 * G_USEC_PER_SEC, Number(fields, "beat")));
          s_clock.from = Number(fields, "from");
          s_clock.to = Number(fields, "to");
        }
      }
    }
    if (role == Net::Session::Hosting)
      TellPlayers();
    if (role != Net::Session::Alone) {
      TellPresses();
      TellScores();
    }

    // Back in, the host has forgotten it
    if (role == Net::Session::Joined && !Session().Connected())
      s_part_told = "";
  }

  bool HasSong() { return s_song_pending; }

  bool TakeSong(string &path) {
    if (!s_song_pending)
      return false;
    s_song_pending = false;
    path = s_path;
    return true;
  }

  bool IsShared(const string &path) { return !s_path.empty() && path == s_path; }

  bool IsPlaying(const string &path) {
    // Without the clock, it wouldn't know where to start
    return Following() && s_clock.playing && !s_song_pending && IsShared(path) && Session().ClockKnown();
  }

  bool TakeStart(const string &path) {
    if (!IsPlaying(path) || s_started == s_clock.run)
      return false;
    s_started = s_clock.run;
    return true;
  }

  bool IsOver() { return s_clock.over; }
  bool IsPaused() { return s_clock.paused; }
  bool SongPaused() { return Session().Active() && s_clock.playing && s_clock.paused; }
  int Speed() { return s_clock.speed; }
  bool ClockKnown() { return Session().ClockKnown(); }
  int Run() { return s_clock.run; }

  int64_t Position() {
    if (s_clock.paused)
      return s_clock.base;
    return s_clock.base + max<int64_t>(0, Session().HostNow() - s_clock.at) * s_clock.speed / 100;
  }

  void SetPart(const set<size_t> &tracks, size_t track_count, const string &name, bool playing, bool free_play) {
    s_own.tracks = tracks;
    s_own.track_count = track_count;
    s_own.part = name;
    s_own.playing = playing;
    s_own.free_play = free_play;
    if (!Following() || !Session().Connected())
      return;
    const Fields fields = { { "tracks", List(tracks) }, { "count", to_string(track_count) },
                            { "name", name }, { "player", OwnName() }, { "playing", playing ? "1" : "0" },
                            { "free", free_play ? "1" : "0" } };
    const string told = Net::Line("part", fields);
    if (told == s_part_told)
      return;
    s_part_told = told;
    Session().TellHost("part", fields);
  }

  void ClearPart() { SetPart({}, 0, "", false); }

  void Left(bool free_play) {
    if (Following() && Session().Connected())
      Session().TellHost("left", { { "free", free_play ? "1" : "0" } });
  }

  void SetRoles(const map<string, int> &roles) {
    if (Hosting() || Following())
      s_roles = roles;
  }

  map<string, int> Roles() { return s_roles; }

  bool IsHeardHere(size_t track, size_t track_count) {
    // The host's device plays them for all, unless they're wanted here too
    if (Following() && !Hears())
      return false;
    // Split into hands there but not here, its tracks are others
    for (const Player &player : Others())
      if (!player.away && player.playing && player.track_count == track_count && player.tracks.count(track))
        return false;
    return true;
  }
}
