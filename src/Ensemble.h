// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __ENSEMBLE_H
#define __ENSEMBLE_H

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "Network.h"

class Midi;

// A song played together by the devices of a session (Net::Session). The
// host opens a song, which goes to the others and opens there: each picks
// the tracks it plays. When the host plays it, all of them do, each going
// by the host's clock. It leads: its pauses, speed and jumps are theirs.
//
// Nothing waits for keys, as in Learning, or goes back to try again: the
// others would be left behind. Each part is heard once: the host's device
// plays the automatic tracks, but for those someone else plays.
namespace Ensemble {

  // From main(), after the session's own
  void Update();

  // Others joined this one
  bool Hosting();

  // Joined another
  bool Following();
  std::string HostName();

  // Host: the song that's open now, sent to the others. Only when it's
  // another than before, or again (it may have changed).
  void Share(const std::string &path, bool again = false);

  // Host: the sheet music of that song too, which the others may not be
  // able to make. By its key, see SheetJob.
  void ShareSheet(const std::string &key);

  // Guest: it came. True once.
  bool TakeSheet();

  // Guest: the song, into My Music. What was done, to show.
  std::string KeepSong();
  bool IsSongKept();

  // Guest: whether it's one that comes with the game, so it's there anyway
  bool IsSongOfGame();

  // Host: it goes on from that position, after a while for all to be told
  void Go(int64_t position, int speed, int64_t delay);

  // Host: the same after a pause, counted in: so many beats, this long each
  void GoCounted(int64_t position, int speed, int beats, int64_t beat_length, int64_t before = 0);

  // Host: the section it practices, which all play. 0, 0 for none.
  void SetSection(int64_t from, int64_t to);
  // Guest: the host's, false if none
  bool Section(int64_t &from, int64_t &to);

  // Host: at another speed, from where it is or, if it's still waiting to
  // go on, then
  void ChangeSpeed(int64_t position, int speed);

  // Host: paused, by itself or, with their id, by somebody who asked
  void Pause(int64_t position, const std::string &by = "");
  void MovePaused(int64_t position);

  // Host: a new time through the song. The others start with it.
  void Begin(int64_t position, int speed);

  // Host: left it, or the song is over: then the others play to its end too
  void End(bool over);

  // Guest: a song came, to be opened. True once for each.
  bool TakeSong(std::string &path);
  bool HasSong();

  // Guest: the host started that song. True once each time.
  bool TakeStart(const std::string &path);

  // Guest: the host is playing that song
  bool IsPlaying(const std::string &path);

  // Of the song that came last
  bool IsShared(const std::string &path);
  bool IsOver();

  // Where the song is now by the clock, how fast, and which time through it
  int64_t Position();
  int Speed();
  // Following: whether the host's clock (and so its tempo) is known yet
  bool ClockKnown();
  bool IsPaused();
  // The song of the session is under way, and paused
  bool SongPaused();
  int Run();

  // Who paused it: "you", or a name
  std::string PausedBy();

  // Counted in after a pause: the beat it's at, from 1, or 0
  int CountedBeat();

  // The tracks played by hand here, of so many, for all to see. While
  // playing, the host leaves them to this one. In Free Play there are none,
  // and the name is the instruments.
  void SetPart(const std::set<size_t> &tracks, size_t track_count, const std::string &name, bool playing,
               bool free_play = false);
  void ClearPart();

  // "right hand", "both hands", "2 tracks", or "listens"
  std::string PartName(const Midi &midi, const std::set<size_t> &tracks);

  // Guest: left the song or Free Play before its end. The host is told,
  // if it's still there.
  void Left(bool free_play);

  // The others, with what they chose. No part: not at the song yet.
  struct Player {
    std::string id, name, part;
    std::set<size_t> tracks;
    size_t track_count = 0;
    bool playing = false, away = false;
    bool free_play = false;   // In Free Play: the part is what it sounds as
    int color = 0;    // Of ColorCount, the same on every device
  };
  std::vector<Player> Others();
  // This one's color, of ColorCount
  int OwnColor();

  // Who plays a track by hand, as far as the devices have the same tracks.
  // This one is first, as "You".
  std::vector<Player> PlayersOf(size_t track, size_t track_count);
  const static int ColorCount = 6;

  // The host may let anyone start the song for all, pause it, and go on.
  // Kept in the settings.
  bool AnyoneStarts();
  void SetAnyoneStarts(bool anyone);

  // Host: this song's screen is open now, so it can be started (each update)
  void SetOpen(const std::string &path);

  // Guest: whether it may start that song now, and does. The host starts it.
  bool CanCue(const std::string &path);
  void Cue();

