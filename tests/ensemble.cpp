// Playing together: the game as the guest of a host, and as the host of a
// guest. The other one is only a session here, over the loopback.

#include "harness.h"
#include "Ensemble.h"
#include "PlayingState.h"
#include "Session.h"
#include "SongLibState.h"
#include "SheetPages.h"
#include "SheetView.h"
#include "MyMusic.h"
#include "TrackSelectionState.h"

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

  // One that comes with the game needn't be kept
  host.TellAll("song", SongOf(Song(Clementi), "Clementi_Opus_36_no_1_First_Movement.mid"));
  CHECK(Until(host, [&] { return Is<TrackSelectionState>() && Is<TrackSelectionState>()->m_state.song_path != path; }));
  For(host, 0.1);
  CHECK(Ensemble::IsSongOfGame());
  CHECK(Is<TrackSelectionState>()->m_keep_button.w == 0);

  // Once more, and the session ends in the middle: it goes on alone
  host.TellAll("clock", ClockAt(host.HostNow(), base, 8));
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

  // Only told when something happens
  s_told.clear();
  For(guest, 0.3);
  CHECK(Told("clock").empty());

  Press(KeyEscape);
  CHECK(Until(guest, [] { return Told("clock")["playing"] == "0"; }));
  CHECK_SAME(Told("clock")["over"], "0");
  For(guest, 0.3);
  CHECK(Is<TrackSelectionState>());
  guest.Leave();
  CHECK(Until(guest, [&] { return !session.Active(); }));
  session.Close();
}

int main(int argc, char **argv) {
  StartGame(argc, argv);
  TestGuest();
  TestHost();
  Finish();
}
