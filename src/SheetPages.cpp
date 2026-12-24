// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "SheetPages.h"
#include "DataPaths.h"
#include "SheetMusic.h"
#include "StringUtil.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

#include <SDL.h>
#include <SDL_image.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <utime.h>

using namespace std;

const static int Resolution = 200;  // points per inch
const static int Timeout = 120;     // seconds
const static size_t MaxKept = 60;   // songs

// MuseScore counts in these
const static double UnitsPerPoint = 12;

namespace {
  struct Element { double x, y, w, h; int page; };
  struct Parsed {
    map<int, Element> elements;
    vector<pair<int, double> > events;  // element, milliseconds
  };
}

static void ReadTag(GMarkupParseContext *, const gchar *name, const gchar **names, const gchar **values,
                    gpointer data, GError **) {
  Parsed &parsed = *static_cast<Parsed *>(data);
  const auto value = [&](const char *which) {
    for (int i = 0; names[i]; ++i)
      if (strcmp(names[i], which) == 0)
        return g_ascii_strtod(values[i], 0);
    return -1.0;
  };

  if (strcmp(name, "element") == 0)
    parsed.elements[static_cast<int>(value("id"))] =
      { value("x"), value("y"), value("sx"), value("sy"), static_cast<int>(value("page")) };
  else if (strcmp(name, "event") == 0)
    parsed.events.push_back(make_pair(static_cast<int>(value("elid")), value("position")));
}

bool SheetPages::ReadMeasures(const string &xml, double bpm) {
  Parsed parsed;
  GMarkupParser parser = GMarkupParser();
  parser.start_element = ReadTag;
  GMarkupParseContext *context = g_markup_parse_context_new(&parser, GMarkupParseFlags(0), &parsed, 0);
  const bool ok = g_markup_parse_context_parse(context, xml.data(), static_cast<gssize>(xml.size()), 0) &&
                  g_markup_parse_context_end_parse(context, 0);
  g_markup_parse_context_free(context);
  if (!ok)
    return false;

  measures.clear();
  lines.clear();
  vector<double> line_y;
  map<int, int> line_of;
  for (const auto &i : parsed.elements) {
    const Element &e = i.second;
    if (!(e.w > 0 && e.h > 0 && e.x >= 0 && e.y >= 0 && e.page >= 0 && e.page < 10000 &&
          max(e.x + e.w, e.y + e.h) < 1e7))
      return false;

    const int top = static_cast<int>(e.y / UnitsPerPoint), bottom = static_cast<int>(ceil((e.y + e.h) / UnitsPerPoint));
    const int left = static_cast<int>(e.x / UnitsPerPoint), right = static_cast<int>(ceil((e.x + e.w) / UnitsPerPoint));
    if (lines.empty() || lines.back().page != e.page || fabs(line_y.back() - e.y) > 1) {
      lines.push_back({ e.page, left, right, top, bottom });
      line_y.push_back(e.y);
    }
    Line &line = lines.back();
    line.left = min(line.left, left);
    line.right = max(line.right, right);
    line.bottom = max(line.bottom, bottom);
    line_of[i.first] = static_cast<int>(lines.size()) - 1;
  }

  for (const auto &event : parsed.events) {
    const auto i = parsed.elements.find(event.first);
    if (i == parsed.elements.end())
      return false;

    const Element &e = i->second;
    // Times are rounded, but no measure starts between these
    const double beat = round(event.second * bpm / 60000 * 8) / 8;
    if (!measures.empty() && beat < measures.back().beat)
      return false;
    measures.push_back({ beat, line_of[event.first], static_cast<int>(e.x / UnitsPerPoint), static_cast<int>(e.y / UnitsPerPoint),
                         static_cast<int>(e.w / UnitsPerPoint), static_cast<int>(e.h / UnitsPerPoint) });
  }
  return !measures.empty();
}

void SheetPages::FindLines() {
  const vector<Line> staves = lines;
  for (size_t i = 0; i < lines.size(); ++i) {
    Line &line = lines[i];
    const Page &page = pages[line.page];

    // Half way to the lines around it
    const bool first = (i == 0 || staves[i - 1].page != line.page);
    const bool last = (i + 1 == staves.size() || staves[i + 1].page != line.page);
    const int height = staves[i].bottom - staves[i].top;
    const int from = max(0, first ? staves[i].top - height : (staves[i - 1].bottom + staves[i].top) / 2);
    const int to = min(page.height, last ? staves[i].bottom + height : (staves[i].bottom + staves[i + 1].top) / 2);

    const auto written = [&](int y) {
      const unsigned char *row = &page.ink[static_cast<size_t>(y) * page.width];
      return any_of(row, row + page.width, [](unsigned char c) { return c > 40; });
    };

    // Only to the end of a space, so the title or the number of the page are left out
    const int Space = Resolution / 8;
    const auto extend = [&](int start, int step, int end) {
      int edge = start;
      for (int y = start; y != end && abs(y - edge) <= Space; y += step)
        if (y >= 0 && y < page.height && written(y))
          edge = y;
      return edge;
    };
    line.top = max(from, extend(staves[i].top, -1, from - 1) - 4);
    line.bottom = min(to, extend(staves[i].bottom, 1, to) + 5);

    // The brace is before the first measure
    line.left = max(0, line.left - Resolution / 4);
    line.right = min(page.width, line.right + 6);
  }
}