  // Host: somebody did. True once.
  bool TakeCue();

  // Guest: whether it may pause that song for all now, and does, or goes on
  bool CanPause(const std::string &path);
  void AskPause(bool pause);

  // Host: somebody did, and who (an id). True once.
  bool TakePause(bool &pause, std::string &by);

  // The session is remote (over Invite or a VPN), not the local network: a
  // follower hears the parts itself, as the host's own device isn't nearby.
  bool Remote();

  // What the others play is shown on the keys here, or heard from the
  // output here. Each device chooses. Kept in the settings.
  bool Sees();
  bool Hears();
  void SetSees(bool on);
  void SetHears(bool on);

  // Hearing them, also the keys they press that aren't the song's
  bool HearsWrong();
  void SetHearsWrong(bool on);

  // In Free Play, the others a bar after they played: in time with the
  // metronome, however long the way is
  bool BarLate();
  void SetBarLate(bool on);

  // A key pressed or released here (velocity 0), for the others. Those
  // that hit a note of the song have its channel. In Free Play the position
  // is the session's time (Now), and the instrument (General MIDI's program) goes with it.
  void Played(int note, int velocity, int channel, bool hit, int64_t position, int program = -1);

  // One that somebody else did. In the order they came.
  struct Press {
    std::string player;   // id
    int color = 0;
    int note = 0, velocity = 0, channel = 0;
    bool hit = false;
    int64_t position = 0;   // When it was played: in the song, or Now() in Free Play. 0: not known.
    int program = -1;       // Played in Free Play, with that instrument. -1 in a song.
  };
  bool TakePress(Press &press);

  // How somebody does, or did once the song is over. They're kept until it's
  // started again.
  struct Score {
    std::string id, name, part;
    int color = 0;
    int hits = 0, played = 0, total = 0, wrong = 0, streak = 0, points = 0;
    bool over = false;
    int Percent() const { return played > 0 ? hits * 100 / played : 0; }
  };
  void SetScore(const Score &score);

  // This one's first, as "You". Only those that play.
  std::vector<Score> Scores();

  // The part of this device, by hand, from the last song: the next one that
  // has nothing chosen yet gets the same. Forgotten with the session.
  void SetRoles(const std::map<std::string, int> &roles);
  std::map<std::string, int> Roles();

  // A song sent to one on the network, with its sheet music if it has some:
  // in a session or not
  void SendSong(const Net::Peer &peer, const std::string &path);

  // A device that can be sent to: found on the network, or in the session
  // (which also takes those that joined by invite, with no address of their own)
  struct Recipient {
    std::string id, name;
    Net::Peer peer;
    bool in_session = false;
  };
  // All of them, the session's first
  std::vector<Recipient> Recipients();
  // One by its address, such as over a VPN. False if it isn't one.
  bool AtAddress(const std::string &text, Recipient &recipient);

  // Songs, with their sheet music, to each of them. Of a playlist (named), they
  // come as one, to keep with the playlist.
  void SendTo(const std::vector<Recipient> &to, const std::vector<std::string> &paths, const std::string &list = "");

  // "Sending it to X...", "Sent to X.", "X couldn't be reached." Empty: none.
  // To several: how many, and who couldn't be reached.
  std::string Sending();

  // One that came, to be kept or not. In the order they came.
  struct Gift {
    std::string from, device, name, path;   // who, and on which
    bool sheet = false;
    // Of a playlist: its name, and where its songs are (path is the first)
    std::string list;
    std::vector<std::string> paths;
  };
  bool PeekGift(Gift &gift);
  void DropGift();
  // Into My Music: where it is now, or empty if it couldn't be kept. A playlist's
  // songs all are, and the playlist is made too: the first song is returned.
  std::string KeepGift();

  // Free Play together: what each one plays is seen and heard by the
  // others at once, as they choose (Sees, Hears). The host leads there too:
  // when it opens Free Play, the others go there, and its metronome is theirs.
  struct Jam {
    bool on = false;          // The host is in Free Play
    bool metronome = false;
    int bpm = 100, beats = 4;
    int64_t at = 0;           // The session's time (Now) when a bar starts
  };
  // Host: each update in Free Play, and off when it leaves
  void SetJam(const Jam &jam);
  // Guest: the host's, off if it isn't in Free Play
  Jam HostJam();
  // Guest: the host opened Free Play. True once each time.
  bool TakeJam();

  // The session's time, in microseconds: the host's clock
  int64_t Now();

  // Whether a track that's played automatically is heard from this device
  bool IsHeardHere(size_t track, size_t track_count);

  // For tests
  void Reset();
}

#endif // __ENSEMBLE_H
