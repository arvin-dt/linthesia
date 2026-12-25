// Playing together: the game as the guest of a host, and as the host of a
// guest. The other one is only a session here, over the loopback.

#include "harness.h"
#include <sstream>
#include "Ensemble.h"
#include "PlayingState.h"
#include "Session.h"
#include "SongLibState.h"
#include "SheetPages.h"
#include "SheetView.h"
#include "MyMusic.h"
#include "Playlists.h"
#include "SharePanel.h"
#include "Progress.h"
#include "ProgressState.h"
#include "StatsState.h"

#include <sqlite3.h>
#include "TrackSelectionState.h"
#include "FreePlayState.h"

#include <glib.h>

typedef Net::Session::Fields Fields;
typedef Net::Session::Message Message;

static vector<Message> s_told;

static void Step(Net::Session &other) {
  Net::Local().peers.clear();
  other.Update();
  Net::LocalSession().Update();
  Ensemble::Update();
  Frame();
  Message message;
  while (other.Take(message))
    s_told.push_back(message);
  g_usleep(3000);
}

template <typename Condition>
static bool Until(Net::Session &other, Condition done, double seconds = 4) {
  const int64_t end = g_get_monotonic_time() + static_cast<int64_t>(seconds * G_USEC_PER_SEC);
  while (g_get_monotonic_time() < end) {
    Step(other);
    if (done())
      return true;
  }
  return false;
}

static void For(Net::Session &other, double seconds) { Until(other, [] { return false; }, seconds); }

// The last of them, or nothing
static Fields Told(const string &verb) {
  for (size_t i = s_told.size(); i > 0; --i)
    if (s_told[i - 1].verb == verb)
      return s_told[i - 1].fields;
  return Fields();
}

static string Contents(const string &path) {
  ifstream in(path, ios::binary);
  return string(istreambuf_iterator<char>(in), istreambuf_iterator<char>());
}

static Fields SongOf(const string &path, const string &name) {
  const string data = Contents(path);
  gchar *text = g_base64_encode(reinterpret_cast<const guchar *>(data.data()), data.size());
  const Fields fields = { { "name", name }, { "midi", text } };
  g_free(text);
  return fields;
}

static Fields ClockAt(int64_t at, int64_t base, int run, bool playing = true, bool paused = false,
                      int speed = 100, bool over = false) {
  return { { "playing", playing ? "1" : "0" }, { "paused", paused ? "1" : "0" }, { "over", over ? "1" : "0" },
           { "at", to_string(at) }, { "base", to_string(base) }, { "speed", to_string(speed) },
           { "run", to_string(run) } };
}

// As a host tells them: itself, somebody else, and this one last
static Fields Players(const string &part, const string &tracks, bool anyone, bool open) {
  const string of = to_string(dynamic_cast<TrackSelectionState *>(state_manager->m_current_state)->m_state.midi->Tracks().size());
  return { { "anyone", anyone ? "1" : "0" }, { "open", open ? "1" : "0" }, { "players", "3" },
           { "id0", "host" }, { "name0", "studio-mac" }, { "part0", part }, { "tracks0", tracks }, { "of0", of }, { "color0", "0" },
           { "id1", "kim" }, { "name1", "Kim's tablet" }, { "part1", "listens" }, { "of1", of }, { "color1", "2" },
           { "id2", Net::DeviceId() }, { "name2", "me" }, { "part2", "" }, { "of2", "0" }, { "color2", "1" } };
}

static string SongLibName(const string &path) { return path.substr(path.find_last_of('/') + 1); }

static void Choose(Track::Mode first, Track::Mode second) {
  TrackSelectionState *song = Is<TrackSelectionState>();
  REQUIRE(song && song->m_track_tiles.size() == 2);
  song->m_track_tiles[0].SetMode(first);
  song->m_track_tiles[1].SetMode(second);
}

static int64_t Where() { return Is<PlayingState>()->m_state.midi->GetSongPositionInMicroseconds(); }

// Of a frame or so
static bool Near(int64_t a, int64_t b, int64_t by = 60000) {
  if (llabs(a - b) <= by)
    return true;
  printf("    %lld ms apart\n", static_cast<long long>((a - b) / 1000));
  return false;
}


