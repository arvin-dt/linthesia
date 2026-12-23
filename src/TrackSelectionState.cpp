// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "TrackSelectionState.h"
#include "Synths.h"
#include "Ensemble.h"
#include "Session.h"
#include "SongLibState.h"
#include "FreePlayState.h"

#include "LearnState.h"
#include "MyMusic.h"
#include "CompatibleSystem.h"
#include "PlayingState.h"
#include "MenuLayout.h"
#include "SheetMusic.h"
#include "SheetTracks.h"
#include "Renderer.h"
#include "Textures.h"
#include "TileIcons.h"

#include "libmidi/Midi.h"
#include "libmidi/MidiUtil.h"
#include "MidiComm.h"

#include "TrackStore.h"
#include "SongInstrument.h"
#include "InstrumentIcon.h"
#include "StringUtil.h"

using namespace std;

// The devices first, then the row of buttons which set every track, and the tracks
const static int DevicesY = Layout::ScreenMarginY + 10;
const static int DevicesRuleY = DevicesY + DeviceStrip::Height + 10;
const static int ApplyAllY = DevicesRuleY + 10;
const static int ApplyAllHeight = 46;
const static int TogetherHeight = 38, AnyoneWidth = 256, KeepWidth = 170;
const static int SheetRowY = ApplyAllY + ApplyAllHeight + 8, SheetRowHeight = 30;
const static int SheetButtonWidth = 150;
const static int CombosButtonWidth = 150;

// How fast the song is played, as while playing (where it also goes down to 0)
const static int SpeedArrow = 26, SpeedBoxWidth = 110, SpeedHeight = 28;
const static int MinSpeed = 10, MaxSpeed = 400;

// In the order of Track::Mode
const static char* ModeLabels[Track::ModeCount] = {
  "Automatic",
  "You Play",
  "Play Silently",
  "Learning",
  "Learn Silently",
  "Hidden",
  "Not Played"
};

const char *Track::ModeName(Track::Mode mode) {
  return mode < ModeCount ? ModeLabels[mode] : "";
}

static string ModeTooltip(Track::Mode mode) {
  switch (mode) {
  case Track::ModeNotPlayed:
    return "Track won't be played or shown during the game.";
  case Track::ModePlayedAutomatically:
    return "Track will be played automatically by the game.";
  case Track::ModePlayedButHidden:
    return "Track will be played automatically by the game, but also hidden from view.";
  case Track::ModeYouPlay:
    return "'You Play' means you want to play this track yourself.";
  case Track::ModeYouPlaySilently:
    return "Same as 'You Play', do not produce sounds from MIDI.";
  case Track::ModeLearning:
    return "Wait for you to play.";
  case Track::ModeLearningSilently:
    return "Wait for you to play, do not produce sounds from MIDI.";
  case Track::ModeCount:
    break;
  }
  return "";
}

TrackSelectionState::TrackSelectionState(const SharedState &state) :
  m_page_count(0),
  m_current_page(0),
  m_tiles_per_page(0),
  m_preview_on(false),
  m_first_update_after_seek(false),
  m_preview_track_id(0),
  m_state(state) {
}

// Below the row of sheet music, if there's one
int TrackSelectionState::TracksRuleY() const {
  return TogetherY() + (m_together_row ? TogetherHeight + 10 : 0);
}

// Below that, while in a session
int TrackSelectionState::TogetherY() const {
  return m_sheet_row ? SheetRowY + SheetRowHeight + 10 : ApplyAllY + ApplyAllHeight + 10;
}