// Wider than paper, since that's how the space for it is
static string Style() {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<museScore version=\"4.60\">\n<Style>\n"
         "<pageWidth>11</pageWidth>\n<pageHeight>11</pageHeight>\n<pagePrintableWidth>10.5</pagePrintableWidth>\n"
         "<pageEvenLeftMargin>0.25</pageEvenLeftMargin>\n<pageOddLeftMargin>0.25</pageOddLeftMargin>\n"
         "<showHeader>0</showHeader>\n<showFooter>0</showFooter>\n<showPageNumber>0</showPageNumber>\n"
         "</Style>\n</museScore>\n";
}

// What is transparent is paper
static bool ReadPage(const string &path, SheetPages::Page &page) {
  SDL_Surface *loaded = IMG_Load(path.c_str());
  SDL_Surface *image = loaded ? SDL_ConvertSurfaceFormat(loaded, SDL_PIXELFORMAT_RGBA32, 0) : 0;
  SDL_FreeSurface(loaded);
  if (!image)
    return false;

  page.width = image->w;
  page.height = image->h;
  page.ink.resize(static_cast<size_t>(image->w) * image->h);
  for (int y = 0; y < image->h; ++y) {
    const unsigned char *p = static_cast<unsigned char *>(image->pixels) + y * image->pitch;
    unsigned char *ink = &page.ink[static_cast<size_t>(y) * image->w];
    for (int x = 0; x < image->w; ++x, p += 4)
      ink[x] = static_cast<unsigned char>((255 - (p[0] + p[1] + p[2]) / 3) * p[3] / 255);
  }
  SDL_FreeSurface(image);
  return true;
}

// Kept as 4 shades of grey: the notes are black on white, and that's about
// 6 times smaller than in colour, as MuseScore makes them. Read the same.
const static int Shades = 4;

static bool SavePage(const string &from, const string &to) {
  SheetPages::Page page;
  if (!ReadPage(from, page))
    return false;

  SDL_Surface *grey = SDL_CreateRGBSurfaceWithFormat(0, page.width, page.height, 8, SDL_PIXELFORMAT_INDEX8);
  if (!grey)
    return false;
  SDL_Color colors[Shades];
  for (int i = 0; i < Shades; ++i) {
    const Uint8 v = static_cast<Uint8>(255 - i * 255 / (Shades - 1));
    colors[i] = { v, v, v, 255 };
  }
  // SDL's own has 256, which would all be written
  SDL_Palette *palette = SDL_AllocPalette(Shades);
  SDL_SetPaletteColors(palette, colors, 0, Shades);
  SDL_SetSurfacePalette(grey, palette);
  SDL_FreePalette(palette);

  for (int y = 0; y < page.height; ++y) {
    const unsigned char *ink = &page.ink[static_cast<size_t>(y) * page.width];
    Uint8 *out = static_cast<Uint8 *>(grey->pixels) + y * grey->pitch;
    for (int x = 0; x < page.width; ++x)
      out[x] = static_cast<Uint8>((ink[x] * (Shades - 1) + 127) / 255);
  }
  const bool ok = IMG_SavePNG(grey, to.c_str()) == 0;
  SDL_FreeSurface(grey);
  return ok;
}

static vector<string> Files(const string &folder) {
  vector<string> files;
  if (GDir *dir = g_dir_open(folder.c_str(), 0, 0)) {
    while (const gchar *name = g_dir_read_name(dir))
      files.push_back(name);
    g_dir_close(dir);
  }
  return files;
}

// Only of what is made here: there are no folders inside
static void RemoveFolder(const string &folder) {
  for (const string &f : Files(folder))
    unlink((folder + "/" + f).c_str());
  rmdir(folder.c_str());
}

static void RemoveOldest(const string &cache) {
  vector<pair<time_t, string> > kept;
  for (const string &f : Files(cache)) {
    struct stat st;
    if (stat((cache + "/" + f).c_str(), &st) == 0 && S_ISDIR(st.st_mode))
      kept.push_back(make_pair(st.st_mtime, f));
  }
  sort(kept.begin(), kept.end());
  for (size_t i = 0; i + MaxKept < kept.size(); ++i)
    RemoveFolder(cache + "/" + kept[i].second);
}