static void TestGuest() {
  Net::Session host;
  if (!host.Listen())
    Skip("no TCP on the loopback");
  Net::Peer peer;
  peer.id = "host";
  peer.name = "studio-mac";
  peer.address = "127.0.0.1";
  peer.port = host.Port();

  Start(new SongLibState(NewState()));
  Net::Session &session = Net::LocalSession();
  // On, but without looking for real ones
  UserSetting::Set(NETWORK_KEY, "on");
  REQUIRE(session.Join(peer));
  REQUIRE(Until(host, [&] { return session.Connected() && session.ClockKnown() && !host.Members().empty(); }));

  // Junk isn't opened, and a name can't lead elsewhere
  host.TellAll("song", { { "name", "x.mid" }, { "midi", "bm90IGEgc29uZw==" } });
  For(host, 0.1);
  CHECK(Is<SongLibState>());
  host.TellAll("song", SongOf(Song(Clementi), "../../evil.mid"));
  REQUIRE(Until(host, [] { return Is<TrackSelectionState>(); }));
  const string path = Is<TrackSelectionState>()->m_state.song_path;
  CHECK(path.find("..") != string::npos ? path.find("/..") == string::npos : true);
  CHECK(path.find("/linthesia/shared/") != string::npos);
  CHECK(Contents(path) == Contents(Song(Clementi)));

  // The same again, as when it reconnects: stays
  GameState *before = state_manager->m_current_state;
  host.TellAll("song", SongOf(Song(Clementi), "../../evil.mid"));
  For(host, 0.1);
  CHECK(state_manager->m_current_state == before);

  // Who plays what: what's chosen here is told, and the others' shown
  LeaveMouse();
  Choose(Track::ModeYouPlay, Track::ModePlayedAutomatically);
  host.TellAll("players", Players("right hand", to_string(Is<TrackSelectionState>()->m_track_tiles[1].GetTrackId()), false, true));
  For(host, 0.2);
  TrackSelectionState *song = Is<TrackSelectionState>();
  CHECK(song->m_together_row && song->m_anyone_button.w == 0);
  CHECK_SAME(Told("part")["name"], "left hand");
  CHECK_SAME(Told("part")["playing"], "0");
  CHECK_SAME(song->TogetherWho(), "studio-mac starts the song for all. Choose what you play.");
  CHECK_SAME(song->TogetherParts(), "You: left hand  \u00B7  studio-mac: right hand  \u00B7  Kim's tablet: listens");
  const vector<Ensemble::Player> right = Ensemble::PlayersOf(song->m_track_tiles[1].GetTrackId(), song->m_state.midi->Tracks().size());
  CHECK(right.size() == 1 && right[0].name == "studio-mac" && right[0].color == 0);
  const vector<Ensemble::Player> left = Ensemble::PlayersOf(song->m_track_tiles[0].GetTrackId(), song->m_state.midi->Tracks().size());
  CHECK(left.size() == 1 && left[0].name == "You" && left[0].color == 1);
  Screenshot("together-guest-song");

  // The tracks say what comes of it
  CHECK_SAME(song->m_track_tiles[0].Effect(), "You play it");
  CHECK_SAME(song->m_track_tiles[1].Effect(), "studio-mac plays it");
  Choose(Track::ModeLearning, Track::ModeYouPlay);
  For(host, 0.1);
  CHECK_SAME(song->m_track_tiles[0].Effect(), "You play it: Learning is off here");
  // Not chosen there, nor for all of them
  Click(song->m_apply_all[Track::ModeLearning]);
  CHECK(song->m_track_tiles[1].GetMode() == Track::ModeYouPlay);
  LeaveMouse();
  Screenshot("together-no-learning");
  CHECK_SAME(song->m_track_tiles[1].Effect(), "You and studio-mac play it");
  Choose(Track::ModePlayedAutomatically, Track::ModePlayedAutomatically);
  For(host, 0.1);
  CHECK_SAME(song->m_track_tiles[0].Effect(), "By itself, from the host's device");
  Choose(Track::ModeYouPlay, Track::ModePlayedAutomatically);

  // The others are seen and heard only if it's wanted, after a warning
  NetworkPanel &panel = song->m_network;
  CHECK(!Ensemble::Sees() && !Ensemble::Hears());
  Click(panel.m_button);
  REQUIRE(panel.IsOpen());
  Frame();
  LeaveMouse();
  Screenshot("together-options");
  Click(panel.m_hear_on);
  CHECK(panel.m_asking == NetworkPanel::ToHear && !Ensemble::Hears());
  LeaveMouse();
  Screenshot("together-warning-hear");
  Click(panel.m_cancel);
  CHECK(panel.m_asking == NetworkPanel::Nothing && !Ensemble::Hears());
  Click(panel.m_see_on);
  CHECK(!Ensemble::Sees());
  LeaveMouse();
  Screenshot("together-warning-see");
  Click(panel.m_turn_on);
  CHECK(Ensemble::Sees() && !Ensemble::Hears());
  Click(panel.m_hear_on);
  Click(panel.m_turn_on);
  CHECK(Ensemble::Hears());
  Click(panel.m_wrong_on);
  CHECK(Ensemble::HearsWrong());
  LeaveMouse();
  Screenshot("together-options-all");
  Click(panel.m_wrong_off);
  CHECK(!Ensemble::HearsWrong());
  Click(panel.m_hear_off);
  CHECK(!Ensemble::Hears() && Ensemble::Sees());
  Click(panel.m_wrong_on);
  CHECK(!Ensemble::HearsWrong());
  Press(KeyEscape);
  CHECK(!panel.IsOpen());

  // Its sheet music comes along, only as what it is
  const string key = SheetJob::Key(SheetView::ScoreOf(*song->m_state.midi, song->m_state.track_properties));
  const string sheets = string(g_get_user_cache_dir()) + "/linthesia/sheets";
  CHECK(!song->m_sheet_bundled);
  Fields sheet = { { "key", "../../" + key }, { "files", "2" }, { "name0", "measures.mpos" }, { "data0", "PHNjb3JlLz4=" },
                   { "name1", "page-1.png" }, { "data1", "UE5H" } };
  host.TellAll("sheet", sheet);
  sheet["key"] = key;
  sheet["name1"] = "../page-1.png";
  host.TellAll("sheet", sheet);
  For(host, 0.2);
  CHECK(!g_file_test(sheets.c_str(), G_FILE_TEST_EXISTS));
  CHECK(!song->m_sheet_bundled);
  sheet["name1"] = "page-1.png";
  host.TellAll("sheet", sheet);
  For(host, 0.2);
  CHECK(song->m_sheet_bundled);
  CHECK_SAME(Contents(sheets + "/" + key + "/page-1.png"), "PNG");
  Choose(Track::ModeYouPlay, Track::ModePlayedAutomatically);

  // And the song can be kept
  REQUIRE(song->m_keep_button.w > 0);
  CHECK(!song->m_song_kept);
  Click(song->m_keep_button);
  CHECK(song->m_song_kept);
  CHECK_SAME(song->m_tooltip, "Kept in My Music.");
  CHECK(Contents(MyMusic::Where() + "/" + SongLibName(path)) == Contents(Song(Clementi)));
  LeaveMouse();
  Screenshot("together-kept");

  Choose(Track::ModeYouPlay, Track::ModeYouPlay);
  For(host, 0.1);
  CHECK_SAME(song->TogetherParts(), "You: both hands  \u00B7  studio-mac: right hand  \u00B7  Kim's tablet: listens");
  CHECK(Ensemble::PlayersOf(song->m_track_tiles[1].GetTrackId(), song->m_state.midi->Tracks().size()).size() == 2);
  Screenshot("together-shared");
  Choose(Track::ModeYouPlay, Track::ModePlayedAutomatically);

  // It starts it for all only if the host lets it, and then the host does
  CHECK(!Ensemble::CanCue(path));
  host.TellAll("players", Players("right hand", "", true, false));
  For(host, 0.1);
  CHECK(!Ensemble::CanCue(path));
  host.TellAll("players", Players("right hand", "", true, true));
  For(host, 0.1);
  CHECK(Ensemble::CanCue(path));
  Click(song->m_continue_button);
  LeaveMouse();
  For(host, 0.1);
  CHECK(any_of(s_told.begin(), s_told.end(), [](const Message &m) { return m.verb == "cue"; }));
  CHECK(Is<TrackSelectionState>());

  // The host starts it in a moment: waits there for that
  const int64_t base = -5500000, at = host.HostNow() + 2000000;
  host.TellAll("clock", ClockAt(at, base, 7));
  REQUIRE(Until(host, [] { return Is<PlayingState>(); }));
  PlayingState *playing = Is<PlayingState>();
  CHECK(playing->m_together == PlayingState::Guest);
  const int64_t first = Where();
  CHECK(host.HostNow() < at);
  For(host, 0.1);
  CHECK(Near(Where(), first, 10));

  // Counted in, a bar of four, in the song's time
  const int64_t first_note = playing->m_state.midi->GetDeadAirStartOffsetMicroseconds();
  CHECK(playing->m_count_beats == 4 && playing->countInBeat() == 0);
  host.TellAll("clock", ClockAt(host.HostNow(), first_note - 4 * playing->m_count_length - 400000, 7));
  string counted;
  Until(host, [&] {
    const string beat = to_string(playing->countInBeat());
    if (counted.empty() || counted.substr(counted.size() - 1) != beat) {
      counted += beat;
      if (beat == "3")
        Screenshot("together-count");
    }
    return Where() > first_note + 50000;
  });
  CHECK_SAME(counted, "012340");

  // It goes by the host's clock, over the notes and without waiting for keys
  const int64_t near_notes = 1500000;
  host.TellAll("clock", ClockAt(host.HostNow(), near_notes, 7));
  const int64_t from = host.HostNow();
  For(host, 1.5);
  CHECK(Near(Where(), near_notes + host.HostNow() - from));
  CHECK(!Told("part").empty());
  Screenshot("together-guest");

  // Jumps, speed and pauses too
  host.TellAll("clock", ClockAt(host.HostNow(), 20000000, 7, true, false, 50));
  const int64_t slow = host.HostNow();
  For(host, 0.8);
  CHECK(Near(Where(), 20000000 + (host.HostNow() - slow) / 2));
  host.TellAll("clock", ClockAt(0, 21000000, 7, true, true));
  For(host, 0.2);
  CHECK(playing->m_paused);
  const int64_t paused = Where();
  For(host, 0.2);
  CHECK(Where() == paused);
  Screenshot("together-paused");

  // What's the host's doesn't do anything here, and isn't offered
  const int zoomed = Ensemble::Speed();
  for (const GameKey key : { KeyLeft, KeyRight, KeyForward, KeyBackward, KeyRestart })
    Press(key);
  For(host, 0.1);
  CHECK(playing->m_state.song_speed == zoomed && Where() == paused);
  state_manager->KeyPress(KeyBindings);
  Frame();
  CHECK(playing->m_bindings_shown);
  Screenshot("together-keys-guest");
  Press(KeyEscape);
  CHECK(!playing->m_bindings_shown);

  // The keys of the others: seen while held, and a moment longer
  host.TellAll("clock", ClockAt(host.HostNow(), 21000000, 7));
  For(host, 0.1);
  host.TellAll("pressed", { { "from", "kim" }, { "keys", "60 80 0 1;64 64 0 0;300 1 0 1;x" } });
  For(host, 0.1);
  CHECK(playing->m_other_keys.size() == 2);
  CHECK(playing->m_other_keys[make_pair(string("kim"), 60)].hit);
  CHECK(!playing->m_other_keys[make_pair(string("kim"), 64)].hit);
  CHECK(playing->m_other_due.empty() && playing->m_other_sounding.empty());
  host.TellAll("pressed", { { "from", "host" }, { "keys", "72 80 0 1" } });
  host.TellAll("scores", { { "scores", "1" }, { "id0", "host" }, { "name0", "studio-mac" }, { "part0", "right hand" },
                           { "color0", "0" }, { "hits0", "23" }, { "played0", "25" }, { "total0", "454" },
                           { "wrong0", "2" }, { "streak0", "17" }, { "points0", "2300" } });
  For(host, 0.05);
  Screenshot("together-seen");
  host.TellAll("pressed", { { "from", "kim" }, { "keys", "60 0 0 0;64 0 0 0" } });
  For(host, 0.4);
  CHECK(playing->m_other_keys.size() == 1);

  // Heard, if it's wanted: always as long after they played it, where the
  // song is here then, however late it came
  Ensemble::SetHears(true);
  const int64_t now = Where();
  // Enough ahead that neither is due yet once the message actually makes
  // it over the loopback socket, which can take more than one Step()
  const int64_t due1 = 200000, due2 = 280000;
  host.TellAll("pressed", { { "from", "kim" }, { "keys", STRING("62 80 0 1 " << now + due1 << ";62 0 0 0 " << now + due2) } });
  Until(host, [&] { return !playing->m_other_due.empty() || !playing->m_other_sounding.empty(); }, 0.5);
  CHECK(playing->m_other_sounding.empty() && playing->m_other_due.size() == 2);
  Until(host, [&] { return !playing->m_other_sounding.empty(); }, 0.5);
  CHECK(Near(Where(), now + due1 + PlayingState::HearBehind, 25000));
  Until(host, [&] { return playing->m_other_sounding.empty(); }, 0.5);
  CHECK(Near(Where(), now + due2 + PlayingState::HearBehind, 25000));
  // A wrong key isn't heard, unless it's wanted, and long overdue ones are left out
  host.TellAll("pressed", { { "from", "kim" }, { "keys", STRING("63 80 0 0 " << Where() << ";64 80 0 1 " << Where() - 2000000) } });
  For(host, 0.1);
  CHECK(playing->m_other_sounding.empty() && playing->m_other_due.empty());
  Ensemble::SetHearsWrong(true);
  host.TellAll("pressed", { { "from", "kim" }, { "keys", STRING("63 80 2 0 " << Where()) } });
  For(host, 0.1);
  CHECK(playing->m_other_sounding.size() == 1 && playing->m_other_sounding.begin()->second == 2);
  host.TellAll("pressed", { { "from", "kim" }, { "keys", STRING("63 0 2 0 " << Where()) } });
  For(host, 0.1);
  CHECK(playing->m_other_sounding.empty());
  Ensemble::SetHearsWrong(false);
  // Nor when it's paused
  host.TellAll("pressed", { { "from", "kim" }, { "keys", STRING("65 80 0 1 " << Where() + 300000) } });
  For(host, 0.02);
  Fields paused_now = ClockAt(0, Where(), 7, true, true);
  host.TellAll("clock", paused_now);
  For(host, 0.1);
  CHECK(playing->m_paused && playing->m_other_due.empty());
  host.TellAll("clock", ClockAt(host.HostNow(), Where(), 7));
  For(host, 0.1);
  Ensemble::SetHears(false);

  // Its own are told, those of the song and others
  s_told.clear();
  playing->HandleNote(MidiEvent::Build(MidiEventSimple(0x90, 30, 70)));
  playing->HandleNote(MidiEvent::Build(MidiEventSimple(0x80, 30, 0)));
  For(host, 0.4);
  const string keys = Told("press")["keys"];
  // A wrong one on the channel of the part played here, as it would sound
  const string wrong = STRING("30 64 " << playing->partChannel() << " 0 ");
  CHECK(keys.compare(0, wrong.size(), wrong) == 0 && keys.find(";30 0 0 0 ") != string::npos);
  CHECK_SAME(Told("score")["wrong"], "1");
  CHECK_SAME(Told("score")["part"], "left hand");

  // Anyone may pause it for all, if the host lets them: it's asked, and
  // the host's answer is what counts
  Fields by = ClockAt(host.HostNow(), 21000000, 7);
  host.TellAll("clock", by);
  Fields anyone = { { "anyone", "1" }, { "open", "0" }, { "players", "0" } };
  host.TellAll("players", anyone);
  For(host, 0.1);
  Press(KeySpace);
  For(host, 0.1);
  CHECK_SAME(Told("pause")["paused"], "1");
  CHECK(!playing->m_paused);
  by["paused"] = "1";
  const int64_t stopped = Where();
  by["base"] = to_string(stopped);
  by["by"] = "kim";
  by["byname"] = "Kim";
  host.TellAll("clock", by);
  For(host, 0.1);
  CHECK(playing->m_paused);
  CHECK_SAME(Ensemble::PausedBy(), "Kim");
  CHECK(Ensemble::SongPaused());
  Screenshot("together-paused");
  by["by"] = Net::DeviceId();
  host.TellAll("clock", by);
  For(host, 0.1);
  CHECK_SAME(Ensemble::PausedBy(), "you");
  Press(KeySpace);
  For(host, 0.1);
  CHECK_SAME(Told("pause")["paused"], "0");
  CHECK(playing->m_paused);

  // It's counted in, where it was
  Fields go = ClockAt(host.HostNow() + 900000, stopped, 7);
  go["beats"] = "4";
  go["beat"] = "200000";
  host.TellAll("clock", go);
  string again;
  Until(host, [&] {
    const string beat = to_string(playing->countInBeat());
    if (again.empty() || again.substr(again.size() - 1) != beat) {
      again += beat;
      if (beat == "2")
        CHECK(Near(Where(), stopped, 100000));
    }
    return Where() > stopped + 200000;
  });
  CHECK_SAME(again.substr(again.find('1') == string::npos ? 0 : again.find('1')), "12340");
  anyone["anyone"] = "0";
  host.TellAll("players", anyone);
  For(host, 0.1);
  s_told.clear();

  // The host's section is shown here
  Fields with_section = ClockAt(host.HostNow(), Where(), 7);
  with_section["from"] = "30000000";
  with_section["to"] = "40000000";
  host.TellAll("clock", with_section);
  For(host, 0.1);
  microseconds_t shown_from = 0, shown_to = 0;
  CHECK(playing->shownSection(shown_from, shown_to) && shown_from == 30000000 && shown_to == 40000000);
  CHECK(!playing->m_state.section.active);
  Screenshot("together-guest-section");
  with_section["from"] = with_section["to"] = "0";
  host.TellAll("clock", with_section);
  For(host, 0.1);

  // Its own pause leaves it behind, and then it catches up
  host.TellAll("clock", ClockAt(host.HostNow(), 21000000, 7));
  const int64_t on = host.HostNow();
  For(host, 0.2);
  CHECK(!playing->m_paused);
  Press(KeySpace);
  CHECK(playing->m_paused);
  For(host, 0.8);
  CHECK(Told("pause").empty());
  Press(KeySpace);
  For(host, 0.2);
  CHECK(Near(Where(), 21000000 + host.HostNow() - on));

  // The host left it: back to the song, and not in again by itself
  host.TellAll("clock", ClockAt(0, 0, 7, false));
  CHECK(Until(host, [] { return Is<TrackSelectionState>(); }));
  For(host, 0.2);
  CHECK(Is<TrackSelectionState>());

  // A part goes on to the next song: here, only listening to the right hand
  Choose(Track::ModeYouPlay, Track::ModePlayedAutomatically);
  Is<TrackSelectionState>()->KeepTracks();
  const TrackStore::Roles roles = TrackStore::RolesOf(*Is<TrackSelectionState>()->m_state.midi,
                                                      Is<TrackSelectionState>()->m_state.track_properties);
  CHECK(roles.at("right") == Track::ModePlayedAutomatically && roles.at("left") == Track::ModeYouPlay);

  // One that comes with the game needn't be kept
  host.TellAll("song", SongOf(Song(Clementi), "Clementi_Opus_36_no_1_First_Movement.mid"));
  CHECK(Until(host, [&] { return Is<TrackSelectionState>() && Is<TrackSelectionState>()->m_state.song_path != path; }));
  For(host, 0.1);
  CHECK(Ensemble::IsSongOfGame());
  CHECK(Is<TrackSelectionState>()->m_keep_button.w == 0);
  // The new song, never chosen for here, has the same part
  {
    TrackSelectionState *next = Is<TrackSelectionState>();
    REQUIRE(next->m_track_tiles.size() == 2);
    CHECK(next->m_track_tiles[0].GetMode() == Track::ModeYouPlay);
    CHECK(next->m_track_tiles[1].GetMode() == Track::ModePlayedAutomatically);
  }

  // To its end, which the host may be at a little before. All see how it went.
  Choose(Track::ModeYouPlay, Track::ModePlayedAutomatically);
  host.TellAll("clock", ClockAt(host.HostNow(), base, 9));
  REQUIRE(Until(host, [] { return Is<PlayingState>(); }));
  const Midi &midi = *Is<PlayingState>()->m_state.midi;
  const int64_t end = midi.GetDeadAirStartOffsetMicroseconds() + midi.GetSongLengthInMicroseconds() + 600000;
  host.TellAll("clock", ClockAt(host.HostNow(), end, 9));
  For(host, 0.1);
  host.TellAll("scores", { { "scores", "2" }, { "id0", "host" }, { "name0", "studio-mac" }, { "part0", "right hand" },
                           { "color0", "0" }, { "hits0", "431" }, { "played0", "454" }, { "total0", "454" },
                           { "wrong0", "12" }, { "streak0", "120" }, { "points0", "98200" }, { "over0", "1" },
                           { "id1", "kim" }, { "name1", "Kim" }, { "part1", "left hand" }, { "color1", "2" },
                           { "hits1", "180" }, { "played1", "212" }, { "total1", "212" }, { "wrong1", "9" },
                           { "streak1", "41" }, { "points1", "31700" }, { "over1", "1" } });
  host.TellAll("clock", ClockAt(host.HostNow(), end, 9, false, false, 100, true));
  REQUIRE(Until(host, [] { return Is<StatsState>(); }));
  For(host, 0.4);
  StatsState *stats = Is<StatsState>();
  CHECK(stats->m_everyone && stats->m_scores.size() == 3);
  CHECK_SAME(stats->m_scores[0].name, "You");
  CHECK_SAME(Told("score")["over"], "1");
  LeaveMouse();
  Screenshot("together-results");
  Click(stats->m_yours_button);
  CHECK(!stats->m_everyone);
  LeaveMouse();
  Screenshot("together-results-yours");

  // Again: only practice here, unless it may start it for all, which asks
  s_told.clear();
  host.TellAll("players", { { "anyone", "1" }, { "open", "1" }, { "players", "0" } });
  For(host, 0.1);
  CHECK(Ensemble::CanCue(Is<StatsState>()->m_state.song_path));
  Click(stats->m_continue_button);
  For(host, 0.1);
  CHECK(Is<StatsState>());
  CHECK(any_of(s_told.begin(), s_told.end(), [](const Message &m) { return m.verb == "cue"; }));
  host.TellAll("players", { { "anyone", "0" }, { "open", "1" }, { "players", "0" } });
  For(host, 0.1);

  // The host starts it again: from here too
  host.TellAll("clock", ClockAt(host.HostNow() + 500000, base, 10));
  CHECK(Until(host, [] { return Is<PlayingState>(); }));
  CHECK(Ensemble::Scores().size() <= 1);
  host.TellAll("clock", ClockAt(0, 0, 10, false));
  REQUIRE(Until(host, [] { return Is<TrackSelectionState>(); }));

  // Once more, and the session ends in the middle: it goes on alone
  host.TellAll("clock", ClockAt(host.HostNow(), base, 11));
  CHECK(Until(host, [] { return Is<PlayingState>(); }));
  host.Leave();
  CHECK(Until(host, [&] { return !session.Active(); }));
  For(host, 0.1);
  REQUIRE(Is<PlayingState>());
  CHECK(Is<PlayingState>()->m_together == PlayingState::Solo);
}

