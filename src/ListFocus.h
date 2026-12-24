// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#ifndef __LIST_FOCUS_H
#define __LIST_FOCUS_H

#include <algorithm>

// Up and Down choose a row of a list, also onto the next or previous page;
// Tab and Shift+Tab one of the row's buttons, left to right, and Enter
// presses it as a click would. Uploads and Progress have such lists.
class ListFocus {
public:
  int row = -1;     // on this page, or none
  int action = 0;   // of the row's buttons

  void Clear() {
    row = -1;
    action = 0;
    m_last = false;
  }

  // Up or Down, among the rows of the page: returns the page to turn to,
  // -1, 0 or 1. On a page before, it's its last row, after, its first.
  int MoveRow(int by, int rows, bool has_previous, bool has_next) {
    action = 0;
    if (rows <= 0) {
      row = -1;
      return 0;
    }
    if (row < 0) {
      row = by > 0 ? 0 : rows - 1;
      return 0;
    }
    const int to = row + by;
    if (to < 0 && has_previous) {
      m_last = true;
      return -1;
    }
    if (to >= rows && has_next) {
      row = 0;
      return 1;
    }
    row = std::max(0, std::min(rows - 1, to));
    return 0;
  }

  // After a page was turned, or the rows were made again
  void Fit(int rows) {
    if (m_last)
      row = rows - 1;
    m_last = false;
    if (row >= rows)
      row = rows - 1;
  }

  // Tab: the row's next button, starting with the first row
  void MoveAction(int by, int count, int rows) {
    if (row < 0) {
      if (rows <= 0)
        return;
      row = 0;
      action = by > 0 ? 0 : count - 1;
    }
    else if (count > 0)
      action = ((action + by) % count + count) % count;
    action = std::max(0, std::min(action, count - 1));
  }

  bool IsRow(int r) const { return row == r; }
  bool Is(int r, int a) const { return row == r && action == a; }

private:
  bool m_last = false;   // the last row, once the page before is shown
};

#endif // __LIST_FOCUS_H
