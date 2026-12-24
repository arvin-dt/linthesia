// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "PhotoScan.h"
#include "MyMusic.h"
#include "SheetMusic.h"
#include "StringUtil.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

#include <SDL.h>
#include <SDL_image.h>
#include <glib.h>
#include <glib/gstdio.h>

#include <regex>

using namespace std;

namespace PhotoScan {

  const static int Timeout = 600;        // seconds, for each page
  const static int SmallWidth = 800;     // pixels
  // From each side, when it can't be read whole
  const static int TrimPercents[] = { 10, 4 };
  const static int MaxPixels = 100 * 1000 * 1000;

  string Program() {
    const char *chosen = getenv("LINTHESIA_HOMR");
    if (chosen && !*chosen)
      return "";

    gchar *path = g_find_program_in_path(chosen ? chosen : "homr");
    string program = path ? path : "";
    g_free(path);

    // Where uv and pipx put it, which may not be searched when started from the desktop
    if (program.empty() && !chosen) {
      const string local = string(g_get_home_dir()) + "/.local/bin/homr";
      if (g_file_test(local.c_str(), G_FILE_TEST_IS_EXECUTABLE))
        program = local;
    }
    return program;
  }

  string Status() {
    const char *chosen = getenv("LINTHESIA_HOMR");
    if (chosen && !*chosen)
      return "homr is turned off by LINTHESIA_HOMR.";
    const string program = Program();
    return program.empty() ? "homr wasn't found." : "homr was found: " + program;
  }

  static string Numbers(const vector<int> &bars) {
    const size_t MaxListed = 8;
    string text;
    for (size_t i = 0; i < bars.size() && i < MaxListed; ++i)
      text += STRING((i == 0 ? "" : ", ") << bars[i]);
    return text + (bars.size() > MaxListed ? "..." : "");
  }

  bool Check::Hopeless() const {
    return notes == 0 || (bars >= 4 && static_cast<int>(odd_bars.size()) * 3 > bars);
  }

  string Check::Text() const {
    string text;
    if (!odd_bars.empty())
      text = string("the length of bar") + (odd_bars.size() > 1 ? "s " : " ") + Numbers(odd_bars);
    if (!octaves.empty())
      text += (text.empty() ? "" : ", ") + string("the octave from bar") + (octaves.size() > 1 ? "s " : " ") + Numbers(octaves);
    if (cut)
      text += (text.empty() ? "" : ", ") + string("the edges, which had to be left out");
    if (small)
      text += (text.empty() ? "" : ", ") + string("everything, as the picture is small");
    return text;
  }

  struct Reader {
    Check check;
    string text;
    bool in_note = false, is_chord = false, is_rest = false, is_grace = false, move_back = false, move = false;
    long divisions = 1, beats = 0, beat_type = 0, duration = 0, position = 0, end = 0;
    vector<pair<int, bool> > lengths;  // bar, and whether it's as long as the meter says
  };

  static void OnStart(GMarkupParseContext *, const gchar *name, const gchar **names, const gchar **values,
                      gpointer data, GError **) {
    Reader &r = *static_cast<Reader *>(data);
    r.text.clear();
    const auto is = [&](const char *n) { return strcmp(name, n) == 0; };
    if (is("measure")) {
      ++r.check.bars;
      r.position = r.end = 0;
    }
    else if (is("note")) {
      r.in_note = true;
      r.is_chord = r.is_rest = r.is_grace = false;
      r.duration = 0;
    }
    else if (is("backup") || is("forward")) {
      r.move = true;
      r.move_back = is("backup");
      r.duration = 0;
    }
    else if (is("chord")) r.is_chord = true;
    else if (is("rest")) r.is_rest = true;
    else if (is("grace")) r.is_grace = true;
    else if (is("octave-shift")) {
      for (int i = 0; names[i]; ++i)
        if (strcmp(names[i], "type") == 0 && strcmp(values[i], "stop") != 0)
          r.check.octaves.push_back(r.check.bars);
    }
  }

  static void OnText(GMarkupParseContext *, const gchar *text, gsize size, gpointer data, GError **) {
    static_cast<Reader *>(data)->text.append(text, size);
  }

