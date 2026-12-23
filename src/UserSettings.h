// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#ifndef __USER_SETTINGS_H
#define __USER_SETTINGS_H

#include <string>

#define SCHEMA "com.github.linthesia.linthesia"
#define SCHEMA_PATH "/com/github/linthesia/linthesia/"

#define MIN_KEY_KEY "min-key"
#define MAX_KEY_KEY "max-key"
#define OUTPUT_DEVICE_KEY "last-output-device"
#define INPUT_DEVICE_KEY "last-input-device"
#define KEYBOARD_SIZE_KEY "keyboard-size"
// The input whose size was chosen by its name, once (Synths::KeysOf)
#define KEYBOARD_SIZE_FOR_KEY "keyboard-size-for"
#define SQLITE_DB_KEY "sqlite-db"
#define REFRESH_RATE_KEY "refresh-rate"
#define SONG_LIB_DIR_SETTINGS_KEY "song-lib-last-dir"
#define SONG_LIB_PATH_KEY "song-lib-path"
// Net: this device's id, and whether it looks for others on the network
#define DEVICE_ID_KEY "device-id"
#define NETWORK_KEY "network"
// Ensemble: whether those that joined may start the song too
#define ANYONE_STARTS_KEY "anyone-starts"
// And what the others play, on the keys here and from the output here
#define SEE_ENSEMBLE_KEY "see-ensemble"
#define HEAR_ENSEMBLE_KEY "hear-ensemble"
#define HEAR_WRONG_KEY "hear-wrong-notes"
// Inputs known to be a Yamaha P-155 (Synths), and the panel data it sent last
#define P155_DEVICES_KEY "p155-devices"
#define P155_PANEL_KEY "p155-panel"

namespace UserSetting {

   // This must be called exactly once before any of the following will work
   void Initialize();

   std::string Get(const std::string &setting,
		   const std::string &default_value);
  
   void Set(const std::string &setting, 
	    const std::string &value);
};

#endif // __USER_SETTINGS_H