void TrackSelectionState::Init() {

  // Where it goes back to, after the song
  m_state.from_library = m_state.from_learn = false;

  if (!m_devices_open) {
    m_devices.Open(m_state);
    m_devices_open = true;
  }
  m_devices.Place(Layout::ScreenMarginX, GetStateWidth() - Layout::ScreenMarginX, DevicesY);

  if (m_state.midi_out)
    m_state.midi_out->Reset();

  Midi &m = *m_state.midi;

  // Unless we came back here, with what was chosen before
  if (m_state.track_properties.size() != m.Tracks().size()) {
    if (m_state.track_properties.empty() && !m.IsSplit())
      TrackStore::LoadSplit(m);
    m_state.track_properties = TrackStore::Load(m, TrackStore::HasPiano(m_state.midi_in));

    // In an ensemble, as this device played the last song, unless this one
    // was chosen for before
    const map<string, int> roles = Ensemble::Roles();
    if (!roles.empty() && !TrackStore::HasSong(m)) {
      TrackStore::Roles modes;
      for (const auto &role : roles)
        modes[role.first] = static_cast<Track::Mode>(role.second);
      TrackStore::ApplyRoles(m, modes, m_state.track_properties);
    }
  }

  // Prepare a very simple count of the playable tracks first
  int track_count = 0;
  for (size_t i = 0; i < m.Tracks().size(); ++i) {
    if (m.Tracks()[i].Notes().size())
      track_count++;
  }

  // In line with the buttons of the devices, and no wider than those of the keys
  const vector<ButtonState> row = Layout::ChoiceRow(Track::ModeCount, Layout::ScreenMarginX + DeviceStrip::LabelWidth,
                                                    GetStateWidth() - Layout::ScreenMarginX - DeviceStrip::PreviewWidth - 10,
                                                    ApplyAllY, ApplyAllHeight, DeviceStrip::WidestKeys);
  for (int i = 0; i < Track::ModeCount; ++i)
    m_apply_all[i] = row[i];

  m_back_button = Layout::BottomLeft(0, GetStateHeight());
  m_home_button.PlaceAtBottom(GetStateHeight());
  m_continue_button = Layout::BottomRight(0, GetStateWidth(), GetStateHeight());
  m_learn_button = Layout::BottomRight(1, GetStateWidth(), GetStateHeight());
  m_exit_button = FullscreenButton::ExitInHeader(GetStateWidth());
  m_network.Resize(GetStateWidth(), GetStateHeight());

  // How sheet music is shown, and of what, at the end of the row
  m_sheet_bundled = SheetView::IsThere(m, m_state.track_properties);
  m_sheet_sent = false;
#ifdef __ANDROID__
  m_sheet_row = m_sheet_bundled;
#else
  m_sheet_row = true;
#endif
  const int sheet_right = GetStateWidth() - Layout::ScreenMarginX - DeviceStrip::PreviewWidth - 10;
  m_sheet_button = ButtonState(sheet_right - SheetButtonWidth, SheetRowY, SheetButtonWidth, SheetRowHeight);
  const vector<ButtonState> modes = Layout::ChoiceRow(SheetView::ModeCount, Layout::ScreenMarginX + DeviceStrip::LabelWidth,
                                                      m_sheet_button.x - 16, SheetRowY, SheetRowHeight, DeviceStrip::WidestKeys);
  for (int i = 0; i < SheetView::ModeCount; ++i)
    m_sheet_modes[i] = m_sheet_row ? modes[i] : ButtonState();
  // Beside them, where there's room
  const ButtonState &last = modes[SheetView::ModeCount - 1];
  m_sheet_button.x = min(m_sheet_button.x, last.x + last.w + 16);
  if (!m_sheet_row)
    m_sheet_button = ButtonState();
  m_sheet_all = SheetTracks::All();
  m_sheet_mode = SheetView::Chosen(*m_state.midi);

  m_together_row = Ensemble::Hosting() || Ensemble::Following();
  m_anyone_button = Ensemble::Hosting() ? ButtonState(GetStateWidth() - Layout::ScreenMarginX - AnyoneWidth,
                                                      TogetherY() + 4, AnyoneWidth, 30) : ButtonState();

  const bool keeps = Ensemble::Following() && Ensemble::IsShared(m_state.song_path) && !Ensemble::IsSongOfGame();
  m_keep_button = keeps ? ButtonState(GetStateWidth() - Layout::ScreenMarginX - KeepWidth, TogetherY() + 4,
                                      KeepWidth, 30) : ButtonState();
  m_song_kept = keeps && Ensemble::IsSongKept();

  // Beside Back
  m_combos_button = Layout::BottomLeft(1, GetStateHeight());
  m_combos_button.w = CombosButtonWidth;
  m_combos_on = TrackStore::PianoCommands(*m_state.midi);

  // Determine how many track tiles we can fit
  // horizontally and vertically. Integer division
  // helps us round down here.
  int tiles_across = (GetStateWidth() + Layout::ScreenMarginX) /
    (TrackTileWidth + Layout::ScreenMarginX);

  tiles_across = max(tiles_across, 1);

  const int tracks_y = TracksRuleY() + 12;
  int tiles_down = (GetStateHeight() - Layout::ScreenMarginY - tracks_y + Layout::ScreenMarginX) /
    (TrackTileHeight + Layout::ScreenMarginX);

  tiles_down = max(tiles_down, 1);

  // Calculate how many pages of tracks there will be
  m_tiles_per_page = tiles_across * tiles_down;

  m_page_count        = track_count / m_tiles_per_page;
  const int remainder = track_count % m_tiles_per_page;
  if (remainder > 0)
    m_page_count++;

  // If we have fewer than one row of tracks, just
  // center the tracks we do have
  if (track_count < tiles_across)
    tiles_across = track_count;

  // As wide as the row has room for, so few tracks aren't crowded
  const int tile_width = max(TrackTileWidth, min(TrackTileWidestWidth,
      (GetStateWidth() - 2 * Layout::ScreenMarginX - (tiles_across - 1) * Layout::ScreenMarginX) / max(tiles_across, 1)));

  // Determine how wide that many track tiles will
  // actually be, so we can center the list
  int all_tile_widths = tiles_across * tile_width + (tiles_across-1) * Layout::ScreenMarginX;
  int global_x_offset = (GetStateWidth() - all_tile_widths) / 2;

  const int starting_y = tracks_y;

  int tiles_on_this_line = 0;
  int tiles_on_this_page = 0;
  int current_y = starting_y;
  
  m_track_tiles.clear();
  
  // Tracks in the order they're shown
  vector<size_t> order;
  vector<size_t> left_hands, right_hands;
  for (size_t i = 0; i < m.Tracks().size(); ++i) {
    const MidiTrack &t = m.Tracks()[i];
    if (t.Notes().size() == 0)
      continue;

    if (t.Hand() == HandLeft)
      left_hands.push_back(order.size());
    if (t.Hand() == HandRight)
      right_hands.push_back(order.size());

    order.push_back(i);
  }

  // Files usually list the right hand first, but
  // the left one belongs on the left
  if (order.size() == 2 && left_hands.size() == 1 && right_hands.size() == 1 &&
      left_hands[0] > right_hands[0])
    swap(order[0], order[1]);

  // So do the hands a track is split into, among other tracks: the right
  // one is where the track was, and the left one follows it
  else if (m.IsSplit()) {
    const auto right = find(order.begin(), order.end(), m.SplitTrack());
    const auto left = find(order.begin(), order.end(), m.SplitTrack() + 1);
    if (right != order.end() && left != order.end() && right < left)
      iter_swap(right, left);
  }

  // The hands' instruments, tied or not
  size_t right_hand = 0, left_hand = 0;
  const bool has_hands = SongInstrument::Hands(m, right_hand, left_hand);
  const bool linked = SongInstrument::Linked(m);

  for (size_t n = 0; n < order.size(); ++n) {

    const size_t i = order[n];

    int x = global_x_offset + (tile_width + Layout::ScreenMarginX)*tiles_on_this_line;
    int y = current_y;

    const Track::Properties &chosen = m_state.track_properties[i];
    TrackTile tile(x, y, i, chosen.color, chosen.mode, chosen.is_retry_on, tile_width);

    tile.SetSplit(m.CanSplit(i), m.IsSplit(i));
    tile.SetInstrumentChangeable(SongInstrument::Why(m_state.song_path, m, i).empty());
    tile.SetLink(has_hands && (i == right_hand || i == left_hand), linked);
    m_track_tiles.push_back(tile);


    tiles_on_this_line++;
    tiles_on_this_line %= tiles_across;

    if (!tiles_on_this_line)
      current_y += TrackTileHeight + Layout::ScreenMarginX;


    tiles_on_this_page++;
    tiles_on_this_page %= m_tiles_per_page;

    if (!tiles_on_this_page) {
      current_y = starting_y;
      tiles_on_this_line = 0;
    }
  }
}

// A voice chosen on the piano's panel goes to your notes (TrackStore::
// PianoChannels), for now: the song keeps its own. The instrument of your part
// goes to the piano's panel, if it can show it, whenever it changes.
void TrackSelectionState::ListenToPiano() {
  if (!m_state.midi_in || !m_state.midi)
    return;
  const string input = m_state.midi_in->GetDeviceDescription().name;

  // Test keys reads the keys itself
  int chosen = -1;
  while (!m_devices.Previewing() && m_state.midi_in->KeepReading()) {
    const MidiEvent ev = m_state.midi_in->Read();
    if ((ev.Type() == MidiEventType_ProgramChange || ev.Type() == MidiEventType_Controller) && Synths::Heard(input, ev))
      chosen = ev.ProgramNumber();
  }
  if (chosen >= 0) {
    const set<int> channels = TrackStore::PianoChannels(*m_state.midi, m_state.track_properties);
    for (int c : channels)
      m_state.midi->SetInstrument(c, chosen);
    if (!channels.empty()) {
      KeepTracks();
      m_state.track_properties = BuildTrackProperties();
      Init();
      m_tooltip = "Your notes: " + InstrumentNames[chosen] + ", as the piano chose";
    }
  }

  const int part = TrackStore::PartProgram(*m_state.midi, m_state.track_properties);
  if (part != m_part_program) {
    m_part_program = part;
    Synths::SetPanelVoice(input, part);
  }
}

bool TrackSelectionState::HasSheets() const {
  return m_sheet_bundled || SheetMusic::Available();
}

