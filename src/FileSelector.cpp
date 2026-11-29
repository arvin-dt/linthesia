// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include <set>

#include "LinthesiaError.h"
#include "FileSelector.h"
#include "MyMusic.h"
#include "UserSettings.h"
#include "StringUtil.h"

using namespace std;

const static char PathDelimiter = '/';

namespace FileSelector {


  string TrimFilename(const string &filename) {

    // remove path
    string name = filename.substr(filename.find_last_of(PathDelimiter) + 1);

    // remove extension, if known
    if (MyMusic::IsMidiName(name) && name.find_last_of('.') > 0)
      name = name.substr(0, name.find_last_of('.'));

    // Underscores stand for spaces
    string result;
    bool has_upper = false;
    for (size_t i = 0; i < name.size(); ++i) {
      const char c = (name[i] == '_') ? ' ' : name[i];
      if (c != ' ' || (!result.empty() && result[result.size() - 1] != ' '))
        result += c;
      has_upper = has_upper || (c >= 'A' && c <= 'Z');
    }

    if (!result.empty() && result[result.size() - 1] == ' ')
      result.erase(result.size() - 1);

    // And sometimes for apostrophes
    for (size_t i = 1; i + 1 < result.size(); ++i) {
      if (result[i] == ' ' && result[i+1] == 's' && result[i-1] != '-' &&
          (i + 2 == result.size() || result[i+2] == ' '))
        result[i] = '\'';
    }

    // Capitalize words, unless the name already has capitals
    for (size_t i = 0; !has_upper && i < result.size(); ++i) {
      if ((i == 0 || result[i-1] == ' ') && result[i] >= 'a' && result[i] <= 'z')
        result[i] = result[i] - 'a' + 'A';
    }

    return result.empty() ? name : result;
  }

}; // End namespace