static void TestHost() {
  Net::Session &session = Net::LocalSession();
  REQUIRE(session.Listen());
  SharedState state = NewState();
  SongLibState::UseSong(state, new Midi(Midi::ReadFromFile(Song(Clementi))), Song(Clementi));
  Start(new TrackSelectionState(state));

  // The guest test left the pages of this song in the cache
  const string key = SheetJob::Key(SheetView::ScoreOf(*Is<TrackSelectionState>()->m_state.midi,
                                                      Is<TrackSelectionState>()->m_state.track_properties));
  REQUIRE(SheetJob::Kept(key).size() == 2);

  Net::Session guest;
  Net::Peer peer;
  peer.id = "game";
  peer.address = "127.0.0.1";
  peer.port = session.Port();
  s_told.clear();
  // Another device than this one, though it's in the same process
  Net::Local().id = "guest";
  REQUIRE(guest.Join(peer));

  // It has the song as soon as it's in
  REQUIRE(Until(guest, [] { return !Told("song").empty(); }));
  Net::Local().id = "";
  CHECK(Told("song") == SongOf(Song(Clementi), "Clementi_Opus_36_no_1_First_Movement.mid"));
  CHECK(Until(guest, [&] { return guest.ClockKnown(); }));

  // And its sheet music
  CHECK(Until(guest, [] { return !Told("sheet").empty(); }));
  CHECK_SAME(Told("sheet")["key"], key);
  CHECK_SAME(Told("sheet")["name1"], "page-1.png");
  CHECK_SAME(Told("sheet")["data1"], "UE5H");
  LeaveMouse();
  Screenshot("together-host-song");

  // Those that joined may start it too, if it's switched on
  TrackSelectionState *song = Is<TrackSelectionState>();
  CHECK(song->m_together_row && song->m_anyone_button.w > 0);
  CHECK_SAME(Told("players")["anyone"], "0");
  CHECK_SAME(Told("players")["open"], "1");
  guest.TellHost("cue", {});
  For(guest, 0.2);
  CHECK(Is<TrackSelectionState>());
  Click(song->m_anyone_button);
  LeaveMouse();
  For(guest, 0.1);
  CHECK_SAME(Told("players")["anyone"], "1");
  Screenshot("together-host-anyone");

  guest.TellHost("cue", {});
  REQUIRE(Until(guest, [] { return Is<PlayingState>() && Told("clock")["playing"] == "1"; }));
  PlayingState *playing = Is<PlayingState>();
  CHECK(playing->m_together == PlayingState::Host);
  // In a while, for the others to open it
  // Named by the profile, and by the device too if both have the same
  const string device = Ensemble::Others()[0].name;
  guest.TellHost("part", { { "player", "Kim" } });
  For(guest, 0.1);
  CHECK_SAME(Ensemble::Others()[0].name, "Kim");
  guest.TellHost("part", { { "player", Told("players")["name0"] + "" } });
  For(guest, 0.1);
  CHECK_SAME(Ensemble::Others()[0].name, Told("players")["name0"] == device ? device : Told("players")["name0"] + " (" + device + ")");

  // Too late, and not kept for later
  guest.TellHost("cue", {});
  const int64_t start = atoll(Told("clock")["at"].c_str()), base = atoll(Told("clock")["base"].c_str());
  CHECK(start - guest.HostNow() > 1000000);
  CHECK(Where() == base);
  Screenshot("together-host");
  For(guest, 2.6);
  CHECK(Near(Where(), base + guest.HostNow() - start));

  // What a guest plays goes to all, and how it does
  guest.TellHost("press", { { "keys", "67 80 0 1" } });
  guest.TellHost("score", { { "part", "right hand" }, { "hits", "4" }, { "played", "5" }, { "total", "454" } });
  For(guest, 0.5);
  CHECK_SAME(Told("pressed")["keys"], "67 80 0 1");
  CHECK_SAME(Told("pressed")["from"], "guest");
  CHECK(any_of(s_told.begin(), s_told.end(), [](const Message &m) {
    return m.verb == "scores" && m.fields.at("scores") == "2"; }));
  CHECK(Ensemble::Scores().size() == 2 && Ensemble::Scores()[1].hits == 4);

  // What another plays isn't played here too
  const size_t count = playing->m_state.track_properties.size();
  CHECK(Ensemble::IsHeardHere(1, count));
  guest.TellHost("part", { { "tracks", "1" }, { "count", to_string(count) }, { "playing", "1" } });
  For(guest, 0.1);
  CHECK(!Ensemble::IsHeardHere(1, count));
  CHECK(Ensemble::IsHeardHere(0, count));

  // Its pause, speed and jumps are told
  Press(KeySpace);
  For(guest, 0.1);
  CHECK_SAME(Told("clock")["paused"], "1");
  CHECK(atoll(Told("clock")["base"].c_str()) == Where());
  CHECK_SAME(Ensemble::PausedBy(), "you");
  Press(KeySpace);
  For(guest, 0.1);
  CHECK_SAME(Told("clock")["paused"], "0");

  // A guest shows the host's section, and has none of its own
  int64_t from = 0, to = 0;
  CHECK(!Ensemble::Section(from, to));

  // The guest's too, as it may here. From inside of the song, it's counted
  // in again. (At its beginning that's done anyway.)
  playing->seekTo(20000000);
  For(guest, 0.5);
  guest.TellHost("pause", { { "paused", "1" } });
  For(guest, 0.2);
  CHECK(playing->m_paused);
  CHECK_SAME(Told("clock")["paused"], "1");
  CHECK(Ensemble::PausedBy() == Ensemble::Others()[0].name);
  Screenshot("together-paused-by");
  const int64_t held = Where();
  guest.TellHost("pause", { { "paused", "0" } });
  For(guest, 0.5);
  CHECK(!playing->m_paused);
  CHECK(atoi(Told("clock")["beats"].c_str()) >= 2);
  CHECK(Near(Where(), held, 10) && playing->countInBeat() > 0);
  Screenshot("together-count-again");
  const int64_t goes_on = atoll(Told("clock")["at"].c_str());
  Until(guest, [&] { return guest.HostNow() > goes_on + 300000; }, 6);
  CHECK(Near(Where(), held + guest.HostNow() - goes_on));

  // Not if it isn't let
  Ensemble::SetAnyoneStarts(false);
  guest.TellHost("pause", { { "paused", "1" } });
  For(guest, 0.2);
  CHECK(!playing->m_paused);
  Ensemble::SetAnyoneStarts(true);
  Press(KeyLeft);
  For(guest, 0.1);
  CHECK_SAME(Told("clock")["speed"], "90");
  const int64_t was = Where();
  Press(KeyForward);
  For(guest, 0.1);
  CHECK(atoll(Told("clock")["base"].c_str()) > was + 4000000);
  const int64_t told_at = atoll(Told("clock")["at"].c_str()), told_base = atoll(Told("clock")["base"].c_str());
  For(guest, 0.6);
  CHECK(Near(Where(), told_base + (guest.HostNow() - told_at) * 90 / 100));

  // Its section is everyone's, and each time it's started a bar is counted
  playing->selectSection(2, 3);
  For(guest, 0.1);
  REQUIRE(playing->m_state.section.active);
  const Fields section = Told("clock");
  CHECK(atoll(section.at("from").c_str()) == playing->sectionStart() && atoll(section.at("to").c_str()) == playing->sectionEnd());
  CHECK(atoi(section.at("beats").c_str()) >= 2);
  CHECK(Near(atoll(section.at("base").c_str()), playing->sectionStart(), 10));
  CHECK(playing->countInBeat() > 0 || atoll(section.at("at").c_str()) > guest.HostNow());
  // Once through, it starts again, counted
  const int64_t counted_at = atoll(section.at("at").c_str());
  CHECK(Until(guest, [&] { return atoll(Told("clock")["at"].c_str()) > counted_at + 1000000; }, 12));
  CHECK(Near(atoll(Told("clock")["base"].c_str()), playing->sectionStart(), 10));
  CHECK(atoi(Told("clock")["beats"].c_str()) >= 2);
  playing->clearSection();
  For(guest, 0.1);
  CHECK_SAME(Told("clock")["to"], "0");

  // Only told when something happens
  s_told.clear();
  For(guest, 0.3);
  CHECK(Told("clock").empty());

  Press(KeyEscape);
  CHECK(Until(guest, [] { return Told("clock")["playing"] == "0"; }));
  CHECK_SAME(Told("clock")["over"], "0");
  For(guest, 0.3);
  CHECK(Is<TrackSelectionState>());

  // From its results too, as one that's let asks
  REQUIRE(Ensemble::AnyoneStarts());
  Start(new StatsState(Is<TrackSelectionState>()->m_state));
  For(guest, 0.1);
  guest.TellHost("cue", {});
  CHECK(Until(guest, [] { return Is<PlayingState>() && Is<PlayingState>()->m_together == PlayingState::Host; }));
  Press(KeyEscape);
  CHECK(Until(guest, [] { return Is<TrackSelectionState>(); }));
  guest.Leave();
  CHECK(Until(guest, [&] { return !session.Active(); }));
  session.Close();
}