void TrackSelectionState::SplitHands(size_t track, int note) {
  StopTrackPreview();

  Midi &m = *m_state.midi;
  vector<Track::Properties> tracks = BuildTrackProperties();

  const bool was_split = m.IsSplit();
  if (note < 0)
    m.Unsplit();
  else
    m.Split(track, note);
  SongInstrument::ApplyHands(m);

  if (m.IsSplit() && !was_split) {
    // The left hand is played the same way, in a color no other track has
    Track::Properties left = tracks[track];
    tracks.insert(tracks.begin() + track + 1, left);
    tracks[track + 1].color = TrackStore::FreeColor(tracks, track + 1,
        static_cast<Track::TrackColor>((left.color + 1) % Track::UserSelectableColorCount));
  }
  else if (was_split && !m.IsSplit())
    tracks.erase(tracks.begin() + track + 1);

  m_state.track_properties = tracks;
  Init();
  m_current_page = max(0, min(m_current_page, m_page_count - 1));
}

void TrackSelectionState::Resize() {
  // Init makes new tiles, so keep what was chosen in the current ones
  if (!m_track_tiles.empty())
    m_state.track_properties = BuildTrackProperties();

  m_preview_on = false;
  Init();

  // A bigger window may have fewer pages
  m_current_page = max(0, min(m_current_page, m_page_count - 1));
}

vector<Track::Properties> TrackSelectionState::BuildTrackProperties() const {

  vector<Track::Properties> props;
  for (size_t i = 0; i < m_state.midi->Tracks().size(); ++i) {
    props.push_back(Track::Properties());
  }

  // Populate it with the tracks that have notes
  for (vector<TrackTile>::const_iterator i = m_track_tiles.begin(); i != m_track_tiles.end(); ++i) {
    props[i->GetTrackId()].color = i->GetColor();
    props[i->GetTrackId()].mode = i->GetMode();
    props[i->GetTrackId()].is_retry_on = i->IsRetryOn();
  }

  return props;
}

