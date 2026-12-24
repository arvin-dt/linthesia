// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (c) 2007 Nicholas Piegdon
// Adaptation to GNU/Linux by Oscar Aceña
// See COPYING for license information

#include "StatsState.h"
#include "MidiComm.h"
#include "TrackStore.h"
#include "SongLibState.h"
#include "FreePlayState.h"
#include "TrackSelectionState.h"
#include "PlayingState.h"
#include "Renderer.h"
#include "Textures.h"
#include "StatIcons.h"
#include "Appearance.h"
#include "TrackProperties.h"

#include <iomanip>

using namespace std;

void StatsState::Init() {
  m_everyone = m_state.stats.together;

  const int notes = m_state.stats.notes_user_could_have_played;
  const double on_time = notes > 0 ? static_cast<double>(m_state.stats.attempt.on_time) / notes : 0;
  m_timing_tier = on_time >= 0.9 ? 3 : on_time >= 0.7 ? 2 : on_time >= 0.5 ? 1 : 0;
  const static int Volleys[] = { 0, 3, 8, 18 };
  m_volleys_left = Volleys[m_timing_tier];
  m_next_volley = 300000;

  Resize();
}

void StatsState::Celebrate() {
  const long long delta = GetDeltaMicroseconds();
  m_celebration.Advance(delta);
  m_next_volley -= delta;
  if (m_volleys_left <= 0 || m_next_volley > 0)
    return;
  m_next_volley = 220000;

  // Across the bottom, spread out though not in turn. The best gets two at once.
  const int launches = m_timing_tier == 3 ? 2 : 1;
  for (int i = 0; i < launches; ++i) {
    const int n = m_volleys_left * launches + i;
    const double across = 0.08 + 0.84 * ((n * 7) % 11) / 10.0;
    m_celebration.Launch(Appearance::GetHitEffect(), GetStateWidth() * across,
                         GetStateHeight() - Layout::ScreenMarginY, 30, Track::ColorNoteWhite[n % 4]);
  }
  --m_volleys_left;
}

void StatsState::Resize() {
  m_back_button = Layout::BottomLeft(0, GetStateHeight());
  m_home_button.PlaceAtBottom(GetStateHeight());
  m_continue_button = Layout::BottomRight(0, GetStateWidth(), GetStateHeight());

  // Those that only listened have nothing of their own
  const bool both = m_state.stats.together && m_state.stats.attempt.notes_total > 0;
  const int middle = GetStateWidth() / 2, y = Layout::ScreenMarginY + 12;
  m_everyone_button = both ? ButtonState(middle - 124, y, 120, 28) : ButtonState();
  m_yours_button = both ? ButtonState(middle + 4, y, 120, 28) : ButtonState();
}

int StatsState::PianoCommand() {
  if (!m_state.midi_in || !m_state.midi || !TrackStore::PianoCommands(*m_state.midi))
    return 0;
  const int lowest = PlayingState::LowestKey(m_state);
  int command = 0;
  while (m_state.midi_in->KeepReading()) {
    const MidiEvent ev = m_state.midi_in->Read();
    if (ev.Type() != MidiEventType_NoteOn && ev.Type() != MidiEventType_NoteOff)
      continue;
    const bool down = ev.Type() == MidiEventType_NoteOn && ev.NoteVelocity() > 0;
    const int note = static_cast<int>(ev.NoteNumber());
    if (note == lowest)
      m_lowest_held = down;
    else if (down && m_lowest_held && !command)
      command = PlayingState::WhiteAbove(lowest, note);
  }
  return command;
}