static Fields Jam(bool on, int64_t at, int bpm = 120, int beats = 3) {
  return { { "on", on ? "1" : "0" }, { "metronome", "1" }, { "bpm", to_string(bpm) }, { "beats", to_string(beats) },
           { "at", to_string(at) } };
}

// What was told of a Free Play press, but for when it was: that's the
// session's time (checked to be there)
static string Untimed(const string &keys) {
  istringstream in(keys);
  string note, velocity, channel, hit, when, program;
  if (!(in >> note >> velocity >> channel >> hit >> when >> program) || atoll(when.c_str()) <= 0)
    return "";
  return note + " " + velocity + " " + channel + " " + hit + " " + program;
}

// Free Play together, as a guest: it goes there with the host, keeps its
// metronome's time, and sees and hears what the others play there
static void TestFreePlayGuest() {
  Net::Session host;
  if (!host.Listen())
    Skip("no TCP on the loopback");
  Net::Peer peer;
  peer.id = "host";
  peer.name = "studio-mac";
  peer.address = "127.0.0.1";
  peer.port = host.Port();

  Start(new SongLibState(NewState()));
  Net::Session &session = Net::LocalSession();
  REQUIRE(session.Join(peer));
  REQUIRE(Until(host, [&] { return session.Connected() && session.ClockKnown() && !host.Members().empty(); }));
  host.TellAll("song", SongOf(Song(Clementi), "Clementi.mid"));
  REQUIRE(Until(host, [] { return Is<TrackSelectionState>(); }));

  // From the song's screen
  s_told.clear();
  const int64_t at = host.HostNow() - 100000;
  host.TellAll("jam", Jam(true, at));
  REQUIRE(Until(host, [] { return Is<FreePlayState>(); }));
  FreePlayState *free = Is<FreePlayState>();
  CHECK(Until(host, [&] { return free->FollowsHost() && free->m_metronome.on && free->m_metronome.bpm == 120 &&
                                 free->m_metronome.beats == 3; }));
  // On the host's beat: a bar is 1.5 s
  CHECK(Near((Ensemble::Now() - at) % 1500000, free->m_metronome_time % 1500000, 100000));
  Press(KeyRight);
  CHECK(free->m_metronome.bpm == 120);

  // What it plays here, for all to see
  CHECK(Until(host, [] { return Told("part")["free"] == "1"; }));
  CHECK_SAME(Told("part")["name"], "Acoustic Grand Piano");
  host.TellAll("players", { { "anyone", "0" }, { "open", "0" }, { "players", "2" },
                            { "id0", "host" }, { "name0", "studio-mac" }, { "part0", "Choir Aahs" }, { "free0", "1" },
                            { "color0", "0" }, { "id1", Net::DeviceId() }, { "name1", "me" }, { "free1", "1" },
                            { "color1", "1" } });

  // What's played here goes to the others, with its instrument
  const FreePlayState::KeyId key(FreePlayState::Piano, 64);
  free->HoldKey(key, 64, 90);
  CHECK(Until(host, [] { return Untimed(Told("press")["keys"]) == "64 90 0 0 0"; }));
  free->ReleaseKey(key);
  CHECK(Until(host, [] { return Untimed(Told("press")["keys"]) == "64 0 0 0 0"; }));

  // What they play: seen and heard here, if it's chosen, each instrument on a channel of its own
  Ensemble::SetSees(true);
  Ensemble::SetHears(true);
  host.TellAll("pressed", { { "from", "host" }, { "keys", "60 100 0 0 0 52;43 100 1 0 0 32" } });
  CHECK(Until(host, [&] { return free->m_other_sounding.size() == 2 && free->m_other_keys.size() == 2; }));
  set<int> channels;
  for (const auto &sounding : free->m_other_sounding)
    channels.insert(sounding.second);
  CHECK(channels.size() == 2 && !channels.count(0) && !channels.count(1) && !channels.count(9));
  // Not those of a song
  host.TellAll("pressed", { { "from", "host" }, { "keys", "72 100 0 1 5000" } });
  For(host, 0.1);
  CHECK(free->m_other_keys.size() == 2);
  LeaveMouse();
  Screenshot("together-freeplay-guest");
  host.TellAll("pressed", { { "from", "host" }, { "keys", "60 0 0 0 0 52;43 0 1 0 0 32" } });
  CHECK(Until(host, [&] { return free->m_other_sounding.empty() && free->m_other_keys.empty(); }));

  // A bar late, as chosen: this one was played all but 0.4 s of a bar ago
  Ensemble::SetBarLate(true);
  const int64_t played = host.HostNow() - free->m_metronome.BarLength() + 400000;
  host.TellAll("pressed", { { "from", "host" }, { "keys", "60 100 0 0 " + to_string(played) + " 52" } });
  For(host, 0.15);
  CHECK(free->m_other_keys.empty() && free->m_late.size() == 1);
  CHECK(Until(host, [&] { return free->m_other_keys.size() == 1 && free->m_late.empty(); }));
  Ensemble::SetBarLate(false);
  host.TellAll("pressed", { { "from", "host" }, { "keys", "60 0 0 0 0 52" } });
  CHECK(Until(host, [&] { return free->m_other_sounding.empty() && free->m_other_keys.empty(); }));
  Ensemble::SetSees(false);
  Ensemble::SetHears(false);

  // The host's song opens here, though it's the one it had before
  host.TellAll("song", SongOf(Song(Clementi), "Clementi.mid"));
  REQUIRE(Until(host, [] { return Is<TrackSelectionState>(); }));
  CHECK(Is<TrackSelectionState>()->m_state.song_path.find("Clementi.mid") != string::npos);

  // Back, and the host leaves Free Play: its own metronome comes back
  host.TellAll("jam", Jam(false, 0));
  For(host, 0.1);
  host.TellAll("jam", Jam(true, host.HostNow()));
  REQUIRE(Until(host, [] { return Is<FreePlayState>(); }));
  free = Is<FreePlayState>();
  CHECK(Until(host, [&] { return free->FollowsHost(); }));
  host.TellAll("jam", Jam(false, 0));
  CHECK(Until(host, [&] { return !free->FollowsHost() && free->m_metronome.bpm != 120; }));
  CHECK(Is<FreePlayState>());

  host.Leave();
  CHECK(Until(host, [&] { return !session.Active(); }));
  Press(KeyEscape);
  CHECK(Is<SongLibState>());
}