void TrackSelectionState::Update() {
  if (m_instrument_track >= 0) {
    UpdateInstruments();
    return;
  }

  // Playing together: the host's song goes to the others, and opens there
  Ensemble::Share(m_state.song_path);
  string shared;
  if (Ensemble::TakeSong(shared)) {
    StopTrackPreview();
    if (m_state.midi_out)
      m_state.midi_out->Reset();
    m_devices.KeepKeyboard(m_state);
    KeepTracks();
    if (SongLibState::OpenSong(m_state, shared)) {
      ChangeState(new TrackSelectionState(m_state));
      return;
    }
  }
  if (Ensemble::TakeJam()) {
    StopTrackPreview();
    if (m_state.midi_out)
      m_state.midi_out->Reset();
    m_devices.KeepKeyboard(m_state);
    KeepTracks();
    ChangeState(new FreePlayState(m_state));
    return;
  }
  Ensemble::SetOpen(m_state.song_path);
  const set<size_t> own = OwnPart();
  Ensemble::SetPart(own, m_state.midi->Tracks().size(), Ensemble::PartName(*m_state.midi, own), false);

  ListenToPiano();

  const bool together = Ensemble::Hosting() || Ensemble::Following();
  for (TrackTile &tile : m_track_tiles) {
    tile.SetEffect(EffectOf(tile));
    tile.SetLearning(!together);
  }

  // The row comes and goes with the session
  if (m_together_row != (Ensemble::Hosting() || Ensemble::Following()) ||
      (m_anyone_button.w > 0) != Ensemble::Hosting())
    Resize();

  ShareSheet();
  if (Ensemble::TakeSheet())
    Resize();

  // By the host, or anyone it lets
  const bool started = Ensemble::TakeStart(m_state.song_path) || Ensemble::TakeCue();

  // Open, it takes every click: one outside closes it
  const bool network_was_open = m_network.IsOpen();
  if (IsKeyPressed(KeyNetwork))
    m_network.Shortcut();
  m_network.Update(MouseInfo(Mouse()), IsKeyPressed(KeyEnter));
  if (!started && (network_was_open || m_network.IsOpen())) {
    if (IsKeyPressed(KeyEscape))
      m_network.Close();
    m_tooltip = m_network.Tooltip();
    return;
  }

  for (int i = 0; i < Track::ModeCount; ++i)
    m_apply_all[i].Update(MouseInfo(Mouse()));

  m_anyone_button.Update(MouseInfo(Mouse()));
  if (m_anyone_button.hit)
    Ensemble::SetAnyoneStarts(!Ensemble::AnyoneStarts());

  m_keep_button.Update(MouseInfo(Mouse()));
  if (m_keep_button.hit && !m_song_kept) {
    m_kept_message = Ensemble::KeepSong();
    m_song_kept = Ensemble::IsSongKept();
  }

  m_continue_button.Update(MouseInfo(Mouse()));
  m_back_button.Update(MouseInfo(Mouse()));

  m_volume.Place(GetStateWidth() - Layout::ScreenMarginX - VolumeSlider::Width, 16);
  m_volume.Update(Mouse(), m_state.base_volume);

  // Left of the volume and its text, like while playing
  const int speed_right = GetStateWidth() - Layout::ScreenMarginX - VolumeSlider::Width - 14 -
                          TextWriter::Width("100% Volume", 14) - 24;
  m_faster = ButtonState(speed_right - SpeedArrow, 10, SpeedArrow, SpeedHeight);
  m_speed_box = ButtonState(m_faster.x - SpeedBoxWidth, 10, SpeedBoxWidth, SpeedHeight);
  m_slower = ButtonState(m_speed_box.x - SpeedArrow, 10, SpeedArrow, SpeedHeight);
  m_slower.Update(MouseInfo(Mouse()));
  m_speed_box.Update(MouseInfo(Mouse()));
  m_faster.Update(MouseInfo(Mouse()));
  if (m_slower.hit)
    m_state.song_speed = max(MinSpeed, m_state.song_speed - 10);
  if (m_faster.hit)
    m_state.song_speed = min(MaxSpeed, m_state.song_speed + 10);
  if (m_speed_box.hit)
    m_state.song_speed = 100;

  m_fullscreen.PlaceInHeader(GetStateWidth());
  m_fullscreen.Update(MouseInfo(Mouse()));
  m_home_button.Update(MouseInfo(Mouse()));
  if (IsKeyPressed(KeyHome) || m_home_button.Hit()) {

    if (m_state.midi_out)
      m_state.midi_out->Reset();

    KeepTracks();
    ChangeState(new SongLibState(m_state, true));
    return;
  }

  if (IsKeyPressed(KeyEscape) || m_back_button.hit || MyMusic::HasDrops()) {

    if (m_state.midi_out)
      m_state.midi_out->Reset();

    m_devices.KeepKeyboard(m_state);
    KeepTracks();
    ChangeState(new SongLibState(m_state));
    return;
  }

  m_exit_button.Update(MouseInfo(Mouse()));
  if (m_exit_button.hit) {
    StopTrackPreview();
    KeepTracks();
    delete m_state.midi_out;
    m_state.midi_out = 0;
    delete m_state.midi_in;
    m_state.midi_in = 0;
    delete m_state.midi;
    m_state.midi = 0;
    Compatible::GracefulShutdown();
    return;
  }

  // A sample on the device stops that of a track, and the other way around
  m_devices.Update(MouseInfo(Mouse()), m_state, static_cast<microseconds_t>(GetDeltaMicroseconds()));
  if (m_devices.StartedPreview() && m_preview_on) {
    m_preview_on = false;
    for (TrackTile &t : m_track_tiles)
      t.TurnOffPreview();
  }

  m_learn_button.Update(MouseInfo(Mouse()));
  if (m_learn_button.hit) {
    m_devices.StopPreviews(m_state);
    StopTrackPreview();
    if (m_state.midi_in)
      m_state.midi_in->Reset();
    m_state.midi->Reset(0, 0);
    m_devices.KeepKeyboard(m_state);
    KeepTracks();
    ChangeState(new LearnState(m_state));
    return;
  }

  m_sheet_shown = SheetMusic::Available() && SheetTracks::HasOthers(*m_state.midi);
  m_sheet_button.Update(MouseInfo(Mouse()));
  if (m_sheet_shown && m_sheet_button.hit && SheetTracks::SetAll(!m_sheet_all))
    m_sheet_all = !m_sheet_all;

  // Kept for this song at once, as F7 does while it's played
  for (int i = 0; i < SheetView::ModeCount; ++i) {
    m_sheet_modes[i].Update(MouseInfo(Mouse()));
    if (m_sheet_modes[i].hit && HasSheets() && i != m_sheet_mode) {
      m_sheet_mode = static_cast<SheetView::Mode>(i);
      SheetView::Choose(*m_state.midi, m_sheet_mode);
    }
  }

  m_combos_button.Update(MouseInfo(Mouse()));
  if (m_combos_button.hit) {
    m_combos_on = !m_combos_on;
    TrackStore::SetPianoCommands(*m_state.midi, m_combos_on);
  }

  for (int mode = 0; mode < Track::ModeCount; ++mode) {
    if (!m_apply_all[mode].hit || (together && TrackStore::IsLearning(static_cast<Track::Mode>(mode))))
      continue;

    for (size_t i = 0; i < m_track_tiles.size(); ++i)
      m_track_tiles[i].SetMode(static_cast<Track::Mode>(mode));

    // Those that are shown now differ, as far as they can
    for (size_t i = 0; i < m_track_tiles.size(); ++i)
      DistinctColor(i, false);
  }

  bool play_requested = started || IsKeyPressed(KeyEnter) || m_continue_button.hit;
  // The host starts it, for this one too
  if (play_requested && !started && Ensemble::CanCue(m_state.song_path)) {
    Ensemble::Cue();
    play_requested = false;
  }
  if (play_requested) {

    m_devices.StopPreviews(m_state);
    if (m_state.midi_out)
      m_state.midi_out->Reset();
    if (m_state.midi_in)
      m_state.midi_in->Reset();

    m_devices.KeepKeyboard(m_state);
    KeepTracks();
    ChangeState(new PlayingState(m_state));

    return;
  }

  if (IsKeyPressed(KeyDown) || IsKeyPressed(KeyRight)) {
    m_current_page++;

    if (m_current_page == m_page_count)
      m_current_page = 0;
  }

  if (IsKeyPressed(KeyUp) || IsKeyPressed(KeyLeft)) {
    m_current_page--;

    if (m_current_page < 0)
      m_current_page += m_page_count;
  }

  m_tooltip = "";

  if (m_volume.Hovering())
    m_tooltip = "Drag to change how loud notes are played.";

  if (m_slower.hovering || m_faster.hovering)
    m_tooltip = "How fast the song is played. Left and Right change it while playing.";
  if (m_speed_box.hovering)
    m_tooltip = "Click for the song's own speed (100%).";

  if (m_fullscreen.Hovering())
    m_tooltip = m_fullscreen.Tooltip();

  if (m_home_button.Hovering())
    m_tooltip = "Go to the song library.";

  if (m_back_button.hovering)
    m_tooltip = "Return to the song library.";

  if (m_exit_button.hovering)
    m_tooltip = "Exit Linthesia.";

  if (!m_network.Tooltip().empty())
    m_tooltip = m_network.Tooltip();

  if (m_learn_button.hovering)
    m_tooltip = "The hardest parts, and those that come back.";

  if (!m_devices.Tooltip().empty())
    m_tooltip = m_devices.Tooltip();

  for (const ButtonState &b : m_sheet_modes)
    if (b.hovering)
      m_tooltip = HasSheets() ? "How sheet music is shown while this song is played. F7 changes it then."
                                          : "Sheet music needs MuseScore 4: see Help, Sheet.";

  if (m_sheet_shown && m_sheet_button.hovering)
    m_tooltip = m_sheet_all ? "Sheet music has all but hidden tracks."
                            : "Sheet music only has the piano.";

  if (m_combos_button.hovering)
    m_tooltip = m_combos_on ? "Lowest key with the next white keys pauses, restarts or closes. Off for songs that need them."
                            : "The lowest key and the next ones are only notes, for this song.";

  if (m_continue_button.hovering)
    m_tooltip = Ensemble::Hosting() || Ensemble::CanCue(m_state.song_path) ? "Counts in and starts the song on every device." :
                Ensemble::IsPlaying(m_state.song_path) ? "Join in where the others are." :
                Ensemble::Following() ? "Play it alone, until the host starts it." :
                "Click to begin playing with these settings.";

  if (m_keep_button.hovering)
    m_tooltip = !m_kept_message.empty() ? m_kept_message : m_song_kept ? "It's in My Music." :
                "Saves the song in My Music, to play it any time.";

  if (m_anyone_button.hovering)
    m_tooltip = "Whether those that joined may start and pause the song for all too.";

  for (int i = 0; i < Track::ModeCount; ++i) {
    if (m_apply_all[i].hovering && m_together_row && TrackStore::IsLearning(static_cast<Track::Mode>(i)))
      m_tooltip = "Learning waits for you, which an ensemble can't: You Play instead.";
    else if (m_apply_all[i].hovering)
      m_tooltip = ModeTooltip(static_cast<Track::Mode>(i));
  }

  // Stays up until the user changes the mode (or points at something else)
  // Said before it's noticed while playing. A silent output first: the
  // game falls back to it while FluidSynth isn't there yet.
  if (m_tooltip.empty() && m_state.midi_out && Devices::IsSilent(m_state.midi_out->GetDeviceDescription().name))
    m_tooltip = "Midi Through makes no sound: choose FluidSynth or another Output above to hear the song.";
  if (m_tooltip.empty() && !TrackStore::HasPiano(m_state.midi_in)) {
    vector<Track::Properties> tracks = BuildTrackProperties();
    if (TrackStore::MakeAutomatic(tracks))
      m_tooltip = "No piano connected: the song will be played automatically.";
  }

  // Our delta milliseconds on the first frame after we seek down to the
  // first note is extra long because the seek takes a while.  By skipping
  // the "Play" that update, we don't have an artificially fast-forwarded
  // start.
  if (!m_first_update_after_seek) {
    const microseconds_t delta = static_cast<microseconds_t>(GetDeltaMicroseconds());
    PlayTrackPreview(delta);

    m_preview_left -= delta;
    if (m_preview_on && (m_preview_left <= 0 || m_state.midi->IsSongOver()))
      StopTrackPreview();
  }

  m_first_update_after_seek = false;

  // Do hit testing on each tile button on this page
  size_t start = m_current_page * m_tiles_per_page;
  size_t end = min( static_cast<size_t>((m_current_page+1) * m_tiles_per_page), m_track_tiles.size() );
  for (size_t i = start; i < end; ++i) {

    TrackTile &t = m_track_tiles[i];

    MouseInfo mouse = MouseInfo(Mouse());
    mouse.x -= t.GetX();
    mouse.y -= t.GetY();

    const Track::Mode was_mode = t.GetMode();
    t.Update(mouse);

    // Shown again, or another color: not one another shown track has
    if (t.HitColor() || (!TrackStore::IsShown(was_mode) && TrackStore::IsShown(t.GetMode())))
      DistinctColor(i, t.HitColor());

    if (t.HoveringGuessedHand())
      m_tooltip = "* The file doesn't say which hand this is, so it's guessed by how high its notes are.";

    if (t.HoveredMode() >= 0)
      m_tooltip = ModeTooltip(static_cast<Track::Mode>(t.HoveredMode()));

    // Only hovered when it can be changed
    if (t.ButtonInstrument().hovering)
      m_tooltip = SongInstrument::Name(m_state.midi->Tracks()[t.GetTrackId()]) +
                  (SongInstrument::InFile(m_state.song_path) ? ". Click for another: it's kept in the song's file."
                                                             : ". Click for another: the game remembers it, and the file stays as it is.");

    if (t.ButtonLink().hovering)
      m_tooltip = SongInstrument::Linked(*m_state.midi)
                  ? "Linked: both hands play one instrument, and a voice chosen on the piano goes to both. Click to untie them."
                  : "Each hand has its own instrument, and a voice chosen on the piano goes to the hands you play. Click to link them.";

    if (t.HitLink()) {
      StopTrackPreview();
      KeepTracks();
      const string why = SongInstrument::SetLinked(m_state.song_path, *m_state.midi, !SongInstrument::Linked(*m_state.midi));
      if (!why.empty())
        m_tooltip = why;
      // Its channels again, as they now are
      ReadSongAgain();
      return;
    }

    if (t.HitInstrument()) {
      StopTrackPreview();
      m_instrument_track = static_cast<int>(t.GetTrackId());
      m_instrument_error = "";
      m_instrument_changed = SongInstrument::Changed(m_state.song_path, *m_state.midi, t.GetTrackId());
      m_any_instrument_changed = SongInstrument::AnyChanged(m_state.song_path, *m_state.midi);
      return;
    }

    if (t.ButtonPreview().hovering) {
      if (t.IsPreviewOn())
        m_tooltip = "Stop the sample.";

      else
        m_tooltip = "Hear the first few seconds of this track.";
    }

    if (t.ButtonColor().hovering)
        m_tooltip = "Pick a color for this track's notes.";

    if (t.ButtonRetry().hovering) {
      if (t.IsRetryOn())
        m_tooltip = "Ignore failed tempo blocks.";

      else
        m_tooltip = "Repeat failed tempo blocks.";
    }

    if (t.HasSplitButton() && t.ButtonSplit().hovering)
      m_tooltip = t.IsSplit() ? "Make it one track again." : "Make a track for each hand, split at middle C.";

    if (t.IsSplit() && (t.ButtonSplitLower().hovering || t.ButtonSplitHigher().hovering))
      m_tooltip = "The lowest note of the right hand.";

    // These make new tiles
    const int middle_c = 60;
    if (t.HitSplit()) {
      if (t.IsSplit())
        SplitHands(m_state.midi->SplitTrack(), -1);
      else
        SplitHands(t.GetTrackId(), middle_c);
      return;
    }

    if (t.SplitStep() != 0) {
      SplitHands(m_state.midi->SplitTrack(), m_state.midi->SplitNote() + t.SplitStep());
      return;
    }

    if (t.HitPreviewButton()) {

      m_devices.StopPreviews(m_state);
      if (m_state.midi_out)
        m_state.midi_out->Reset();

      if (t.IsPreviewOn()) {

        // Turn off any other preview modes
        for (size_t j = 0; j < m_track_tiles.size(); ++j) {
          if (i == j)
            continue;

          m_track_tiles[j].TurnOffPreview();
        }

        const microseconds_t PreviewLeadIn  = 25000;
        const microseconds_t PreviewLeadOut = 25000;

        m_preview_on = true;
        m_preview_left = SampleLength;
        m_preview_track_id = t.GetTrackId();
        m_state.midi->Reset(PreviewLeadIn, PreviewLeadOut);
        PlayTrackPreview(0);

        // Find the first note in this track so we can skip right to the good part.
        microseconds_t additional_time = -PreviewLeadIn, first_note = 0;
        const MidiTrack &track = m_state.midi->Tracks()[m_preview_track_id];
        for (size_t i = 0; i < track.Events().size(); ++i) {

          const MidiEvent &ev = track.Events()[i];
          if (ev.Type() == MidiEventType_NoteOn && ev.NoteVelocity() > 0) {
            first_note = track.EventUsecs()[i];
            additional_time += first_note - m_state.midi->GetDeadAirStartOffsetMicroseconds() - 1;
            break;
          }
        }

        // With its instrument, which was skipped, or just chosen
        if (m_state.midi_out) {
          const size_t preview = m_preview_track_id;
          Synths::SendPrograms(*m_state.midi_out, *m_state.midi, first_note, [preview](size_t t) { return t == preview; });
        }

        PlayTrackPreview(additional_time);
        m_first_update_after_seek = true;
      }

      else
        m_preview_on = false;
    }
  }
}