  static void OnEnd(GMarkupParseContext *, const gchar *name, gpointer data, GError **) {
    Reader &r = *static_cast<Reader *>(data);
    const auto is = [&](const char *n) { return strcmp(name, n) == 0; };
    const long number = min(1000000L, max(-1000000L, strtol(r.text.c_str(), 0, 10)));
    if (is("divisions")) r.divisions = max(1L, number);
    else if (is("beats")) r.beats = number;
    else if (is("beat-type")) r.beat_type = number;
    else if (is("duration")) r.duration = number;
    else if (is("clef-octave-change") && number != 0) r.check.octaves.push_back(r.check.bars);
    else if (is("note")) {
      r.check.notes += !r.is_rest;
      if (!r.is_chord && !r.is_grace)
        r.position += r.duration;
      r.in_note = false;
    }
    else if (is("backup") || is("forward")) {
      r.position += r.move_back ? -r.duration : r.duration;
      r.move = false;
    }
    else if (is("measure") && r.beats > 0 && r.beat_type > 0)
      r.lengths.push_back(make_pair(r.check.bars, r.end * r.beat_type == 4 * r.beats * r.divisions));
    r.end = max(r.end, r.position);
    r.text.clear();
  }

  string AsPiano(const string &xml) {
    static const regex name("(<(part-name|instrument-name)>)\\s*Voice\\s*(</\\2>)"),
                       sound("<instrument-sound>[^<]*</instrument-sound>"),
                       program("<midi-program>[^<]*</midi-program>");
    string out = regex_replace(xml, name, "$1Piano$3");
    out = regex_replace(out, sound, "<instrument-sound>keyboard.piano</instrument-sound>");
    return regex_replace(out, program, "<midi-program>1</midi-program>");
  }

  Check CheckMusicXml(const string &xml) {
    Reader reader;
    const GMarkupParser parser = { OnStart, OnEnd, OnText, 0, 0 };
    GMarkupParseContext *context = g_markup_parse_context_new(&parser, static_cast<GMarkupParseFlags>(0), &reader, 0);
    const bool ok = g_markup_parse_context_parse(context, xml.c_str(), static_cast<gssize>(xml.size()), 0) &&
                    g_markup_parse_context_end_parse(context, 0);
    g_markup_parse_context_free(context);
    if (!ok)
      return Check();

    // The first bar may be a pickup, and the last one then is shorter too
    for (const auto &l : reader.lengths)
      if (!l.second && l.first != 1 && l.first != reader.check.bars)
        reader.check.odd_bars.push_back(l.first);

    vector<int> &octaves = reader.check.octaves;
    octaves.erase(unique(octaves.begin(), octaves.end()), octaves.end());
    return reader.check;
  }

  // Staves go all across a page, so where there are none is between two
  int FindGutter(const vector<unsigned char> &gray, int width, int height) {
    if (width * 10 < height * 11 || width < 200 || height < 100)
      return 0;

    // Dark, compared with what is above and below
    const int reach = max(3, width / 160), run = max(9, width / 120);
    vector<int> ink(width, 0), length(width, 0);
    vector<int> above(width, 0);
    for (int x = 0; x < width; ++x)
      for (int y = 0; y < min(height, 2 * reach); ++y)
        above[x] += gray[static_cast<size_t>(y) * width + x];

    for (int y = reach; y + reach < height; ++y) {
      int in_row = 0;
      for (int x = 0; x < width; ++x) {
        const int mean = above[x] / (2 * reach);
        const bool dark = gray[static_cast<size_t>(y) * width + x] + 18 < mean;
        in_row = dark ? in_row + 1 : 0;
        // The whole run counts, once it's long enough to be of a staff
        if (in_row == run)
          for (int i = x - run + 1; i <= x; ++i)
            ++ink[i];
        else if (in_row > run)
          ++ink[x];
        above[x] += gray[static_cast<size_t>(y + reach) * width + x] - gray[static_cast<size_t>(y - reach) * width + x];
      }
    }

    // Smooth, so that a gap has to be as wide as one between pages
    const int half = max(1, width / 120);
    vector<int> sum(width + 1, 0);
    for (int x = 0; x < width; ++x)
      sum[x + 1] = sum[x] + ink[x];
    vector<int> smooth;
    for (int x = half; x + half < width; ++x)
      smooth.push_back((sum[x + half + 1] - sum[x - half]));

    vector<int> sorted = smooth;
    sort(sorted.begin(), sorted.end());
    const int usual = sorted[sorted.size() / 2];
    if (usual <= 0)
      return 0;

    // The widest gap near the middle
    int best = 0, where = 0, start = -1;
    for (int x = width * 35 / 100; x <= width * 65 / 100; ++x) {
      const bool empty = x < width * 65 / 100 && x - half < static_cast<int>(smooth.size()) && smooth[x - half] * 4 < usual;
      if (empty && start < 0)
        start = x;
      else if (!empty && start >= 0) {
        if (x - start > best) {
          best = x - start;
          where = (start + x) / 2;
        }
        start = -1;
      }
    }
    return where;
  }

