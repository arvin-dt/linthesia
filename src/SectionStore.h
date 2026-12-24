// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __SECTION_STORE_H
#define __SECTION_STORE_H

#include <string>

#include "SharedState.h"

// Sections the current profile wants songs to open with
namespace SectionStore {

  // Not active and not remembered, if there is none for the song
  Section Load(const std::string &song_id);

  // Both return false if the file can't be changed
  bool Save(const std::string &song_id, const Section &section);
  bool Forget(const std::string &song_id);
};

#endif // __SECTION_STORE_H