// Free Play together, as the host: the others are told it's there, with its
// metronome, and what they play is seen here and passed on
static void TestFreePlayHost() {
  Net::Session &session = Net::LocalSession();
  REQUIRE(session.Listen());
  Start(new SongLibState(NewState()));

  Net::Session guest;
  Net::Peer peer;
  peer.id = "game";
  peer.address = "127.0.0.1";
  peer.port = session.Port();
  s_told.clear();
  Net::Local().id = "guest";
  REQUIRE(guest.Join(peer));
  REQUIRE(Until(guest, [&] { return guest.ClockKnown() && !session.Members().empty(); }));
  Net::Local().id = "";

  Start(new FreePlayState(NewState()));
  FreePlayState *free = Is<FreePlayState>();
  CHECK(Until(guest, [] { return Told("jam")["on"] == "1"; }));
  CHECK_SAME(Told("jam")["bpm"], to_string(free->m_metronome.bpm));
  CHECK_SAME(Told("jam")["beats"], to_string(free->m_metronome.beats));
  // Where its bar starts, by the session's clock
  const int64_t bar = free->m_metronome.BarLength();
  CHECK(Near((guest.HostNow() - atoll(Told("jam")["at"].c_str())) % bar,
             max<microseconds_t>(0, free->m_metronome_time) % bar, 100000));

  // A change is told
  Click(free->m_faster);
  CHECK(Until(guest, [&] { return Told("jam")["bpm"] == to_string(free->m_metronome.bpm); }));
  CHECK(Until(guest, [] { return Told("players")["free0"] == "1"; }));

  // The guest plays: seen here, and passed on to the others
  Ensemble::SetSees(true);
  guest.TellHost("part", { { "tracks", "" }, { "count", "0" }, { "name", "Choir Aahs" }, { "player", "Kim" },
                           { "playing", "1" }, { "free", "1" } });
  guest.TellHost("press", { { "keys", "62 80 1 0 0 52" } });
  CHECK(Until(guest, [&] { return free->m_other_keys.size() == 1; }));
  CHECK(Until(guest, [] { return Told("pressed")["keys"] == "62 80 1 0 0 52"; }));
  CHECK(Until(guest, [] { return Told("players")["free1"] == "1" && Told("players")["part1"] == "Choir Aahs"; }));
  LeaveMouse();
  Screenshot("together-freeplay-host");
  Ensemble::SetSees(false);

  // Leaving, the others stay where they are
  Press(KeyEscape);
  CHECK(Is<SongLibState>());
  CHECK(Until(guest, [] { return Told("jam")["on"] == "0"; }));
  guest.Leave();
  CHECK(Until(guest, [&] { return !session.Active(); }));
  session.Close();
}

