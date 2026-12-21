// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "StatsState.h"
#include "SongLibState.h"
#include "TrackSelectionState.h"
#include "PlayingState.h"
#include "Renderer.h"
#include "Textures.h"
#include "StatIcons.h"

#include <iomanip>

using namespace std;

void StatsState::Init() {
  Resize();
}

void StatsState::Resize() {
  m_back_button = Layout::BottomLeft(0, GetStateHeight());
  m_home_button.PlaceAtBottom(GetStateHeight());
  m_continue_button = Layout::BottomRight(0, GetStateWidth(), GetStateHeight());
}

void StatsState::Update() {

  MouseInfo mouse = Mouse();

  m_continue_button.Update(mouse);
  m_back_button.Update(mouse);

  m_fullscreen.PlaceInHeader(GetStateWidth());
  m_fullscreen.Update(mouse);
  m_home_button.Update(mouse);
  if (IsKeyPressed(KeyHome) || m_home_button.Hit()) {
    ChangeState(new SongLibState(m_state, true));
    return;
  }

  if (IsKeyPressed(KeyEscape) || m_back_button.hit) {
    if (m_state.from_library)
      ChangeState(new SongLibState(m_state));
    else
      ChangeState(new TrackSelectionState(m_state));
    return;
  }

  if (IsKeyPressed(KeyEnter) || m_continue_button.hit) {
    ChangeState(new PlayingState(m_state));
    return;
  }

  m_tooltip = "";
  if (m_fullscreen.Hovering())
    m_tooltip = m_fullscreen.Tooltip();

  if (m_home_button.Hovering())
    m_tooltip = "Go to the song library.";

  if (m_back_button.hovering)
    m_tooltip = m_state.from_library ? "Return to the song library." : "Return to the track selection screen.";

  if (m_continue_button.hovering)
    m_tooltip = "Try this song again with the same settings.";
}

// With commas between the thousands: 1,234,567
static string Grouped(long long n) {
  string digits = STRING((n < 0 ? -n : n));
  for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3)
    digits.insert(i, ",");
  return (n < 0 ? "-" : "") + digits;
}

