// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "TitleState.h"
#include "LearnState.h"
#include "TrackSelectionState.h"

#include "Version.h"
#include "CompatibleSystem.h"

#include "MenuLayout.h"
#include "UserSettings.h"
#include "StringUtil.h"
#include "FileSelector.h"
#include "Renderer.h"
#include "Textures.h"
#include "GameState.h"
#include "SongLibState.h"
#include "MyMusic.h"
#include "VolumeSlider.h"

#include "libmidi/Midi.h"
#include "libmidi/MidiUtil.h"
#include "MidiComm.h"

using namespace std;

const static string OutputKeySpecialDisabled = "[no output device]";
const static string InputKeySpecialDisabled = "[no input device]";


// The tiles are centered between the two rules
static int TilesSpacing(int height) {
  const int available = height - 2 * Layout::ScreenMarginY - 24 - StringTileHeight;
  return min(available / 3, 110);
}

static int TilesY(int height) {
  return (height - StringTileHeight - 3 * TilesSpacing(height)) / 2;
}

TitleState::~TitleState() {

   if (m_output_tile) delete m_output_tile;
   if (m_input_tile) delete m_input_tile;
   if (m_file_tile) delete m_file_tile;
   if (m_keyboard_size_tile) delete m_keyboard_size_tile;
}

MidiCommOut *TitleState::OpenLastOutput() {

  const string last = UserSetting::Get(OUTPUT_DEVICE_KEY, "");
  const MidiCommDescriptionList devices = MidiCommOut::GetDeviceList();

  // Try to find the previously used device
  for (MidiCommDescriptionList::const_iterator it = devices.begin(); it != devices.end(); ++it) {
    if (it->name == last)
      return new MidiCommOut(it->id);
  }

  // Next, if we couldn't find a previously used device,
  // use the first one
  if (last != OutputKeySpecialDisabled && devices.size() > 0)
    return new MidiCommOut(devices[0].id);

  return 0;
}

MidiCommIn *TitleState::OpenLastInput() {

  const string last = UserSetting::Get(INPUT_DEVICE_KEY, "");
  const MidiCommDescriptionList devices = MidiCommIn::GetDeviceList();

  for (MidiCommDescriptionList::const_iterator it = devices.begin(); it != devices.end(); ++it) {
    if (it->name != last)
      continue;

    try {
      return new MidiCommIn(it->id);
    }
    catch (MidiErrorCode) {
      return 0;
    }
  }

  return 0;
}

// Was it unplugged, or restarted, since it was opened?
static bool IsThere(const MidiCommDescription &device, const MidiCommDescriptionList &devices) {
  for (MidiCommDescriptionList::const_iterator it = devices.begin(); it != devices.end(); ++it)
    if (it->name == device.name && it->client == device.client && it->port == device.port)
      return true;

  return false;
}

void TitleState::UseLastDevices(SharedState &state) {
  MidiCommOut::UpdateDeviceList();
  MidiCommIn::UpdateDeviceList();

  if (state.midi_out && !IsThere(state.midi_out->GetDeviceDescription(), MidiCommOut::GetDeviceList())) {
    delete state.midi_out;
    state.midi_out = 0;
  }
  if (!state.midi_out)
    state.midi_out = OpenLastOutput();

  if (state.midi_in && !IsThere(state.midi_in->GetDeviceDescription(), MidiCommIn::GetDeviceList())) {
    delete state.midi_in;
    state.midi_in = 0;
  }
  if (!state.midi_in)
    state.midi_in = OpenLastInput();

  state.keyboard = Keyboard::GetKeyboardDefaults(KeyboardSize(UserSetting::Get(KEYBOARD_SIZE_KEY, "")));
}