void StatsState::Update() {

  MouseInfo mouse = Mouse();
  Celebrate();

  // The host goes on with it, or with another: so does this one
  if (Ensemble::HasSong()) {
    ChangeState(new TrackSelectionState(m_state));
    return;
  }
  if (Ensemble::TakeStart(m_state.song_path)) {
    ChangeState(new PlayingState(m_state));
    return;
  }
  if (Ensemble::TakeJam()) {
    ChangeState(new FreePlayState(m_state));
    return;
  }

  // The last of the others come a moment later. Kept, if they leave.
  if (m_state.stats.together) {
    const vector<Ensemble::Score> scores = Ensemble::Scores();
    if (scores.size() >= m_scores.size())
      m_scores = scores;
  }
  m_everyone_button.Update(mouse);
  m_yours_button.Update(mouse);
  if (m_everyone_button.hit)
    m_everyone = true;
  if (m_yours_button.hit)
    m_everyone = false;

  m_continue_button.Update(mouse);
  m_back_button.Update(mouse);

  m_fullscreen.PlaceInHeader(GetStateWidth());
  m_fullscreen.Update(mouse);
  m_home_button.Update(mouse);
  if (IsKeyPressed(KeyHome) || m_home_button.Hit()) {
    ChangeState(new SongLibState(m_state, true));
    return;
  }

  const int piano = PianoCommand();
  if (IsKeyPressed(KeyEscape) || m_back_button.hit || piano == 3) {
    if (!m_state.queue.empty() && SongLibState::PlayNext(m_state))
      ChangeState(new PlayingState(m_state));
    else if (m_state.from_library)
      ChangeState(new SongLibState(m_state));
    else
      ChangeState(new TrackSelectionState(m_state));
    return;
  }

  // Host: again for all, also when one that's let asks. Guest: so it's asked,
  // if it may; or else it's only practice here.
  Ensemble::SetOpen(m_state.song_path);
  bool again = IsKeyPressed(KeyEnter) || m_continue_button.hit || piano == 2;
  if (again && Ensemble::CanCue(m_state.song_path)) {
    Ensemble::Cue();
    again = false;
  }
  if (again || Ensemble::TakeCue()) {
    ChangeState(new PlayingState(m_state));
    return;
  }

  m_tooltip = "";
  if (m_fullscreen.Hovering())
    m_tooltip = m_fullscreen.Tooltip();

  if (m_home_button.Hovering())
    m_tooltip = "Go to the song library.";

  if (m_back_button.hovering)
    m_tooltip = !m_state.queue.empty() ? "Play the next song of " + m_state.queue_name + ". Home leaves the playlist." :
              m_state.from_library ? "Return to the song library." : "Return to the track selection screen.";

  if (m_continue_button.hovering)
    m_tooltip = Ensemble::Hosting() || Ensemble::CanCue(m_state.song_path) ? "Counts in and starts it again on every device." :
                Ensemble::Following() ? "Play it alone, until the host starts it again." :
                "Try this song again with the same settings.";
}

// With commas between the thousands: 1,234,567
static string Grouped(long long n) {
  string digits = STRING((n < 0 ? -n : n));
  for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3)
    digits.insert(i, ",");
  return (n < 0 ? "-" : "") + digits;
}