  static bool ReadFile(const string &path, string &data) {
    gchar *text = 0;
    gsize size = 0;
    if (!g_file_get_contents(path.c_str(), &text, &size, 0))
      return false;
    data.assign(text, size);
    g_free(text);
    return true;
  }

  static SDL_Surface *Load(const string &data) {
    SDL_Surface *loaded = IMG_Load_RW(SDL_RWFromConstMem(data.data(), static_cast<int>(data.size())), 1);
    if (loaded && static_cast<long long>(loaded->w) * loaded->h > MaxPixels) {
      SDL_FreeSurface(loaded);
      loaded = 0;
    }
    SDL_Surface *image = loaded ? SDL_ConvertSurfaceFormat(loaded, SDL_PIXELFORMAT_RGB24, 0) : 0;
    SDL_FreeSurface(loaded);
    return image;
  }

  static bool SavePart(SDL_Surface *image, SDL_Rect part, const string &path) {
    SDL_Surface *out = SDL_CreateRGBSurfaceWithFormat(0, part.w, part.h, 24, SDL_PIXELFORMAT_RGB24);
    const bool ok = out && SDL_BlitSurface(image, &part, out, 0) == 0 && IMG_SavePNG(out, path.c_str()) == 0;
    SDL_FreeSurface(out);
    return ok;
  }

  // homr writes the result beside the first picture. It joins several, and
  // the meter goes on from one to the next.
  static bool Recognize(const string &program, const vector<string> &pictures, string &xml) {
    const string out = pictures[0].substr(0, pictures[0].find_last_of('.')) + ".musicxml";
    unlink(out.c_str());
    vector<string> command = { "nice", "-n", "15", program };
    command.insert(command.end(), pictures.begin(), pictures.end());
    const bool ok = SheetMusic::Run(command, Timeout * static_cast<int>(pictures.size()), 0) && ReadFile(out, xml) &&
                    CheckMusicXml(xml).bars > 0;
    unlink(out.c_str());
    return ok;
  }

  // Rotated as the camera says, the sides are the other way around
  static bool IsTurned(const string &data) {
    const size_t exif = data.substr(0, 4096).find(string("Exif\0\0", 6));
    if (exif == string::npos || exif + 14 > data.size())
      return false;
    const size_t tiff = exif + 6;
    const bool little = data[tiff] == 'I';
    const auto number = [&](size_t at, int bytes) {
      unsigned long value = 0;
      for (int i = 0; i < bytes && at + i < data.size(); ++i)
        value |= static_cast<unsigned long>(static_cast<unsigned char>(data[at + i])) << 8 * (little ? i : bytes - 1 - i);
      return value;
    };
    const size_t table = tiff + number(tiff + 4, 4);
    const unsigned long count = number(table, 2);
    for (unsigned long i = 0; i < count && i < 200; ++i)
      if (number(table + 2 + i * 12, 2) == 0x0112)
        return number(table + 2 + i * 12 + 8, 2) > 1;
    return false;
  }

  // homr leaves other files too. There are no folders inside.
  static void RemoveFolder(const string &folder) {
    if (GDir *dir = g_dir_open(folder.c_str(), 0, 0)) {
      while (const gchar *name = g_dir_read_name(dir))
        unlink((folder + "/" + name).c_str());
      g_dir_close(dir);
    }
    rmdir(folder.c_str());
  }

  // Of games that ended while reading
  static void RemoveAbandoned(const string &folder) {
    vector<string> found;
    if (GDir *dir = g_dir_open(folder.c_str(), 0, 0)) {
      while (const gchar *name = g_dir_read_name(dir)) {
        const pid_t pid = g_str_has_prefix(name, "photo") ? atoi(name + 5) : 0;
        if (pid > 0 && kill(pid, 0) != 0 && errno == ESRCH)
          found.push_back(folder + "/" + name);
      }
      g_dir_close(dir);
    }
    for (const string &f : found)
      RemoveFolder(f);
  }

  // One page, or half of a photo of two
  struct Part {
    string file, photo;
    SDL_Rect area;
    bool small, turned;
  };