void TrackSelectionState::StopTrackPreview() {

  m_preview_on = false;
  for (size_t i = 0; i < m_track_tiles.size(); ++i)
    m_track_tiles[i].TurnOffPreview();

  if (m_state.midi_out)
    m_state.midi_out->Reset();
}

void TrackSelectionState::PlayTrackPreview(microseconds_t delta_microseconds) {

  if (!m_preview_on)
    return;

  MidiEventListWithTrackId evs = m_state.midi->Update(delta_microseconds);

  for (MidiEventListWithTrackId::const_iterator i = evs.begin(); i != evs.end(); ++i) {
    MidiEvent ev = i->second;

    if (i->first != m_preview_track_id)
      continue;

    if (m_state.midi_out) {
      if (ev.Type() == MidiEventType_NoteOn)
        ev.SetVelocity(VolumeSlider::Velocity(ev.NoteVelocity(), m_state.base_volume));
      m_state.midi_out->Write(ev);
    }
  }
}

void TrackSelectionState::Draw(Renderer &renderer) const {
  if (m_instrument_track >= 0) {
    DrawInstruments(renderer);
    return;
  }

  Header::Draw(renderer, GetTexture(TitleLogo, true), GetTexture(TitleIcon, true), GetStateWidth());
  m_home_button.Draw(renderer);
  m_fullscreen.Draw(renderer);
  Layout::DrawIconButton(renderer, m_exit_button, Layout::IconExit, "");
  m_network.Draw(renderer);

  m_volume.Draw(renderer, m_state.base_volume);

  Layout::DrawArrowButton(renderer, m_slower, false);
  Layout::DrawTextButton(renderer, m_speed_box, STRING(m_state.song_speed << "% Speed"));
  Layout::DrawArrowButton(renderer, m_faster, true);
  const string volume_text = STRING(static_cast<int>(m_state.base_volume * 100 + 0.5) << "% Volume");
  TextWriter volume(GetStateWidth() - Layout::ScreenMarginX - VolumeSlider::Width - 14 -
                    TextWriter::Width(volume_text, 14), 17, renderer, false, 14);
  volume << volume_text;

  // And how long it lasts, at the speed it's played at
  const int speed = max(10, m_state.song_speed);
  const string length = STRING("  " << FormatDuration(m_state.midi->GetSongLengthInMicroseconds() / speed * 100));
  const int title_width = m_network.Left() - 12 - Layout::ScreenMarginX - TextWriter::Width(length, 14);
  int song_size = Layout::TitleFontSize;
  const string song = Layout::Fit(m_state.song_title, title_width, song_size, 14);
  TextWriter song_title(Layout::ScreenMarginX, Layout::ScreenMarginY - song_size - 10, renderer, false, song_size);
  song_title << song;
  TextWriter song_length(Layout::ScreenMarginX + TextWriter::Width(song, song_size), Layout::ScreenMarginY - 14 - 12,
                         renderer, false, 14);
  song_length << Text(length, Gray);
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), Layout::ScreenMarginY);

  m_devices.Draw(renderer);
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), DevicesRuleY);

  TextWriter apply(Layout::ScreenMarginX, ApplyAllY + ApplyAllHeight / 2 - 18, renderer, false, 15);
  apply << Text("All tracks", Gray);
  TextWriter apply_how(Layout::ScreenMarginX, ApplyAllY + ApplyAllHeight / 2 + 2, renderer, false, 12);
  apply_how << Text("are played", Gray);

  // Highlight the mode all of the tracks have, if it's the same one
  bool same_mode = !m_track_tiles.empty();
  for (size_t i = 1; i < m_track_tiles.size(); ++i)
    same_mode = same_mode && m_track_tiles[i].GetMode() == m_track_tiles[0].GetMode();

  for (int i = 0; i < Track::ModeCount; ++i) {
    const Track::Mode mode = static_cast<Track::Mode>(i);
    const ButtonState &b = m_apply_all[i];

    // Nothing waits in an ensemble
    const bool offered = !m_together_row || !TrackStore::IsLearning(mode);
    Layout::DrawButtonBox(renderer, b, same_mode && m_track_tiles[0].GetMode() == mode, offered);
    if (offered) {
      TileIcons::DrawMode(renderer, b.x + b.w / 2 - TileIcons::ModeWidth / 2, b.y + 5, mode);
      Layout::DrawFitted(renderer, ModeLabels[i], b.x + 4, b.x + b.w - 4, b.y + b.h - 11, 12);
    }
    else
      Layout::DrawFitted(renderer, "Not here", b.x + 4, b.x + b.w - 4, b.y + b.h / 2, 12);
  }

  if (m_sheet_row) {
    const static char *Names[SheetView::ModeCount] = { "Off", "Above notes", "Instead of notes", "Sheet only" };
    TextWriter sheet(Layout::ScreenMarginX, SheetRowY + SheetRowHeight / 2 - 11, renderer, false, 15);
    sheet << Text("Sheet", Gray);
    for (int i = 0; i < SheetView::ModeCount; ++i) {
      if (HasSheets())
        Layout::DrawChoice(renderer, m_sheet_modes[i], Names[i], i == m_sheet_mode);
      else
        Layout::DrawTextButton(renderer, m_sheet_modes[i], Names[i], false, false);
    }
  }
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), TracksRuleY());
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), GetStateHeight() - Layout::ScreenMarginY);

  DrawTogether(renderer);
  Layout::DrawIconButton(renderer, m_continue_button, Layout::IconPlay,
                         Ensemble::Hosting() || Ensemble::CanCue(m_state.song_path) ? "Start for all" :
                         Ensemble::IsPlaying(m_state.song_path) ? "Join in" :
                         Ensemble::Following() ? "Practice" : "Play Song",
                         Ensemble::Hosting() || Ensemble::CanCue(m_state.song_path));
  Layout::DrawIconButton(renderer, m_learn_button, Layout::IconLearn, "Learn");
  Layout::DrawIconButton(renderer, m_back_button, Layout::IconBack, "Back");
  if (m_sheet_shown)
    Layout::DrawTextButton(renderer, m_sheet_button, m_sheet_all ? "Sheet: all tracks" : "Sheet: piano only", m_sheet_all);
  Layout::DrawTextButton(renderer, m_combos_button, m_combos_on ? "Key combos: on" : "Key combos: off", m_combos_on);

  // Write our page count on the screen
  // Centered between the two buttons, and as large as fits there
  const int text_left = m_combos_button.x + m_combos_button.w + 12;
  const int text_width = m_learn_button.x - 12 - text_left, text_x = text_left + text_width / 2;
  // With one page there's nothing to turn to
  const string page_text = m_page_count <= 1 ? "" : STRING("Page " << (m_current_page+1) << " of " <<
                                  m_page_count << " (arrow keys change page)");

  int page_size = Layout::ButtonFontSize;
  while (page_size > 9 && TextWriter::Width(page_text, page_size) > text_width)
    --page_size;

  TextWriter pagination(text_x, GetStateHeight() - Layout::SmallFontSize - 30,
                        renderer, true, page_size);
  pagination << Text(page_text, Gray);

  // In two lines, where one would have to be tiny
  const int tooltip_y = GetStateHeight() - Layout::SmallFontSize - 54;
  int tooltip_size = Layout::ButtonFontSize;
  while (tooltip_size > 12 && TextWriter::Width(m_tooltip, tooltip_size) > text_width)
    --tooltip_size;
  vector<string> lines(1, m_tooltip);
  if (TextWriter::Width(m_tooltip, tooltip_size) > text_width) {
    size_t cut = m_tooltip.rfind(' ', m_tooltip.size() / 2 + 6);
    if (cut != string::npos)
      lines = { m_tooltip.substr(0, cut), m_tooltip.substr(cut + 1) };
    for (const string &line : lines)
      while (tooltip_size > 9 && TextWriter::Width(line, tooltip_size) > text_width)
        --tooltip_size;
  }
  for (size_t i = 0; i < lines.size(); ++i) {
    TextWriter tooltip(text_x, tooltip_y + (lines.size() > 1 ? static_cast<int>(i) * 16 - 10 : 0),
                       renderer, true, tooltip_size);
    tooltip << lines[i];
  }

  Tga *buttons = GetTexture(InterfaceButtons);
  Tga *box = GetTexture(TrackPanel);

  // Draw each track tile on the current page
  size_t start = m_current_page * m_tiles_per_page;
  size_t end = min(static_cast<size_t>((m_current_page+1) * m_tiles_per_page), m_track_tiles.size());

  for (size_t i = start; i < end; ++i) {
    m_track_tiles[i].Draw(renderer, m_state.midi, buttons, box, GetTexture(InstrumentIcons, true));
    DrawPlayers(renderer, m_track_tiles[i]);
  }

  m_network.DrawPanel(renderer);
}