// A song to another device, and one from another, without an ensemble
static void TestShare() {
  Net::Session &session = Net::LocalSession();
  session.Close();
  REQUIRE(session.Listen());
  Net::Session other;
  REQUIRE(other.Listen());
  const auto both = [&](double seconds) {
    const int64_t end = g_get_monotonic_time() + static_cast<int64_t>(seconds * G_USEC_PER_SEC);
    while (g_get_monotonic_time() < end) {
      other.Update();
      session.Update();
      Ensemble::Update();
      Frame();
      g_usleep(3000);
    }
  };

  // Only while somebody else is there
  UserSetting::Set(NETWORK_KEY, "on");
  Net::Local().peers.clear();
  // An address can be typed, so it's there with nobody found
  CHECK(SharePanel::CanShare());
  Net::Peer peer;
  peer.id = "other";
  peer.name = "Kim's tablet";
  peer.address = "127.0.0.1";
  peer.port = other.Port();
  peer.heard = g_get_monotonic_time() + 3600LL * G_USEC_PER_SEC;
  Net::Local().peers = { peer };
  CHECK(SharePanel::CanShare());

  Start(new ProgressState(NewState()));
  ProgressState *progress = Is<ProgressState>();
  REQUIRE(progress);
  progress->m_share.Open(Song(Clementi), "Clementi");
  both(0.1);
  LeaveMouse();
  Screenshot("share-choose");
  REQUIRE(progress->m_share.m_send.size() == 1);
  Click(progress->m_share.m_send[0]);
  both(0.5);
  CHECK_SAME(Ensemble::Sending(), "Sent to Kim's tablet.");
  Screenshot("share-sent");
  Net::Session::Message gift;
  bool came = false;
  while (other.Take(gift))
    came = came || gift.verb == "gift";
  CHECK(came && gift.fields["name"] == "Clementi_Opus_36_no_1_First_Movement.mid");
  CHECK(!gift.fields["from"].empty() && !gift.fields["device"].empty());
  Click(progress->m_share.m_close);
  CHECK(!progress->m_share.IsOpen());

  // A playlist goes as its songs, each told which it is, to one that's found
  progress->m_share.OpenPlaylist("Warm-up", { Song(Clementi), Song(Sonatina) });
  both(0.1);
  LeaveMouse();
  Screenshot("share-playlist");
  REQUIRE(progress->m_share.m_send.size() == 1);
  Click(progress->m_share.m_send[0]);
  both(0.5);
  CHECK_SAME(Ensemble::Sending(), "Sent to Kim's tablet.");
  vector<Net::Session::Message> list;
  while (other.Take(gift))
    if (gift.verb == "gift")
      list.push_back(gift);
  REQUIRE(list.size() == 2);
  CHECK(list[0].fields["list"] == "Warm-up" && list[0].fields["pos"] == "1" && list[0].fields["count"] == "2");
  CHECK(list[1].fields["pos"] == "2" && list[1].fields["name"] == "Sonatina_in_G.mid");
  Click(progress->m_share.m_close);

  // Or to an address, such as a VPN's, where nothing was found
  Net::Local().peers.clear();
  progress->m_share.OpenPlaylist("Warm-up", { Song(Clementi) });
  both(0.1);
  Ensemble::Recipient there;
  CHECK(!Ensemble::AtAddress("not an address", there));
  REQUIRE(Ensemble::AtAddress("127.0.0.1:" + to_string(other.Port()), there));
  Ensemble::SendTo(vector<Ensemble::Recipient>(1, there), vector<string>(1, Song(Clementi)), "Warm-up");
  both(0.5);
  CHECK_SAME(Ensemble::Sending(), "Sent to 127.0.0.1.");
  came = false;
  while (other.Take(gift))
    came = came || (gift.verb == "gift" && gift.fields["count"] == "1");
  CHECK(came);
  Click(progress->m_share.m_close);
  Net::Local().peers = { peer };

  // One comes, also while this one is in a session: it's offered
  Net::Peer host_peer = peer;
  host_peer.port = other.Port();
  REQUIRE(session.Join(host_peer));
  both(0.3);
  CHECK(session.Connected());
  Net::Peer here = peer;
  here.id = "game";
  here.port = session.Port();
  Fields sent = SongOf(Song(Clementi), "A gift.mid");
  sent["from"] = "Kim";
  sent["device"] = "Kim's tablet";
  other.VisitWith(here, "gift", sent);
  both(0.5);
  CHECK(session.Connected() && other.Members().size() == 1);
  Start(new SongLibState(NewState()));
  both(0.1);
  SongLibState *library = Is<SongLibState>();
  REQUIRE(library && library->m_share.IsOpen());
  LeaveMouse();
  Screenshot("share-offered");
  Click(library->m_share.m_no);
  CHECK(!library->m_share.IsOpen());
  CHECK(!g_file_test((MyMusic::Where() + "/A gift.mid").c_str(), G_FILE_TEST_EXISTS));

  other.VisitWith(here, "gift", sent);
  both(0.5);
  REQUIRE(library->m_share.IsOpen());
  Click(library->m_share.m_keep_open);
  both(0.2);
  CHECK(Contents(MyMusic::Where() + "/A gift.mid") == Contents(Song(Clementi)));
  CHECK(Is<TrackSelectionState>() && Is<TrackSelectionState>()->m_state.song_path == MyMusic::Where() + "/A gift.mid");

  // A playlist comes as one: its songs are kept with a playlist of the name
  Start(new SongLibState(NewState()));
  both(0.1);
  library = Is<SongLibState>();
  REQUIRE(library);
  Fields one = SongOf(Song(Clementi), "One.mid"), two = SongOf(Song(Sonatina), "Two.mid");
  for (Fields *f : { &one, &two }) {
    (*f)["from"] = "Kim";
    (*f)["device"] = "Kim's tablet";
    (*f)["list"] = "From Kim";
    (*f)["count"] = "2";
  }
  one["pos"] = "1";
  two["pos"] = "2";
  other.VisitWithAll(here, { make_pair(string("gift"), one), make_pair(string("gift"), two) });
  both(0.5);
  REQUIRE(library->m_share.IsOpen());
  LeaveMouse();
  Screenshot("share-playlist-offered");
  Click(library->m_share.m_keep_open);
  both(0.2);
  CHECK(Playlists::Songs("From Kim") == vector<string>({ MyMusic::Where() + "/One.mid", MyMusic::Where() + "/Two.mid" }));
  CHECK(Contents(MyMusic::Where() + "/Two.mid") == Contents(Song(Sonatina)));

  // Nobody there: it says so
  Net::Peer gone = peer;
  gone.id = "gone";
  gone.port = 1;
  Ensemble::SendSong(gone, Song(Clementi));
  both(0.3);
  CHECK(Ensemble::Sending().find("couldn't be reached") != string::npos);
  session.Leave();
  session.Close();
}