void TitleState::Init() {

   m_state.from_library = m_state.from_learn = false;

   m_back_button = Layout::BottomLeft(0, GetStateHeight());
   m_home_button.PlaceAtBottom(GetStateHeight());
   m_exit_button = Layout::BottomLeft(1, GetStateHeight());
   m_continue_button = Layout::BottomRight(0, GetStateWidth(), GetStateHeight());
   m_learn_button = Layout::BottomRight(1, GetStateWidth(), GetStateHeight());

   m_profile.SetCompact();
   m_appearance.Resize(GetStateWidth(), GetStateHeight());
   m_profile.Resize(GetStateWidth(), GetStateHeight());

   m_keyboard_size = KeyboardSize(UserSetting::Get(KEYBOARD_SIZE_KEY, ""));

   // midi_out could be in one of three states right now:
   //    1. We just started and were passed a null MidiCommOut pointer
   // Or, we're returning from track selection either with:
   //    2. a null MidiCommOut because the user didn't want any output, or
   //    3. a valid MidiCommOut we constructed previously.
   if (!m_state.midi_out)
      m_state.midi_out = OpenLastOutput();

   // If the previously used input isn't there, disabling it
   // by default (i.e. leaving it null) is completely acceptable.
   if (!m_state.midi_in)
      m_state.midi_in = OpenLastInput();

   int output_device_id = -1;
   if (m_state.midi_out) {
     output_device_id = m_state.midi_out->GetDeviceDescription().id;
     m_state.midi_out->Reset();
   }

   int input_device_id = -1;
   if (m_state.midi_in) {
     input_device_id = m_state.midi_in->GetDeviceDescription().id;
     m_state.midi_in->Reset();
   }

   const int initial_y = TilesY(GetStateHeight());
   const int each_y = TilesSpacing(GetStateHeight());

   m_file_tile = new StringTile((GetStateWidth() - StringTileWidth) / 2,
                                initial_y + each_y*0,
                                GetTexture(EmptyBox));

   m_file_tile->SetString(m_state.song_title);
   // As long as it lasts at the speed it's going to be played at
   const int speed = max(10, m_state.song_speed);
   m_file_tile->SetDetail(FormatDuration(m_state.midi->GetSongLengthInMicroseconds() / speed * 100) +
                          STRING(" at " << speed << "% speed"));

   const MidiCommDescriptionList output_devices = MidiCommOut::GetDeviceList();
   const MidiCommDescriptionList input_devices = MidiCommIn::GetDeviceList();

   m_output_tile = new DeviceTile((GetStateWidth() - DeviceTileWidth) / 2,
                                  initial_y + each_y*1,
                                  output_device_id,
                                  DeviceTileOutput,
                                  output_devices,
                                  GetTexture(EmptyBox));

   m_input_tile = new DeviceTile((GetStateWidth() - DeviceTileWidth) / 2,
                                 initial_y + each_y*2,
                                 input_device_id,
                                 DeviceTileInput,
                                 input_devices,
                                 GetTexture(EmptyBox));

  m_keyboard_size_tile = new EnumTile(
                                 (GetStateWidth() - DeviceTileWidth) / 2,
                                 initial_y + each_y*3,
                                 m_keyboard_size,
                                 "Keyboard size",
                                 GetTexture(EmptyBox));
}

void TitleState::Resize() {
    m_appearance.Resize(GetStateWidth(), GetStateHeight());
   m_profile.Resize(GetStateWidth(), GetStateHeight());

   const int initial_y = TilesY(GetStateHeight());
   const int each_y = TilesSpacing(GetStateHeight());

    m_file_tile->SetX((GetStateWidth() - StringTileWidth) / 2);
    m_file_tile->SetY(initial_y + each_y * 0);

    m_output_tile->SetX((GetStateWidth() - DeviceTileWidth) / 2);
    m_output_tile->SetY(initial_y + each_y * 1);
    
    m_input_tile->SetX((GetStateWidth() - DeviceTileWidth) / 2);
    m_input_tile->SetY(initial_y + each_y*2);

    m_keyboard_size_tile->SetX((GetStateWidth() - DeviceTileWidth) / 2);
    m_keyboard_size_tile->SetY(initial_y + each_y*3);

   m_back_button = Layout::BottomLeft(0, GetStateHeight());
   m_home_button.PlaceAtBottom(GetStateHeight());
   m_exit_button = Layout::BottomLeft(1, GetStateHeight());
   m_continue_button = Layout::BottomRight(0, GetStateWidth(), GetStateHeight());
   m_learn_button = Layout::BottomRight(1, GetStateWidth(), GetStateHeight());
}