// The others may have no MuseScore, as on Android. What comes with the game
// they have themselves.
void TrackSelectionState::ShareSheet() {
  if (m_sheet_sent || !Ensemble::Hosting() || !Ensemble::IsShared(m_state.song_path))
    return;
  if (m_sheet_job && !m_sheet_job->IsDone())
    return;
  const Notation::Score score = SheetView::ScoreOf(*m_state.midi, m_state.track_properties);
  if (!SheetJob::IsBundled(score)) {
    if (SheetJob::IsKept(score))
      Ensemble::ShareSheet(SheetJob::Key(score));
    else if (!m_sheet_job && SheetMusic::Available()) {
      m_sheet_job = SheetJob::Start(score);
      return;
    }
    // Maybe it's found later on
    else if (SheetMusic::IsSearching())
      return;
  }
  m_sheet_sent = true;
}

// What's played by hand here
set<size_t> TrackSelectionState::OwnPart() const {
  set<size_t> tracks;
  // Without a piano they'll be played automatically
  if (!TrackStore::HasPiano(m_state.midi_in))
    return tracks;
  for (const TrackTile &tile : m_track_tiles) {
    const Track::Mode mode = tile.GetMode();
    if (mode == Track::ModeYouPlay || mode == Track::ModeYouPlaySilently ||
        mode == Track::ModeLearning || mode == Track::ModeLearningSilently)
      tracks.insert(tile.GetTrackId());
  }
  return tracks;
}