void StatsState::Draw(Renderer &renderer) const {

  renderer.ForceTexture(0);
  renderer.SetColor(White);

  Header::Draw(renderer, GetTexture(TitleLogo, true), GetTexture(TitleIcon, true), GetStateWidth());
  m_home_button.Draw(renderer);
  m_fullscreen.Draw(renderer);

  Layout::DrawTitle(renderer, m_state.song_title);
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), Layout::ScreenMarginY);
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), GetStateHeight() - Layout::ScreenMarginY);

  Layout::DrawIconButton(renderer, m_continue_button, Layout::IconRetry, "Retry Song");
  Layout::DrawIconButton(renderer, m_back_button, Layout::IconBack, "Back");

  const SongStatistics &s = m_state.stats;

  double hit_percent = 0.0;
  if (s.notes_user_could_have_played > 0) {
    // In Learning, a note only counts if no wrong key was pressed first
    hit_percent = 100.0 * (s.attempt.notes_correct / (s.notes_user_could_have_played * 1.0));
  }

  string grade = "F";
  if (hit_percent >= 50) grade = "D-";
  if (hit_percent >= 55) grade = "D";
  if (hit_percent >= 63) grade = "D+";
  if (hit_percent >= 70) grade = "C-";
  if (hit_percent >= 73) grade = "C";
  if (hit_percent >= 77) grade = "C+";
  if (hit_percent >= 80) grade = "B-";
  if (hit_percent >= 83) grade = "B";
  if (hit_percent >= 87) grade = "B+";
  if (hit_percent >= 90) grade = "A-";
  if (hit_percent >= 93) grade = "A";
  if (hit_percent >= 97) grade = "A+";
  if (hit_percent >= 99) grade = "A++";
  if (hit_percent >= 100) grade = "A+++";

  int average_speed = 0;
  if (s.notes_user_could_have_played > 0)
    average_speed = s.speed_integral / s.notes_user_could_have_played;

   // Choose a dynamic color for the grade
  const double p = hit_percent / 100.0;
  const double r = max(0.0, 1 - (p*p*p*p));
  const double g = max(0.0, 1 - (((p-  1)*4)*((p-  1)*4)));
  const double b = max(0.0, 1 - (((p-.75)*5)*((p-.75)*5)));

  // Text colors have red and blue swapped (see TextWriter.cpp)
  const SDL_Color grade_color = Renderer::ToColor(int(b*0xFF), int(g*0xFF), int(r*0xFF));

  const Attempt &a = s.attempt;

  string timing = "-", timing_error = "-";
  if (a.notes_hit > 0) {
    timing = Grouped(a.on_time) + " on time, " + Grouped(a.early) + " early, " + Grouped(a.late) + " late";
    timing_error = Grouped(a.timing_error_us / a.notes_hit / 1000) + " ms";
  }

  string wrong = Grouped(a.wrong_presses);
  if (a.replay_wrong > 0)
    wrong += "  (+ " + Grouped(a.replay_wrong) + " in repeats)";

  string saved = "Saved";
  if (!s.saved)
    saved = (s.total_notes_user_pressed == 0) ? "Not saved (no keys pressed)" : "Not saved (no database)";

  const long long waited = (a.wait_us + 50000) / 100000;  // in tenths of a second

  // Each with its picture. Some values have more after one of their own.
  struct Row {
    Row(StatIcons::Icon icon, const string &label, const string &value)
      : icon(icon), label(label), value(value), more_icon(StatIcons::Save) { }
    StatIcons::Icon icon;
    string label, value;
    StatIcons::Icon more_icon;
    string more;
  };
  vector<Row> rows;
  string score = Grouped(s.Points());
  if (a.hand == "both")
    score += "  (left " + Grouped(s.LeftPoints()) + ", right " + Grouped(s.RightPoints()) + ")";
  rows.push_back({ StatIcons::Score, "Score", score });
  rows.push_back({ StatIcons::Speed, "Average speed", Grouped(average_speed) + " %" });
  rows.push_back({ StatIcons::Good, "Good notes", Grouped(a.notes_correct) + " / " + Grouped(s.notes_user_could_have_played) +
                                             "  (" + Grouped(static_cast<int>(hit_percent)) + " %)" });
  rows.push_back({ StatIcons::Wrong, "Wrong notes", wrong });
  rows.push_back({ StatIcons::Combo, "Longest combo", Grouped(s.longest_combo) });

  // Only a clean one is the best, the one with slips forgiven is apart
  Row streak = { StatIcons::Streak, "Best streak", Grouped(s.best_streak) };
  if (s.longest_streak > s.best_streak) {
    streak.more_icon = StatIcons::Save;
    streak.more = Grouped(s.longest_streak) + " with slips saved";
  }
  rows.push_back(streak);
  rows.push_back({ StatIcons::Timing, "Timing", timing });
  rows.push_back({ StatIcons::TimingError, "Average timing error", timing_error });
  rows.push_back({ StatIcons::Waited, "Waited for you", Grouped(waited / 10) + STRING("." << waited % 10 << " s") });
  rows.push_back({ StatIcons::Progress, "Progress", saved });

  // One table, between the two rules whatever the window size. The
  // grade is the first row, twice as tall as the others.
  const int top = Layout::ScreenMarginY + 16;
  const int available = GetStateHeight() - Layout::ScreenMarginY - 16 - top;
  const int row_count = static_cast<int>(rows.size());
  const int row_height = min(44, available / (row_count + 2));
  const int font_size = min(20, row_height * 5 / 9);
  const int grade_size = font_size * 2;

  const int label_x = GetStateWidth() / 2 - 250;
  const int value_x = GetStateWidth() / 2;
  int y = top + (available - row_height * (row_count + 2)) / 2;

  // Beside the labels, about as tall as their letters
  const int icon_size = font_size;
  const int icon_x = label_x - icon_size - 12;

  StatIcons::Draw(renderer, StatIcons::Grade, icon_x, y + row_height - font_size * 2 / 3, icon_size);
  TextWriter grade_label(label_x, y + row_height - font_size * 2 / 3, renderer, false, font_size);
  grade_label << Text("Grade", Gray);
  TextWriter grade_text(value_x, y + row_height - grade_size * 2 / 3, renderer, false, grade_size);
  grade_text << Text(grade, grade_color);
  y += row_height * 2;

  for (int i = 0; i < row_count; ++i) {
    const Row &row = rows[i];
    StatIcons::Draw(renderer, row.icon, icon_x, y + 2, icon_size);
    TextWriter label(label_x, y, renderer, false, font_size);
    label << Text(row.label, Gray);
    TextWriter value(value_x, y, renderer, false, font_size);
    value << row.value;
    if (!row.more.empty()) {
      const int more_x = value_x + TextWriter::Width(row.value, font_size) + 16;
      StatIcons::Draw(renderer, row.more_icon, more_x, y + 2, icon_size);
      TextWriter more(more_x + icon_size + 6, y, renderer, false, font_size);
      more << Text(row.more, Gray);
    }
    y += row_height;
  }

  Layout::DrawFitted(renderer, m_tooltip, m_back_button.x + m_back_button.w + 12, m_continue_button.x - 12,
                     GetStateHeight() - Layout::ScreenMarginY/2, Layout::TitleFontSize);
}