void TitleState::Update() {
  MidiCommOut::UpdateDeviceList();
  MidiCommIn::UpdateDeviceList();
  m_input_tile->ReplaceDeviceList(MidiCommIn::GetDeviceList());
  m_output_tile->ReplaceDeviceList(MidiCommOut::GetDeviceList());

  MouseInfo mouse = Mouse();

  if (m_skip_next_mouse_up) {
    mouse.released.left = false;
    m_skip_next_mouse_up = false;
  }

  if (MyMusic::HasDrops()) {
    m_profile.Close();
    m_appearance.Close();

    if (m_state.midi_out)
      m_state.midi_out->Reset();

    ChangeState(new SongLibState(m_state));
    return;
  }

  if (m_profile.TakeChanged())
    m_state.base_volume = VolumeSlider::Load();

  m_fullscreen.PlaceInHeader(GetStateWidth());
  if (!m_profile.IsOpen() && !m_appearance.IsOpen())
    m_fullscreen.Update(mouse);
  m_home_button.Update(mouse);
  if (IsKeyPressed(KeyHome) || m_home_button.Hit()) {
    m_profile.Close();
    m_appearance.Close();

    if (m_state.midi_out)
      m_state.midi_out->Reset();

    ChangeState(new SongLibState(m_state, true));
    return;
  }

  const bool profile_was_open = m_profile.IsOpen();
  if (!m_appearance.IsOpen())
    m_profile.Update(mouse);

  if (m_profile.IsOpen() || profile_was_open) {

    if (!profile_was_open && m_state.midi_out) {
      m_state.midi_out->Reset();
      m_output_tile->TurnOffPreview();
    }

    if (m_profile.IsOpen()) {
      if (IsKeyPressed(KeyEscape)) m_profile.OnEscape();
      else if (IsKeyPressed(KeyEnter)) m_profile.OnEnter();
      if (IsKeyPressed(KeyLeft)) m_profile.TurnPage(-1);
      if (IsKeyPressed(KeyRight)) m_profile.TurnPage(1);
    }
    return;
  }

  const bool list_was_open = m_appearance.IsOpen();
  m_appearance.Update(mouse);

  if (m_appearance.IsOpen() || list_was_open) {

    if (!list_was_open && m_state.midi_out) {
      m_state.midi_out->Reset();
      m_output_tile->TurnOffPreview();
    }

    // It shows its own
    m_tooltip = "";

    if (IsKeyPressed(KeyEscape)) m_appearance.OnEscape();
    if (IsKeyPressed(KeyLeft)) m_appearance.TurnPage(-1);
    if (IsKeyPressed(KeyRight)) m_appearance.TurnPage(1);
    return;
  }

  m_continue_button.Update(mouse);
  m_learn_button.Update(mouse);
  m_back_button.Update(mouse);
  m_exit_button.Update(mouse);

  MouseInfo output_mouse(mouse);
  output_mouse.x -= m_output_tile->GetX();
  output_mouse.y -= m_output_tile->GetY();
  m_output_tile->Update(output_mouse);

  MouseInfo input_mouse(mouse);
  input_mouse.x -= m_input_tile->GetX();
  input_mouse.y -= m_input_tile->GetY();
  m_input_tile->Update(input_mouse);

  MouseInfo keyboard_size_mouse(mouse);
  keyboard_size_mouse.x -= m_keyboard_size_tile->GetX();
  keyboard_size_mouse.y -= m_keyboard_size_tile->GetY();
  m_keyboard_size_tile->Update(keyboard_size_mouse);

  MouseInfo file_mouse(mouse);
  file_mouse.x -= m_file_tile->GetX();
  file_mouse.y -= m_file_tile->GetY();
  m_file_tile->Update(file_mouse);

  // All of these lead to the library
  if (m_file_tile->Hit() || m_back_button.hit || IsKeyPressed(KeyEscape)) {
    m_skip_next_mouse_up = true;

    if (m_state.midi_out) {
      m_state.midi_out->Reset();
      m_output_tile->TurnOffPreview();
    }

    ChangeState(new SongLibState(m_state));
    return;
  }

  // Check to see if we need to switch to a newly selected output device
  int output_id = m_output_tile->GetDeviceId();
  if (!m_state.midi_out ||
      output_id != static_cast<int>(m_state.midi_out->GetDeviceDescription().id)) {

    if (m_state.midi_out)
      m_state.midi_out->Reset();

    delete m_state.midi_out;
    m_state.midi_out = 0;

    // save to user preferences
    if (output_id >= 0) {

      m_state.midi_out = new MidiCommOut(output_id);
      m_state.midi->Reset(0,0);

      UserSetting::Set(OUTPUT_DEVICE_KEY, m_state.midi_out->GetDeviceDescription().name);
    }

    // Only if it was chosen: a device that is missing isn't forgotten
    else if (m_output_tile->ButtonLeft().hit || m_output_tile->ButtonRight().hit)
      UserSetting::Set(OUTPUT_DEVICE_KEY, OutputKeySpecialDisabled);

  }

  if (m_state.midi_in && m_input_tile->IsPreviewOn()) {

    // Read note events to display on screen
    while (m_state.midi_in->KeepReading()) {
      MidiEvent ev = m_state.midi_in->Read();

      // send to output (for a possible audio preview)
      if (m_state.midi_out)
        m_state.midi_out->Write(ev);

      if (ev.Type() == MidiEventType_NoteOff || ev.Type() == MidiEventType_NoteOn) {
        string note = MidiEvent::NoteName(ev.NoteNumber());

        if (ev.Type() == MidiEventType_NoteOn && ev.NoteVelocity() > 0)
          m_last_input_note_name = note;

        else
          if (note == m_last_input_note_name)
            m_last_input_note_name = "";
      }
    }
  }
  else
    m_last_input_note_name = "";

  if (m_state.midi_out) {
    if (m_output_tile->HitPreviewButton()) {
      m_state.midi_out->Reset();

      if (m_output_tile->IsPreviewOn()) {

        const microseconds_t PreviewLeadIn  = 250000;
        const microseconds_t PreviewLeadOut = 250000;
        m_state.midi->Reset(PreviewLeadIn, PreviewLeadOut);

        m_sample_left = SampleLength;
        PlayDevicePreview(0);
      }
    }

    else
      PlayDevicePreview(static_cast<microseconds_t>(GetDeltaMicroseconds()));

  }

  int input_id = m_input_tile->GetDeviceId();
   if (!m_state.midi_in ||
       input_id != static_cast<int>(m_state.midi_in->GetDeviceDescription().id)) {

     if (m_state.midi_in)
       m_state.midi_in->Reset();

     m_last_input_note_name = "";

     delete m_state.midi_in;
     m_state.midi_in = 0;

     if (input_id >= 0) {

       try {
         m_state.midi_in = new MidiCommIn(input_id);
         UserSetting::Set(INPUT_DEVICE_KEY, m_state.midi_in->GetDeviceDescription().name);
       }

       catch (MidiErrorCode) {
         m_state.midi_in = 0;
       }
     }

     else if (m_input_tile->ButtonLeft().hit || m_input_tile->ButtonRight().hit)
       UserSetting::Set(INPUT_DEVICE_KEY, InputKeySpecialDisabled);

   }


   if (m_exit_button.hit) {
     delete m_state.midi_out;
     m_state.midi_out = 0;

     delete m_state.midi_in;
     m_state.midi_in = 0;

     delete m_state.midi;
     m_state.midi = 0;

     Compatible::GracefulShutdown();
     return;
   }

   if (m_learn_button.hit) {
     if (m_state.midi_out)
       m_state.midi_out->Reset();
     if (m_state.midi_in)
       m_state.midi_in->Reset();
     m_state.midi->Reset(0, 0);

     UserSetting::Set(KEYBOARD_SIZE_KEY, m_keyboard_size.GetValue());
     m_state.keyboard = Keyboard::GetKeyboardDefaults(m_keyboard_size);
     ChangeState(new LearnState(m_state));
     return;
   }

   if (IsKeyPressed(KeyEnter) || m_continue_button.hit) {

     if (m_state.midi_out)
       m_state.midi_out->Reset();

     if (m_state.midi_in)
       m_state.midi_in->Reset();
 
 
     UserSetting::Set(KEYBOARD_SIZE_KEY, m_keyboard_size.GetValue());
     m_state.keyboard = Keyboard::GetKeyboardDefaults(m_keyboard_size);

     ChangeState(new TrackSelectionState(m_state));
     return;
   }

   m_tooltip = m_profile.Tooltip().empty() ? m_appearance.Tooltip() : m_profile.Tooltip();

   if (m_fullscreen.Hovering())
     m_tooltip = m_fullscreen.Tooltip();

   if (m_home_button.Hovering())
     m_tooltip = "Go to the song library.";

   if (m_back_button.hovering)
     m_tooltip = "Return to the song library.";

   if (m_exit_button.hovering)
     m_tooltip = "Click to exit Linthesia.";

   if (m_learn_button.hovering)
     m_tooltip = "The hardest parts, and those that come back.";

   if (m_continue_button.hovering)
     m_tooltip = "Click to continue on to the track selection screen.";

   if (m_file_tile->WholeTile().hovering)
     m_tooltip = "Click to choose a different MIDI file.";

   if (m_input_tile->ButtonLeft().hovering)
     m_tooltip = "Cycle through available input devices.";

   if (m_input_tile->ButtonRight().hovering)
     m_tooltip = "Cycle through available input devices.";

   if (m_input_tile->ButtonPreview().hovering) {
     if (m_input_tile->IsPreviewOn())
       m_tooltip = "Stop testing the keys.";
     else
       m_tooltip = "Press keys on your piano, and their notes show up here.";
   }

   if (m_output_tile->ButtonLeft().hovering)
     m_tooltip = "Cycle through available output devices.";

   if (m_output_tile->ButtonRight().hovering)
     m_tooltip = "Cycle through available output devices.";

   if (m_output_tile->ButtonPreview().hovering) {
     if (m_output_tile->IsPreviewOn())
       m_tooltip = "Stop playing the sample.";
      else
        m_tooltip = "Play the first few seconds of the song on this device.";
   }

   if (m_keyboard_size_tile->ButtonLeft().hovering)
     m_tooltip = "Cycle through keyboard sizes.";

   if (m_keyboard_size_tile->ButtonRight().hovering)
     m_tooltip = "Cycle through keyboard sizes.";

}