// Attempts with others are marked, and don't count for the best
static void TestProgress() {
  const string path = TestDir() + "/progress.sqlite";
  REQUIRE(Progress::Open(path));
  Attempt a;
  a.song_id = "s1";
  a.song_title = "Alone and together";
  a.hand = "right";
  a.mode = "you-play";
  a.started_at = 1000000;
  a.ended_at = 1000100;
  a.completed = true;
  a.notes_total = a.notes_hit = 100;
  a.notes_correct = 60;
  CHECK(Progress::Save(a));
  a.ensemble = "Kim, studio-mac";
  a.notes_correct = 95;
  a.started_at += 200;
  a.ended_at += 200;
  CHECK(Progress::Save(a));
  a.song_id = "s2";
  a.song_title = "Only together";
  a.started_at += 200;
  a.ended_at += 200;
  CHECK(Progress::Save(a));

  vector<Progress::Entry> songs = Progress::Songs(false);
  REQUIRE(songs.size() == 2);
  CHECK(songs[0].together == 1 && songs[0].completed == 0 && songs[0].accuracy == 95);
  CHECK(songs[1].attempts == 2 && songs[1].together == 1 && songs[1].completed == 1 && songs[1].accuracy == 60);
  CHECK(Progress::Overall().songs_learned == 0);
  const vector<Progress::Entry> entries = Progress::SessionEntries(Progress::Sessions()[0].id);
  REQUIRE(entries.size() == 3);
  CHECK(entries[0].ensemble.empty() && entries[1].ensemble == "Kim, studio-mac");

  Start(new ProgressState(NewState()));
  ProgressState *progress = dynamic_cast<ProgressState *>(state_manager->m_current_state);
  REQUIRE(progress);
  progress->Show(ProgressState::SongList);
  CHECK(progress->m_together.size() == 2);
  LeaveMouse();
  Screenshot("together-progress-songs");
  progress->OpenSession(0);
  CHECK(progress->m_together.size() == 2 && !progress->m_together.count(0));
  LeaveMouse();
  Screenshot("together-progress-session");
  Progress::Close();

  // One of an earlier version gets the column, and that version can still use it
  sqlite3 *db = nullptr;
  REQUIRE(sqlite3_open(path.c_str(), &db) == SQLITE_OK);
  CHECK(sqlite3_exec(db, "ALTER TABLE attempts DROP COLUMN ensemble", 0, 0, 0) == SQLITE_OK);
  sqlite3_close(db);
  CHECK(Progress::Open(path));
  CHECK(Progress::Songs(false).size() == 2);
  CHECK(Progress::Save(a));
  Progress::Close();
  REQUIRE(sqlite3_open(path.c_str(), &db) == SQLITE_OK);
  CHECK(sqlite3_exec(db, "INSERT INTO attempts SELECT id + 100, profile_id, song_id, song_title, started_at, hand, mode, tracks,"
                         " speed, completed, notes_total, notes_hit, notes_missed, notes_correct, wrong_presses, on_time, early,"
                         " late, timing_error_us, wait_us, replay_hits, replay_misses, replay_wrong, replay_wait_us, session_id,"
                         " practice_us, drill, '' FROM attempts WHERE id = 1", 0, 0, 0) == SQLITE_OK);
  sqlite3_close(db);
}

int main(int argc, char **argv) {
  StartGame(argc, argv);
  TestGuest();
  TestHost();
  TestFreePlayGuest();
  TestFreePlayHost();
  TestShare();
  TestProgress();
  Finish();
}