static bool Write(const string &path, const string &data) {
  return g_file_set_contents(path.c_str(), data.data(), static_cast<gssize>(data.size()), 0);
}

static string Quoted(const string &text) {
  string out = "\"";
  for (char c : text) {
    if (c == '"' || c == '\\')
      out += '\\';
    out += c;
  }
  return out + "\"";
}

// Both are ASCII if the name of the user is, so nothing else needs quoting
bool SheetJob::Make(const string &program, const string &folder, const Notation::Score &score, const string &cache) {
  // MuseScore may only see folders of the user that aren't hidden
  const string working = folder + "/Working";
  if (g_mkdir_with_parents(working.c_str(), 0755) != 0)
    return false;

  static atomic<int> count(0);
  const string work = STRING(working << "/" << getpid() << "-" << ++count);
  RemoveFolder(work);
  if (g_mkdir(work.c_str(), 0755) != 0)
    return false;

  const string in = work + "/song.mid", options = work + "/options.xml", style = work + "/style.mss", job = work + "/job.json";
  const string list = "[{\"in\":" + Quoted(in) + ",\"out\":[" + Quoted(work + "/measures.mpos") + "," +
                      Quoted(work + "/page.png") + "]}]";
  bool ok = Write(in, Notation::ToMidi(score)) && Write(options, Notation::ToOptions(score)) &&
            Write(style, Style()) && Write(job, list) &&
            SheetMusic::Run({ program, "-r", STRING(Resolution), "-M", options, "-S", style, "-j", job }, Timeout, 0);

  // Kept as a whole, or not at all
  if (ok) {
    const string part = STRING(cache << ".part" << getpid() << "-" << count);
    ok = g_mkdir_with_parents(part.c_str(), 0700) == 0;
    for (const string &f : Files(work)) {
      if (g_str_has_suffix(f.c_str(), ".png")) {
        ok = ok && SavePage(work + "/" + f, part + "/" + f);
        continue;
      }
      if (!g_str_has_suffix(f.c_str(), ".mpos"))
        continue;
      gchar *data = 0;
      gsize size = 0;
      ok = ok && g_file_get_contents((work + "/" + f).c_str(), &data, &size, 0) && Write(part + "/" + f, string(data, size));
      g_free(data);
    }
    // Another game may have made it meanwhile
    if (!ok || rename(part.c_str(), cache.c_str()) != 0)
      RemoveFolder(part);
  }

  RemoveFolder(work);
  rmdir(working.c_str());
  return ok;
}

bool SheetJob::Load(const string &cache, double bpm, SheetPages &pages) {
  gchar *data = 0;
  gsize size = 0;
  if (!g_file_get_contents((cache + "/measures.mpos").c_str(), &data, &size, 0))
    return false;
  const string xml(data, size);
  g_free(data);
  if (!pages.ReadMeasures(xml, bpm))
    return false;

  // page-1.png, or page-01.png if there are many
  vector<pair<int, string> > files;
  for (const string &f : Files(cache))
    if (f.compare(0, 5, "page-") == 0 && g_str_has_suffix(f.c_str(), ".png"))
      files.push_back(make_pair(atoi(f.c_str() + 5), f));
  sort(files.begin(), files.end());

  for (const auto &f : files) {
    pages.pages.push_back(SheetPages::Page());
    if (!ReadPage(cache + "/" + f.second, pages.pages.back()))
      return false;
  }

  for (const SheetPages::Line &line : pages.lines)
    if (line.page >= static_cast<int>(pages.pages.size()) || line.bottom > pages.pages[line.page].height ||
        line.right > pages.pages[line.page].width)
      return false;

  pages.FindLines();
  return true;
}

// As it's written, whoever makes it
static Notation::Score Written(Notation::Score score) {
  // MuseScore rounds it, and the measures wouldn't be where they should
  score.bpm = max(1.0, round(score.bpm));
  // Shown by the game itself
  score.title = "";
  return score;
}

string SheetJob::Key(Notation::Score score) {
  score = Written(score);
  const string all = Notation::ToMidi(score) + Notation::ToOptions(score) + Style() + STRING(Resolution);
  gchar *sum = g_compute_checksum_for_string(G_CHECKSUM_SHA256, all.c_str(), static_cast<gssize>(all.size()));
  const string key = sum;
  g_free(sum);
  return key;
}

static string BundledFolder(const Notation::Score &score) {
  const string sheets = DataPaths::Sheets();
  return sheets.empty() ? "" : sheets + "/" + SheetJob::Key(score);
}