string TrackSelectionState::TogetherWho() const {
  const string host = Ensemble::HostName();
  if (Ensemble::Hosting())
    return Ensemble::AnyoneStarts() ? "You're the host. Anyone can start and pause." :
                                      "You're the host: you start the song for all.";
  if (!Net::LocalSession().Connected())
    return "Connecting to " + host + "...";
  if (!Ensemble::IsShared(m_state.song_path))
    return "Waiting for " + host + " to open a song.";
  if (Ensemble::IsPlaying(m_state.song_path))
    return host + " is playing. Join in at any time.";
  if (Ensemble::CanCue(m_state.song_path))
    return "Anyone can start and pause the song for all.";
  return Ensemble::AnyoneStarts() ? "Waiting for " + host + " to come back to the song." :
                                    host + " starts the song for all. Choose what you play.";
}

// In a session, what comes of the mode that's chosen: it depends on the
// others too, and on what's connected
string TrackSelectionState::EffectOf(const TrackTile &tile) const {
  if (!Ensemble::Hosting() && !Ensemble::Following())
    return "";
  const Track::Mode mode = tile.GetMode();
  const bool chosen = TrackStore::IsPlayedByUser(mode);
  string others;
  bool mine = false;
  const vector<Ensemble::Player> players = Ensemble::PlayersOf(tile.GetTrackId(), m_state.midi->Tracks().size());
  for (const Ensemble::Player &player : players) {
    if (player.name == "You" && !mine && chosen)
      mine = true;
    else
      others += (others.empty() ? "" : ", ") + player.name;
  }

  if (chosen && !TrackStore::HasPiano(m_state.midi_in))
    return others.empty() ? "No piano here: plays by itself" : "No piano here: " + others + " plays it";
  if (chosen) {
    const string learning = TrackStore::IsLearning(mode) ? ": Learning is off here" : "";
    return (others.empty() ? "You play it" : "You and " + others + " play it") + learning;
  }
  if (!others.empty())
    return others + (others.find(", ") == string::npos ? " plays it" : " play it");
  if (mode == Track::ModeNotPlayed)
    return "";
  if (Ensemble::Hosting())
    return "By itself, from this device";
  return Ensemble::Hears() ? "By itself, here and from the host" : "By itself, from the host's device";
}

// Everyone's. Several may play the same: it's shown on the track.
string TrackSelectionState::TogetherParts() const {
  string all = "You: " + Ensemble::PartName(*m_state.midi, OwnPart());
  for (const Ensemble::Player &player : Ensemble::Others())
    all += "  \u00B7  " + player.name + ": " +
           (player.away ? "away" : player.free_play ? "in Free Play" : player.part.empty() ? "not ready" : player.part);
  return all;
}

// Who plays it: an outline of their color, and their names on its edge
void TrackSelectionState::DrawPlayers(Renderer &renderer, const TrackTile &tile) const {
  const vector<Ensemble::Player> players = Ensemble::PlayersOf(tile.GetTrackId(), m_state.midi->Tracks().size());
  if (players.empty())
    return;
  const int x = tile.GetX(), y = tile.GetY(), w = tile.GetW(), h = TrackTileHeight, line = 3;
  renderer.ForceTexture(0);
  // Shared by as many as chose it
  const int count = static_cast<int>(players.size());
  for (int i = 0; i < count; ++i) {
    const int from = x + w * i / count, to = x + w * (i + 1) / count;
    renderer.SetColor(Layout::PlayerColor(players[i].color));
    renderer.DrawQuad(from, y - line, to - from, line);
    renderer.DrawQuad(from, y + h, to - from, line);
    if (i == 0)
      renderer.DrawQuad(x - line, y - line, line, h + 2*line);
    if (i == count - 1)
      renderer.DrawQuad(x + w, y - line, line, h + 2*line);
  }
  renderer.SetColor(White);

  int tag_x = x + 12;
  for (const Ensemble::Player &player : players) {
    const int room = x + w - 12 - tag_x;
    if (room < 40)
      break;
    tag_x += Layout::DrawTag(renderer, tag_x, y - 11, player.name, Layout::PlayerColor(player.color), min(room, 160)) + 6;
  }
}

void TrackSelectionState::DrawTogether(Renderer &renderer) const {
  if (!m_together_row)
    return;
  const int y = TogetherY(), x = Layout::ScreenMarginX + DeviceStrip::LabelWidth;
  const int right = m_anyone_button.w > 0 ? m_anyone_button.x - 12 : m_keep_button.w > 0 ? m_keep_button.x - 12 : GetStateWidth() - Layout::ScreenMarginX;

  TextWriter label(Layout::ScreenMarginX, y + TogetherHeight / 2 - 11, renderer, false, 15);
  label << Text("Ensemble", Gray);

  const auto line = [&](const string &text, int line_y, int size, SDL_Color color) {
    const string fitted = Layout::Fit(text, right - x, size, 10);
    TextWriter writer(x, line_y, renderer, false, size);
    writer << Text(fitted, color);
  };
  line(TogetherWho(), y, 14, White);
  line(TogetherParts(), y + 20, 13, Gray);

  if (m_keep_button.w > 0)
    Layout::DrawTextButton(renderer, m_keep_button, m_song_kept ? "In My Music" : "Keep the song", false, !m_song_kept);
  if (m_anyone_button.w > 0)
    Layout::DrawTextButton(renderer, m_anyone_button, Ensemble::AnyoneStarts() ? "Anyone can start and pause: on" : "Anyone can start and pause: off",
                           Ensemble::AnyoneStarts());
}

