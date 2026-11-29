// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "TitleState.h"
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


// On short windows there's no space for the credits above
// the tiles without pushing the last one over the buttons
static bool HasCredits(int height) {
  return height >= 690;
}

static int TilesY(int height) {
  return !HasCredits(height) ? 150 : (height < 750) ? 230 : 360;
}

static int TilesSpacing(int height) {
  const int available = height - Layout::ScreenMarginY - 8 - StringTileHeight - TilesY(height);
  return min(available / 3, height < 750 ? 94 : 100);
}

TitleState::~TitleState() {

   if (m_output_tile) delete m_output_tile;
   if (m_input_tile) delete m_input_tile;
   if (m_file_tile) delete m_file_tile;
   if (m_keyboard_size_tile) delete m_keyboard_size_tile;
}

void TitleState::Init() {

   m_back_button = ButtonState(
      Layout::ScreenMarginX,
      GetStateHeight() - Layout::ScreenMarginY/2 - Layout::ButtonHeight/2,
      Layout::ButtonWidth, Layout::ButtonHeight);

   m_continue_button = ButtonState(
      GetStateWidth() - Layout::ScreenMarginX - Layout::ButtonWidth,
      GetStateHeight() - Layout::ScreenMarginY/2 - Layout::ButtonHeight/2,
      Layout::ButtonWidth, Layout::ButtonHeight);

   m_appearance.Resize(GetStateWidth(), GetStateHeight());
   m_profile.Resize(GetStateWidth(), GetStateHeight());

   string last_output_device = UserSetting::Get(OUTPUT_DEVICE_KEY, "");
   string last_input_device = UserSetting::Get(INPUT_DEVICE_KEY, "");
   m_keyboard_size = KeyboardSize(UserSetting::Get(KEYBOARD_SIZE_KEY, ""));

   // midi_out could be in one of three states right now:
   //    1. We just started and were passed a null MidiCommOut pointer
   // Or, we're returning from track selection either with:
   //    2. a null MidiCommOut because the user didn't want any output, or
   //    3. a valid MidiCommOut we constructed previously.
   if (!m_state.midi_out) {

      // Try to find the previously used device
     MidiCommDescriptionList devices = MidiCommOut::GetDeviceList();
     MidiCommDescriptionList::const_iterator it;
     for (it = devices.begin(); it != devices.end(); it++) {
       if (it->name == last_output_device) {
         m_state.midi_out = new MidiCommOut(it->id);
         break;
       }
     }

     // Next, if we couldn't find a previously used device,
     // use the first one
     if (last_output_device != OutputKeySpecialDisabled &&
         !m_state.midi_out && devices.size() > 0)

       m_state.midi_out = new MidiCommOut(devices[0].id);
   }

   if (!m_state.midi_in) {

     // Try to find the previously used device
     MidiCommDescriptionList devices = MidiCommIn::GetDeviceList();
     MidiCommDescriptionList::const_iterator it;
     for (it = devices.begin(); it != devices.end(); it++) {
       if (it->name == last_input_device) {
         try {
           m_state.midi_in = new MidiCommIn(it->id);
           break;
         }
         catch (MidiErrorCode) {
           m_state.midi_in = 0;
         }
       }
     }

     // If we couldn't find the previously used device,
     // disabling by default (i.e. leaving it null) is
     // completely acceptable.
   }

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
   m_file_tile->SetDetail(FormatDuration(m_state.midi->GetSongLengthInMicroseconds()) + " at 100% speed");

   const MidiCommDescriptionList output_devices = MidiCommOut::GetDeviceList();
   const MidiCommDescriptionList input_devices = MidiCommIn::GetDeviceList();

   m_output_tile = new DeviceTile((GetStateWidth() - DeviceTileWidth) / 2,
                                  initial_y + each_y*1,
                                  output_device_id,
                                  DeviceTileOutput,
                                  output_devices,
                                  GetTexture(InterfaceButtons),
                                  GetTexture(OutputBox));

   m_input_tile = new DeviceTile((GetStateWidth() - DeviceTileWidth) / 2,
                                 initial_y + each_y*2,
                                 input_device_id,
                                 DeviceTileInput,
                                 input_devices,
                                 GetTexture(InterfaceButtons),
                                 GetTexture(InputBox));

  m_keyboard_size_tile = new EnumTile(
                                 (GetStateWidth() - DeviceTileWidth) / 2,
                                 initial_y + each_y*3,
                                 m_keyboard_size,
                                 "Keyboard Size:",
                                 GetTexture(InterfaceButtons),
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

    m_back_button.SetX(Layout::ScreenMarginX);
    m_back_button.SetY(GetStateHeight() - Layout::ScreenMarginY / 2 - Layout::ButtonHeight / 2);

    m_continue_button.SetX(GetStateWidth() - Layout::ScreenMarginX - Layout::ButtonWidth);
    m_continue_button.SetY(GetStateHeight() - Layout::ScreenMarginY/2 - Layout::ButtonHeight/2);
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

    if (m_state.midi_out)
      m_state.midi_out->Reset();

    ChangeState(new SongLibState(m_state));
    return;
  }

  if (m_profile.TakeChanged())
    m_state.base_volume = VolumeSlider::Load();

  m_home_button.Update(mouse);
  if (IsKeyPressed(KeyHome) || m_home_button.Hit()) {
    m_profile.Close();

    if (m_state.midi_out)
      m_state.midi_out->Reset();

    ChangeState(new SongLibState(m_state, true));
    return;
  }

  const bool profile_was_open = m_profile.IsOpen();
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

  const bool list_was_open = m_appearance.IsFontListOpen();
  m_appearance.Update(mouse);

  if (m_appearance.IsFontListOpen() || list_was_open) {

    if (!list_was_open && m_state.midi_out) {
      m_state.midi_out->Reset();
      m_output_tile->TurnOffPreview();
    }

    if (IsKeyPressed(KeyEscape)) m_appearance.CloseFontList();
    if (IsKeyPressed(KeyLeft)) m_appearance.TurnPage(-1);
    if (IsKeyPressed(KeyRight)) m_appearance.TurnPage(1);
    return;
  }

  m_continue_button.Update(mouse);
  m_back_button.Update(mouse);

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

  // Check to see for clicks on the file box
  if (m_file_tile->Hit()) {
    m_skip_next_mouse_up = true;

    if (m_state.midi_out) {
      m_state.midi_out->Reset();
      m_output_tile->TurnOffPreview();
    }

    ChangeState(new SongLibState(m_state));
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
    else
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

     else
       UserSetting::Set(INPUT_DEVICE_KEY, InputKeySpecialDisabled);

   }


   if (IsKeyPressed(KeyEscape) || m_back_button.hit) {
     delete m_state.midi_out;
     m_state.midi_out = 0;

     delete m_state.midi_in;
     m_state.midi_in = 0;

     delete m_state.midi;
     m_state.midi = 0;

     Compatible::GracefulShutdown();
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

   if (m_home_button.Hovering())
     m_tooltip = "Go to the song library.";

   if (m_back_button.hovering)
     m_tooltip = "Click to exit Linthesia.";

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
       m_tooltip = "Turn off test MIDI input for this device.";
     else
       m_tooltip = "Click to test your MIDI input device by playing notes.";
   }

   if (m_output_tile->ButtonLeft().hovering)
     m_tooltip = "Cycle through available output devices.";

   if (m_output_tile->ButtonRight().hovering)
     m_tooltip = "Cycle through available output devices.";

   if (m_output_tile->ButtonPreview().hovering) {
     if (m_output_tile->IsPreviewOn())
       m_tooltip = "Turn off output test for this device.";
      else
        m_tooltip = "Click to test MIDI output on this device.";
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
    m_state.midi_out->Write(i->second);
  }
}

