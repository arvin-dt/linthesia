// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __PIPE_H
#define __PIPE_H

#include <string>

namespace Net {

  // A connection the session can use besides TCP: bytes both ways, in
  // order. Destroying it closes it.
  class Pipe {
  public:
    virtual ~Pipe() { }

    // Adds what came. False once it has ended.
    virtual bool Receive(std::string &into) = 0;

    virtual void Send(const std::string &bytes) = 0;
  };
}

#endif // __PIPE_H