// Three columns of them, below the title
void TrackSelectionState::UpdateInstruments() {
  const vector<int> &choices = SongInstrument::Choices();
  // Four on a wide screen, and as tall as fits
  const int columns = GetStateWidth() >= 1000 ? 4 : 3, gap = 8;
  const int rows = static_cast<int>(choices.size() + columns - 1) / columns;
  const int height = max(34, min(64, (GetStateHeight() - Layout::ScreenMarginY - 30 - 90) / rows - 6));
  const int width = min(300, (GetStateWidth() - 2*Layout::ScreenMarginX - (columns - 1)*gap) / columns);
  const int left = (GetStateWidth() - columns*width - (columns - 1)*gap) / 2;
  const int top = max(Layout::ScreenMarginY + 30, (GetStateHeight() - rows*(height + 6) - 60) / 2);
  m_instrument_buttons.clear();
  for (size_t i = 0; i < choices.size(); ++i)
    m_instrument_buttons.push_back(ButtonState(left + static_cast<int>(i / rows) * (width + gap),
                                               top + static_cast<int>(i % rows) * (height + 6), width, height));
  // Below them, in the middle
  const int buttons_y = top + rows*(height + 6) + 14, buttons_left = GetStateWidth()/2 - (180 + 220 + 110 + 2*10)/2;
  m_instrument_revert = ButtonState(buttons_left, buttons_y, 180, 32);
  m_instrument_revert_all = ButtonState(buttons_left + 190, buttons_y, 220, 32);
  m_instrument_cancel = ButtonState(buttons_left + 420, buttons_y, 110, 32);

  const MouseInfo mouse = MouseInfo(Mouse());
  m_instrument_cancel.Update(mouse);
  m_instrument_revert.Update(mouse);
  m_instrument_revert_all.Update(mouse);
  for (ButtonState &b : m_instrument_buttons)
    b.Update(mouse);

  if (IsKeyPressed(KeyEscape) || m_instrument_cancel.hit) {
    m_instrument_track = -1;
    return;
  }

  const size_t track = static_cast<size_t>(m_instrument_track);

  // What the song has, again: read again, as it's gone from what's played
  if ((m_instrument_changed && m_instrument_revert.hit) || (m_any_instrument_changed && m_instrument_revert_all.hit)) {
    m_instrument_error = m_instrument_revert.hit ? SongInstrument::Revert(m_state.song_path, track, *m_state.midi)
                                                 : SongInstrument::RevertAll(m_state.song_path, *m_state.midi);
    if (!m_instrument_error.empty())
      return;
    m_instrument_track = -1;
    ReadSongAgain();
    return;
  }

  for (size_t i = 0; i < choices.size(); ++i) {
    if (!m_instrument_buttons[i].hit)
      continue;
    if (choices[i] != m_state.midi->Tracks()[track].InstrumentId())
      m_instrument_error = SongInstrument::Set(m_state.song_path, *m_state.midi, track, choices[i]);
    if (!m_instrument_error.empty())
      return;
    // Changed as it's played, too: only the tiles are made again
    m_instrument_track = -1;
    m_state.track_properties = BuildTrackProperties();
    Init();
    m_current_page = max(0, min(m_current_page, m_page_count - 1));
    return;
  }
}

void TrackSelectionState::DrawInstruments(Renderer &renderer) const {
  Header::DrawLogo(renderer, GetTexture(TitleLogo, true), GetTexture(TitleIcon, true));
  if (m_instrument_buttons.empty())
    return;

  const MidiTrack &track = m_state.midi->Tracks()[static_cast<size_t>(m_instrument_track)];
  string hand = track.HandLabel();
  if (!hand.empty() && hand.back() == '?')
    hand.erase(hand.size() - 1);
  // In one piece, as it's centered
  const string text = "Instrument of " + (hand.empty() ? string("this track") : "the " + StringLower(hand));
  TextWriter title(GetStateWidth() / 2, m_instrument_buttons[0].y - 52, renderer, true, Layout::TitleFontSize);
  title << text;
  int now_size = 14;
  const string now = Layout::Fit("Now: " + SongInstrument::Name(track), GetStateWidth() - 2*Layout::ScreenMarginX, now_size, 10);
  TextWriter now_text(GetStateWidth() / 2, m_instrument_buttons[0].y - 24, renderer, true, now_size);
  now_text << Text(now, Gray);

  const vector<int> &choices = SongInstrument::Choices();
  const Tga *icons = GetTexture(InstrumentIcons, true);
  for (size_t i = 0; i < choices.size(); ++i)
    InstrumentIcon::DrawButton(renderer, icons, m_instrument_buttons[i], choices[i],
                               InstrumentNames[choices[i]], choices[i] == track.InstrumentId());
  Layout::DrawTextButton(renderer, m_instrument_revert, "As in the song", false, m_instrument_changed);
  Layout::DrawTextButton(renderer, m_instrument_revert_all, "All tracks as in the song", false, m_any_instrument_changed);
  Layout::DrawTextButton(renderer, m_instrument_cancel, "Cancel");

  TextWriter error(GetStateWidth() / 2, m_instrument_cancel.y + 44, renderer, true, 14);
  error << m_instrument_error;
}

// Of its file, which changed: the hands stay split, and the tracks as they were chosen
void TrackSelectionState::ReadSongAgain() {
  Midi *again = 0;
  try {
    again = new Midi(Midi::ReadFromFile(m_state.song_path));
  }
  catch (...) {
    m_tooltip = "The song couldn't be read again.";
    return;
  }
  SongInstrument::ApplyRemembered(*again);
  if (m_state.midi->IsSplit())
    again->Split(m_state.midi->SplitTrack(), m_state.midi->SplitNote());
  SongInstrument::ApplyHands(*again);

  const vector<Track::Properties> tracks = BuildTrackProperties();
  if (again->Tracks().size() != tracks.size()) {
    delete again;
    m_tooltip = "The song changed too much to go on with it.";
    return;
  }
  delete m_state.midi;
  m_state.midi = again;
  m_state.track_properties = tracks;
  Init();
  m_current_page = max(0, min(m_current_page, m_page_count - 1));
}

// Of a tile, so that no other shown track has the same one. Further on in
// turn, if it was just chosen, or else the first one free.
void TrackSelectionState::DistinctColor(size_t tile, bool onwards) {
  TrackTile &t = m_track_tiles[tile];
  if (!TrackStore::IsShown(t.GetMode()))
    return;
  vector<Track::Properties> tracks = BuildTrackProperties();
  const size_t id = t.GetTrackId();
  Track::TrackColor color = t.GetColor();
  if (onwards)
    for (int tries = 0; tries < Track::UserSelectableColorCount &&
                        TrackStore::FreeColor(tracks, id, color) != color; ++tries)
      color = static_cast<Track::TrackColor>((color + 1) % Track::UserSelectableColorCount);
  else
    color = TrackStore::FreeColor(tracks, id, color);
  t.SetColor(color);
}

// For the song, in the profile, however it's left: and so the colors of the hands for the next songs
// The part of this device in an ensemble, for the next song
void KeepRoles(const Midi &midi, const vector<Track::Properties> &tracks) {
  map<string, int> roles;
  for (const auto &role : TrackStore::RolesOf(midi, tracks))
    roles[role.first] = role.second;
  Ensemble::SetRoles(roles);
}

void TrackSelectionState::KeepTracks() {
  m_state.track_properties = BuildTrackProperties();
  TrackStore::Save(*m_state.midi, m_state.track_properties);
  KeepRoles(*m_state.midi, m_state.track_properties);
}