  // Writes the pages of a photo. Turned pictures are left to homr, which turns them.
  static void Prepare(const string &photo, const string &base, vector<Part> &parts) {
    string data;
    if (!MyMusic::ReadPhoto(photo, data))
      return;

    SDL_Surface *image = Load(data);
    Part part;
    part.photo = photo;
    part.turned = IsTurned(data);
    part.small = image && min(image->w, image->h) < SmallWidth;
    part.area = { 0, 0, image ? image->w : 0, image ? image->h : 0 };

    int gutter = 0;
    if (image && !part.turned) {
      vector<unsigned char> gray(static_cast<size_t>(image->w) * image->h);
      for (int y = 0; y < image->h; ++y) {
        const unsigned char *p = static_cast<unsigned char *>(image->pixels) + y * image->pitch;
        for (int x = 0; x < image->w; ++x, p += 3)
          gray[static_cast<size_t>(y) * image->w + x] = static_cast<unsigned char>((p[0] + 2 * p[1] + p[2]) / 4);
      }
      gutter = FindGutter(gray, image->w, image->h);
    }

    if (gutter > 0) {
      const int width = part.area.w;
      for (int half = 0; half < 2; ++half) {
        part.area.x = half ? gutter : 0;
        part.area.w = half ? width - gutter : gutter;
        part.file = STRING(base << "-" << half + 1 << ".png");
        if (SavePart(image, part.area, part.file))
          parts.push_back(part);
      }
    }
    else {
      part.file = base + (data.compare(0, 4, "\x89PNG") == 0 ? ".png" : ".jpg");
      if (g_file_set_contents(part.file.c_str(), data.data(), static_cast<gssize>(data.size()), 0))
        parts.push_back(part);
    }
    SDL_FreeSurface(image);
  }

  // What is around the paper can be too much for it, so without some of that
  static bool RecognizeInside(const string &program, const Part &part, const string &file, string &xml) {
    string data;
    SDL_Surface *image = !part.turned && MyMusic::ReadPhoto(part.photo, data) ? Load(data) : 0;
    bool ok = false;
    for (int percent : TrimPercents) {
      if (ok || !image)
        break;
      SDL_Rect r = part.area;
      const int dx = r.w * percent / 100, dy = r.h * percent / 100;
      r = { r.x + dx, r.y + dy, r.w - 2 * dx, r.h - 2 * dy };
      ok = SavePart(image, r, file) && Recognize(program, { file }, xml);
      unlink(file.c_str());
    }
    SDL_FreeSurface(image);
    return ok;
  }

  vector<Page> Read(const string &program, const vector<string> &photos, const string &folder, int &count) {
    vector<Page> pages;
    count = 0;

    static atomic<int> runs(0);
    const string work = STRING(folder << "/photo" << getpid() << "-" << ++runs);
    RemoveAbandoned(folder);
    RemoveFolder(work);
    if (g_mkdir(work.c_str(), 0700) != 0)
      return pages;

    vector<Part> parts;
    size_t unusable = 0;
    bool small = false;
    for (size_t i = 0; i < photos.size(); ++i) {
      const size_t before = parts.size();
      Prepare(photos[i], STRING(work << "/page" << i + 1), parts);
      unusable += parts.size() == before;
    }
    count = static_cast<int>(parts.size() + unusable);

    vector<string> files;
    for (const Part &p : parts) {
      files.push_back(p.file);
      small = small || p.small;
    }

    Page all;
    const bool joined = parts.size() > 1 && unusable == 0 && Recognize(program, files, all.xml);
    if (joined) {
      all.check = CheckMusicXml(all.xml);
      all.check.small = small;
      pages.push_back(all);
    }

    // If they can't be read together, then those that can be
    for (size_t i = 0; i < parts.size() && !joined; ++i) {
      Page page;
      bool cut = false;
      if (!Recognize(program, { parts[i].file }, page.xml)) {
        cut = RecognizeInside(program, parts[i], work + "/page-trim.png", page.xml);
        if (!cut)
          continue;
      }
      page.number = count > 1 ? static_cast<int>(i) + 1 : 0;
      page.check = CheckMusicXml(page.xml);
      page.check.small = parts[i].small;
      page.check.cut = cut;
      pages.push_back(page);
    }

    RemoveFolder(work);
    return pages;
  }

  bool IsMissing() {
    const char *chosen = getenv("LINTHESIA_HOMR");
    return (!chosen || *chosen) && Program().empty();
  }

  string MakeCommand(const string &target) {
    const char *folder = getenv("LINTHESIA_SOURCE");
    const string source = folder ? folder : SOURCE_FOLDER;
    if (source.empty() || !g_file_test((source + "/extra/extras.sh").c_str(), G_FILE_TEST_EXISTS) ||
        !g_file_test((source + "/Makefile").c_str(), G_FILE_TEST_EXISTS))
      return "";

    gchar *quoted = g_shell_quote(source.c_str());
    const string plain = source.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/._-") ==
                         string::npos ? source : string(quoted);
    g_free(quoted);
    return "make -C " + plain + " " + target;
  }

  const vector<string> &Commands() {
    static const vector<string> commands = {
      "sudo snap install astral-uv --classic",
      "uv tool install --python 3.12 'homr[cpu] @ git+https://github.com/liebharc/homr@" HOMR_COMMIT "'",
      "~/.local/bin/homr --init"
    };
    return commands;
  }
};