// A row for each, and one for all of them
void StatsState::DrawEveryone(Renderer &renderer) const {
  const int width = min(GetStateWidth() - 2 * Layout::ScreenMarginX, 900);
  const int left = (GetStateWidth() - width) / 2;
  const int top = Layout::ScreenMarginY + 60;
  const int count = static_cast<int>(m_scores.size());
  const int available = GetStateHeight() - Layout::ScreenMarginY - 12 - top;
  const int row = max(26, min(52, available / (count + 3)));
  const int size = min(18, row / 2);

  const static double Columns[] = { 0, 0.24, 0.42, 0.62, 0.74, 0.86 };
  const auto cell = [&](int column, int y, const string &text, SDL_Color color, int text_size) {
    const double end = column < 5 ? Columns[column + 1] : 1.0;
    int fitted_size = text_size;
    const string fitted = Layout::Fit(text, static_cast<int>(width * (end - Columns[column])) - 10, fitted_size, 10);
    TextWriter writer(left + static_cast<int>(width * Columns[column]), y + (row - fitted_size) / 2 - 3, renderer, false, fitted_size);
    writer << Text(fitted, color);
  };

  int y = top;
  const char *Names[] = { "Player", "Part", "Good notes", "Wrong", "Streak", "Score" };
  for (int i = 0; i < 6; ++i)
    cell(i, y, Names[i], Gray, 14);
  y += row;

  if (m_scores.empty()) {
    cell(0, y, "Waiting for them...", White, size);
    return;
  }

  long long hits = 0, played = 0, wrong = 0, points = 0;
  int streak = 0;
  bool waiting = false;
  for (const Ensemble::Score &s : m_scores) {
    renderer.ForceTexture(0);
    renderer.SetColor(Appearance::Map(Renderer::ToColor(0x4C, 0x4C, 0x4C)));
    renderer.DrawQuad(left - 8, y + 1, width + 16, row - 3);
    renderer.SetColor(White);
    Layout::DrawTag(renderer, left, y + (row - 20) / 2, s.name, Layout::PlayerColor(s.color), static_cast<int>(width * 0.24) - 12);
    cell(1, y, s.part, White, size);
    cell(2, y, STRING(s.hits << " / " << s.played << "  (" << s.Percent() << " %)"), White, size);
    cell(3, y, Grouped(s.wrong), White, size);
    cell(4, y, Grouped(s.streak), White, size);
    cell(5, y, Grouped(s.points), White, size);
    hits += s.hits;
    played += s.played;
    wrong += s.wrong;
    points += s.points;
    streak = max(streak, s.streak);
    waiting = waiting || !s.over;
    y += row;
  }

  y += row / 4;
  Layout::DrawHorizontalRule(renderer, GetStateWidth(), y);
  y += 4;
  cell(0, y, "Ensemble", White, size + 2);
  if (waiting)
    cell(1, y, "not all done", Gray, 13);
  cell(2, y, STRING(hits << " / " << played << "  (" << (played ? hits * 100 / played : 0) << " %)"), White, size + 1);
  cell(3, y, Grouped(wrong), White, size + 1);
  cell(4, y, Grouped(streak), White, size + 1);
  cell(5, y, Grouped(points), White, size + 1);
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

  Layout::DrawIconButton(renderer, m_continue_button, Layout::IconRetry,
                         Ensemble::Hosting() || Ensemble::CanCue(m_state.song_path) ? "Again for all" :
                         Ensemble::Following() ? "Practice" : "Retry Song",
                         Ensemble::Hosting() || Ensemble::CanCue(m_state.song_path));
  Layout::DrawIconButton(renderer, m_back_button, Layout::IconBack, "Back");

  if (m_everyone_button.w > 0) {
    Layout::DrawTextButton(renderer, m_everyone_button, "Everyone", m_everyone);
    Layout::DrawTextButton(renderer, m_yours_button, "Yours", !m_everyone);
  }
  if (m_everyone) {
    DrawEveryone(renderer);
    m_celebration.Draw(renderer);
    Layout::DrawFitted(renderer, m_tooltip, m_back_button.x + m_back_button.w + 12, m_continue_button.x - 12,
                       GetStateHeight() - Layout::ScreenMarginY/2, Layout::TitleFontSize);
    return;
  }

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
  const int top = Layout::ScreenMarginY + (m_everyone_button.w > 0 ? 48 : 16);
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
  if (m_timing_tier > 0) {
    const static char *Praise[] = { "", "Good timing!", "Great timing!", "Superb timing!" };
    TextWriter praise(value_x + TextWriter::Width(grade, grade_size) + 24, y + row_height - font_size * 2 / 3,
                      renderer, false, font_size);
    praise << Text(Praise[m_timing_tier], White);
  }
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
  m_celebration.Draw(renderer);

  Layout::DrawFitted(renderer, m_tooltip, m_back_button.x + m_back_button.w + 12, m_continue_button.x - 12,
                     GetStateHeight() - Layout::ScreenMarginY/2, Layout::TitleFontSize);
}