void TitleState::Draw(Renderer &renderer) const {

  if (m_profile.IsOpen()) {
    m_profile.DrawList(renderer);
    m_home_button.Draw(renderer);
    return;
  }

  if (m_appearance.IsFontListOpen()) {
    m_appearance.DrawFontList(renderer);
    m_home_button.Draw(renderer);
    return;
  }

  const bool compress_height = (GetStateHeight() < 750);
  const bool compress_width = (GetStateWidth() < 850);

  const static int TitleWidth = 507;
  const static int TitleY = (compress_height ? 20 : 100);

  int left = GetStateWidth() / 2 - TitleWidth / 2;

  renderer.SetColor(White);
  renderer.DrawTga(GetTexture(TitleLogo), left, TitleY);
  if (HasCredits(GetStateHeight()))
    renderer.DrawTga(GetTexture(GameMusicThemes), left+3, TitleY + (compress_height ? 120 : 150) );

  TextWriter version(Layout::ScreenMarginX,
                     GetStateHeight() - Layout::ScreenMarginY - Layout::SmallFontSize * 2,
                     renderer, false, Layout::SmallFontSize);

  version << Text("version " + LinthesiaVersionString, Gray);

  Layout::DrawHorizontalRule(renderer,
                             GetStateWidth(),
                             GetStateHeight() - Layout::ScreenMarginY);

  Layout::DrawButton(renderer, m_continue_button, GetTexture(ButtonChooseTracks));
  Layout::DrawButton(renderer, m_back_button, GetTexture(ButtonExit));

  m_appearance.Draw(renderer);
  m_profile.Draw(renderer);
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
  TextWriter tooltip(GetStateWidth() / 2,
                     GetStateHeight() - Layout::ScreenMarginY/2 - tooltip_font_size/2,
                     renderer, true, tooltip_font_size);

  tooltip << m_tooltip;
}