bool SheetJob::IsBundled(const Notation::Score &score) {
  if (score.Empty() || score.free)
    return false;
  const string bundled = BundledFolder(score);
  return !bundled.empty() && g_file_test((bundled + "/measures.mpos").c_str(), G_FILE_TEST_EXISTS);
}

static string KeptFolder() { return string(g_get_user_cache_dir()) + "/linthesia/sheets"; }

bool SheetJob::IsKept(const Notation::Score &score) {
  return !score.Empty() && !score.free &&
         g_file_test((KeptFolder() + "/" + Key(score) + "/measures.mpos").c_str(), G_FILE_TEST_EXISTS);
}

// A page, or its measures: what Make keeps
static bool IsSheetFile(const string &name) {
  if (name == "measures.mpos")
    return true;
  if (name.size() < 10 || name.size() > 13 || name.compare(0, 5, "page-") != 0 || name.compare(name.size() - 4, 4, ".png") != 0)
    return false;
  return name.find_first_not_of("0123456789", 5) == name.size() - 4;
}

static bool IsKey(const string &key) {
  return key.size() == 64 && key.find_first_not_of("0123456789abcdef") == string::npos;
}

SheetJob::FileData SheetJob::Kept(const string &key) {
  FileData kept;
  if (!IsKey(key))
    return kept;
  const string folder = KeptFolder() + "/" + key;
  for (const string &f : Files(folder)) {
    gchar *data = 0;
    gsize size = 0;
    if (IsSheetFile(f) && g_file_get_contents((folder + "/" + f).c_str(), &data, &size, 0))
      kept[f] = string(data, size);
    g_free(data);
  }
  return kept;
}

bool SheetJob::Keep(const string &key, const FileData &files) {
  if (!IsKey(key) || !files.count("measures.mpos") || files.size() < 2)
    return false;
  for (const auto &file : files)
    if (!IsSheetFile(file.first))
      return false;

  const string folder = KeptFolder() + "/" + key;
  if (g_file_test((folder + "/measures.mpos").c_str(), G_FILE_TEST_EXISTS))
    return true;

  // As a whole, or not at all
  const string part = STRING(folder << ".part" << getpid());
  bool ok = g_mkdir_with_parents(part.c_str(), 0700) == 0;
  for (const auto &file : files)
    ok = ok && Write(part + "/" + file.first, file.second);
  if (!ok || rename(part.c_str(), folder.c_str()) != 0) {
    RemoveFolder(part);
    return false;
  }
  RemoveOldest(KeptFolder());
  return true;
}

bool SheetJob::Bundle(const Notation::Score &original, const string &folder) {
  const Notation::Score score = Written(original);
  if (score.Empty() || score.free)
    return false;
  const string into = folder + "/" + Key(score);
  SheetPages pages;
  if (Load(into, score.bpm, pages))
    return true;
  RemoveFolder(into);
  const string program = SheetMusic::Program(), work = SheetMusic::Folder();
  pages = SheetPages();
  return !program.empty() && !work.empty() && Make(program, work, score, into) && Load(into, score.bpm, pages);
}

shared_ptr<SheetJob> SheetJob::Start(Notation::Score original) {
  shared_ptr<SheetJob> job(new SheetJob);
  const Notation::Score score = Written(original);

  // Those that came with the game need nothing else
  const string program = SheetMusic::Program(), folder = SheetMusic::Folder();
  const string base = KeptFolder();
  const bool bundled = IsBundled(score), kept = IsKept(score);
  if (score.Empty() || score.free || (!bundled && !kept && (program.empty() || folder.empty()))) {
    job->m_done = true;
    return job;
  }

  const string bundled_folder = bundled ? BundledFolder(score) : "";
  thread([=] {
    SheetPages pages;
    if (bundled && Load(bundled_folder, score.bpm, pages)) {
      job->m_pages = std::move(pages);
      job->m_done = true;
      return;
    }
    pages = SheetPages();
    const string cache = base + "/" + Key(score);
    // Those kept need nothing else either
    if (program.empty() || folder.empty()) {
      if (kept && !Load(cache, score.bpm, pages))
        pages = SheetPages();
      job->m_pages = std::move(pages);
      job->m_done = true;
      return;
    }

    if (!Load(cache, score.bpm, pages)) {
      RemoveFolder(cache);
      pages = SheetPages();
      if (!Make(program, folder, score, cache) || !Load(cache, score.bpm, pages))
        pages = SheetPages();
      RemoveOldest(base);
    }
    else
      utime(cache.c_str(), 0);

    job->m_pages = std::move(pages);
    job->m_done = true;
  }).detach();
  return job;
}