void TitleState::PlayDevicePreview(microseconds_t delta_microseconds) {
  if (!m_output_tile->IsPreviewOn())
    return;

  if (!m_state.midi_out)
    return;

  MidiEventListWithTrackId evs = m_state.midi->Update(delta_microseconds);

  for (MidiEventListWithTrackId::const_iterator i = evs.begin(); i != evs.end(); ++i) {
    MidiEvent ev = i->second;
    if (ev.Type() == MidiEventType_NoteOn)
      ev.SetVelocity(VolumeSlider::Velocity(ev.NoteVelocity(), m_state.base_volume));
    m_state.midi_out->Write(ev);
  }

  m_sample_left -= delta_microseconds;
  if (m_sample_left <= 0 || m_state.midi->IsSongOver()) {
    m_output_tile->TurnOffPreview();
    m_state.midi_out->Reset();
  }
}

void TitleState::Draw(Renderer &renderer) const {

  if (m_profile.IsOpen()) {
    m_profile.DrawList(renderer);
    m_home_button.Draw(renderer);
    Header::DrawLogo(renderer, GetTexture(TitleLogo, true));
    return;
  }

  if (m_appearance.IsFontListOpen()) {
    m_appearance.DrawFontList(renderer);
    m_home_button.Draw(renderer);
    Header::DrawLogo(renderer, GetTexture(TitleLogo, true));
    return;
  }

  const bool compress_width = (GetStateWidth() < 850);

  Header::Draw(renderer, GetTexture(TitleLogo, true), GetStateWidth());
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), Layout::ScreenMarginY);

  TextWriter version(Layout::ScreenMarginX,
                     GetStateHeight() - Layout::ScreenMarginY - Layout::SmallFontSize * 2,
                     renderer, false, Layout::SmallFontSize);

  version << Text("version " + LinthesiaVersionString, Gray);

  Layout::DrawHorizontalRule(renderer,
                             GetStateWidth(),
                             GetStateHeight() - Layout::ScreenMarginY);

  Layout::DrawIconButton(renderer, m_continue_button, Layout::IconTracks, "Choose Tracks");
  Layout::DrawIconButton(renderer, m_learn_button, Layout::IconLearn, "Learn");
  Layout::DrawIconButton(renderer, m_back_button, Layout::IconBack, "Back");
  Layout::DrawIconButton(renderer, m_exit_button, Layout::IconExit, "Exit");

  m_appearance.Draw(renderer);
  m_profile.Draw(renderer);
  m_fullscreen.Draw(renderer);
  m_home_button.Draw(renderer);

  m_output_tile->Draw(renderer);
  m_input_tile->Draw(renderer);
  m_file_tile->Draw(renderer);
  m_keyboard_size_tile->Draw(renderer);

  if (m_input_tile->IsPreviewOn()) {

    const static int PreviewWidth = 60;
    const static int PreviewHeight = 40;

    const int x = m_input_tile->GetX() + DeviceTileWidth + 12;
    const int y = m_input_tile->GetY() + 38;

    renderer.SetColor(0xFF, 0xFF, 0xFF);
    renderer.DrawQuad(x, y, PreviewWidth, PreviewHeight);

    renderer.SetColor(0, 0, 0);
    renderer.DrawQuad(x+1, y+1, PreviewWidth-2, PreviewHeight-2);

    renderer.SetColor(0xFF, 0xFF, 0xFF);
    TextWriter last_note(x + PreviewWidth/2 - 1,
                         m_input_tile->GetY() + 49,
                         renderer, true, Layout::TitleFontSize);

    Widen<char> w;
    last_note.keep_colors() << w(m_last_input_note_name);
  }

  const int tooltip_font_size = (compress_width ? Layout::ButtonFontSize : Layout::TitleFontSize);
  Layout::DrawFitted(renderer, m_tooltip, m_exit_button.x + m_exit_button.w + 12, m_learn_button.x - 12,
                     GetStateHeight() - Layout::ScreenMarginY/2, tooltip_font_size);

  m_appearance.DrawPanel(renderer);
}
