// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "MyMusic.h"
#include "Playability.h"
#include "StringUtil.h"

#include <glib.h>

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <iterator>
#include <map>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

using namespace std;

namespace MyMusic {

  const static int MaxFiles = 2000;
  const static int MaxEntries = 50000;
  const static int MaxDepth = 12;
  const static off_t MaxFileSize = 20 * 1024 * 1024;
  const static off_t MaxAudioSize = 500 * 1024 * 1024;

  static vector<string> drops;

  string Where() {
#ifdef __APPLE__
    // Always ~/Music there. glib would ask the system, which doesn't go by
    // HOME, and the tests would write into the real one.
    const char *music = 0;
#else
    const char *music = g_get_user_special_dir(G_USER_DIRECTORY_MUSIC);
#endif
    return (music ? string(music) : string(g_get_home_dir()) + "/Music") + "/Linthesia";
  }

  string Path() {
    const string path = Where();

    if (g_mkdir_with_parents(path.c_str(), 0755) != 0 || !IsDirectory(path))
      return "";

    return path;
  }

  bool IsMidiName(const string &filename) {
    const size_t dot = filename.find_last_of('.');
    if (dot == string::npos)
      return false;

    const string extension = StringLower(filename.substr(dot));
    return extension == ".mid" || extension == ".midi";
  }

  bool IsScoreName(const string &filename) {
    const size_t dot = filename.find_last_of('.');
    if (dot == string::npos || dot == 0)
      return false;

    const string extension = StringLower(filename.substr(dot));
    return extension == ".musicxml" || extension == ".mxl" || extension == ".xml" ||
           extension == ".mscz" || extension == ".mscx";
  }

  bool IsPhotoName(const string &filename) {
    const size_t dot = filename.find_last_of('.');
    if (dot == string::npos || dot == 0)
      return false;

    const string extension = StringLower(filename.substr(dot));
    return extension == ".jpg" || extension == ".jpeg" || extension == ".png";
  }

  bool BelongsTo(const string &filename, const string &song_name) {
    const size_t dot = filename.find_last_of('.');
    if (dot == string::npos)
      return false;
    const string base = filename.substr(0, dot);
    if (IsScoreName(filename))
      return base == song_name;
    if (!IsPhotoName(filename) || base.compare(0, song_name.size(), song_name) != 0)
      return false;
    const string page = base.substr(song_name.size());
    return page.empty() || (page.size() >= 2 && page.size() <= 3 && page[0] == '-' &&
                            all_of(page.begin() + 1, page.end(), [](char ch) { return isdigit(static_cast<unsigned char>(ch)) != 0; }));
  }

  bool IsAudioName(const string &filename) {
    const size_t dot = filename.find_last_of('.');
    if (dot == string::npos || dot == 0)
      return false;

    const string extension = StringLower(filename.substr(dot));
    return extension == ".mp3" || extension == ".wav" || extension == ".flac" || extension == ".ogg";
  }

  bool IsDirectory(const string &path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
  }

  void Result::Join(const Result &other) {
    added += other.added;
    already_there += other.already_there;
    failed += other.failed;
    need_musescore += other.need_musescore;
    need_homr += other.need_homr;
    unreadable += other.unreadable;
    need_audio += other.need_audio;
    unheard += other.unheard;
    cancelled += other.cancelled;
    limited = limited || other.limited;
    audio_left = audio_left || other.audio_left;
    checks.insert(checks.end(), other.checks.begin(), other.checks.end());
  }

  string Result::Message() const {
    string text;
    if (added > 0)
      text = STRING("Added " << added << (added == 1 ? " song" : " songs"));
    if (already_there > 0)
      text += STRING((text.empty() ? "" : ", ") << already_there << " already there");
    if (failed > 0)
      text += STRING((text.empty() ? "" : ", ") << failed << " not usable");
    if (need_musescore > 0)
      text += STRING((text.empty() ? "" : ", ") << need_musescore << (need_musescore == 1 ? " score needs" : " scores need") <<
                     " MuseScore 4. See Sheet in Help.");
    if (unreadable > 0)
      text += STRING((text.empty() ? "" : ", ") << unreadable << (unreadable == 1 ? " photo" : " photos") << " couldn't be read");
    if (need_homr > 0)
      text += STRING((text.empty() ? "" : ", ") << need_homr << (need_homr == 1 ? " photo needs" : " photos need") <<
                     " homr. See Photos in Help.");
    if (unheard > 0)
      text += STRING((text.empty() ? "" : ", ") << unheard << (unheard == 1 ? " recording" : " recordings") << " couldn't be read");
    if (need_audio > 0)
      text += STRING((text.empty() ? "" : ", ") << need_audio << (need_audio == 1 ? " recording needs" : " recordings need") <<
                     " linthesia-audio. See Audio in Help.");
    if (cancelled > 0)
      text += STRING((text.empty() ? "" : ", ") << cancelled << " cancelled");
    if (checks.size() == 1)
      text += ". Check " + checks[0];
    else if (!checks.empty())
      text += STRING(". " << checks.size() << " to check, see Uploads in My Music");
    if (text.empty())
      text = audio_left ? "Drop recordings by themselves, not in a folder" : "No MIDI files or scores found";
    if (limited)
      text += " (stopped: too many files)";
    return text;
  }

  static string BaseName(const string &path) {
    return path.substr(path.find_last_of('/') + 1);
  }

  static string RealPath(const string &path) {
    char *real = realpath(path.c_str(), 0);
    const string result = real ? real : "";
    free(real);
    return result;
  }

  static bool IsInside(const string &path, const string &folder) {
    return folder == "/" || path == folder || path.compare(0, folder.size() + 1, folder + "/") == 0;
  }

  static bool ReadFile(const string &path, string &data) {
    // Not blocking, in case it's a pipe
    const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
      return false;

    struct stat st;
    bool ok = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size <= MaxFileSize;

    data.clear();
    char buffer[65536];
    ssize_t n = 0;
    while (ok && (n = read(fd, buffer, sizeof(buffer))) > 0)
      data.append(buffer, n);

    close(fd);
    return ok && n == 0;
  }

  bool ReadMidi(const string &path, string &data) {
    return ReadFile(path, data) && (data.compare(0, 4, "MThd") == 0 || data.compare(0, 4, "RIFF") == 0);
  }

  bool ReadScore(const string &path, string &data) {
    if (!ReadFile(path, data))
      return false;

    // Compressed ones are zip files
    const string extension = StringLower(path.substr(path.find_last_of('.') + 1));
    if (extension == "mxl" || extension == "mscz")
      return data.compare(0, 2, "PK") == 0;

    // Other things are XML files too. Some programs write it as UTF-16.
    string start = data.substr(0, 8192);
    start.erase(remove(start.begin(), start.end(), '\0'), start.end());
    if (extension == "mscx")
      return start.find("<museScore") != string::npos;
    return start.find("score-partwise") != string::npos || start.find("score-timewise") != string::npos;
  }

  // Fails if path exists, and leaves nothing behind if it can't finish
  static bool WriteNew(const string &path, const string &data) {
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (fd < 0)
      return false;

    size_t done = 0;
    while (done < data.size()) {
      const ssize_t n = write(fd, data.data() + done, data.size() - done);
      if (n <= 0)
        break;
      done += n;
    }

    const bool ok = (close(fd) == 0) && done == data.size();
    if (!ok)
      unlink(path.c_str());
    return ok;
  }

  static void ImportFile(const string &source, const string &folder, Result &result) {
    string data;
    if (ReadMidi(source, data))
      Add(data, BaseName(source), folder, result);
    else
      result.failed++;
  }

  string Score::Readable() const {
    // Wherever it is now, through this process
#ifdef __APPLE__
    char path[PATH_MAX];
    return open && fcntl(*open, F_GETPATH, path) != -1 ? string(path) : source;
#else
    return open ? STRING("/proc/" << getpid() << "/fd/" << *open) : source;
#endif
  }

  static shared_ptr<int> KeepOpen(const string &path) {
    const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
      return shared_ptr<int>();
    return shared_ptr<int>(new int(fd), [](int *f) { close(*f); delete f; });
  }

  static Score MakeScore(const string &source, const string &folder, bool photo) {
    Score s;
    s.source = source;
    s.folder = folder;
    s.photo = photo;
    s.name = NameOf(source);
    return s;
  }

  // An XML file that's something else is nobody's score
  static void ListScore(const string &source, const string &folder, Result &result) {
    string data;
    const string extension = StringLower(source.substr(source.find_last_of('.') + 1));
    if (ReadScore(source, data))
      result.scores.push_back(MakeScore(source, folder, false));
    else if (extension != "xml")
      result.failed++;
  }

  bool ReadPhoto(const string &path, string &data) {
    return ReadFile(path, data) && (data.compare(0, 3, "\xff\xd8\xff") == 0 || data.compare(0, 4, "\x89PNG") == 0);
  }

  bool IsAudio(const string &path) {
    const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
      return false;

    struct stat st;
    char start[12] = "";
    const bool ok = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size <= MaxAudioSize &&
                    read(fd, start, sizeof(start)) == static_cast<ssize_t>(sizeof(start));
    close(fd);
    if (!ok)
      return false;

    // MP3 may begin with its title, or right away
    const string s(start, sizeof(start));
    return s.compare(0, 3, "ID3") == 0 || s.compare(0, 4, "fLaC") == 0 || s.compare(0, 4, "OggS") == 0 ||
           (s.compare(0, 4, "RIFF") == 0 && s.compare(8, 4, "WAVE") == 0) ||
           (s[0] == '\xff' && (s[1] & 0xe0) == 0xe0);
  }

  string Add(const string &data, const string &name, const string &folder, Result &result) {
    const size_t dot = name.find_last_of('.');

    // A different song with the same name gets a number
    for (int i = 1; i < 100; ++i) {
      const string path = folder + "/" +
        (i == 1 ? name : STRING(name.substr(0, dot) << " (" << i << ")" << name.substr(dot)));

      struct stat st;
      if (lstat(path.c_str(), &st) == 0) {
        string existing;
        if (ReadMidi(path, existing) && existing == data) {
          result.already_there++;
          result.songs.push_back(path);
          return path;
        }
        continue;
      }

      if (g_mkdir_with_parents(folder.c_str(), 0755) == 0 && WriteNew(path, data)) {
        result.added++;
        result.songs.push_back(path);
        Playability::OfFile(path);
        return path;
      }
      break;
    }

    result.failed++;
    return "";
  }

  static void ImportFolder(const string &source, const string &destination,
                           int depth, int &entries, Result &result) {
    DIR *dir = opendir(source.c_str());
    if (!dir)
      return;

    vector<string> names;
    while (struct dirent *ent = readdir(dir)) {
      if (ent->d_name[0] != '.')
        names.push_back(ent->d_name);
    }
    closedir(dir);
    sort(names.begin(), names.end());

    for (size_t i = 0; i < names.size(); ++i) {
      if (++entries > MaxEntries || depth > MaxDepth ||
          result.added + result.already_there + result.failed + static_cast<int>(result.scores.size()) >= MaxFiles) {
        result.limited = true;
        return;
      }

      const string path = source + "/" + names[i];
      struct stat st;
      if (lstat(path.c_str(), &st) != 0)
        continue;

      if (S_ISDIR(st.st_mode))
        ImportFolder(path, destination + "/" + names[i], depth + 1, entries, result);
      else if (IsMidiName(names[i]) && !IsDirectory(path))
        ImportFile(path, destination, result);
      else if (IsScoreName(names[i]) && !IsDirectory(path))
        ListScore(path, destination, result);
      else if (IsPhotoName(names[i]) && !IsDirectory(path))
        result.scores.push_back(MakeScore(path, destination, true));
      else if (IsAudioName(names[i]))
        result.audio_left = true;
    }
  }

  void Import(const string &source, const string &destination, Result &result) {
    const string from = RealPath(source);
    const string to = RealPath(destination);

    // Copying a folder into itself would never end
    if (from.empty() || to.empty() || (IsDirectory(from) && IsInside(to, from))) {
      result.failed++;
      return;
    }

      // May be kept beside the songs
    const auto list_audio = [&](const string &folder) {
      if (!IsAudio(from)) {
        result.failed++;
        return;
      }
      Score s = MakeScore(from, folder, false);
      s.audio = true;
      s.open = KeepOpen(from);
      result.scores.push_back(s);
    };
    if (IsInside(from, to) && !IsDirectory(from) && IsAudioName(from)) {
      list_audio(from.substr(0, from.find_last_of('/')));
      return;
    }

    // A photo kept beside its song, to be read again
    if (IsInside(from, to) && !IsDirectory(from) && IsPhotoName(from)) {
      result.scores.push_back(MakeScore(from, from.substr(0, from.find_last_of('/')), true));
      return;
    }

    // A score that was made here, and then corrected
    if (IsInside(from, to) && !IsDirectory(from) && IsScoreName(from)) {
      ListScore(from, from.substr(0, from.find_last_of('/')), result);
      return;
    }

    // A song that's there already, to make something else of
    if (IsInside(from, to) && !IsDirectory(from) && IsMidiName(from)) {
      string data;
      if (ReadMidi(from, data))
        result.again.push_back(from);
      else
        result.failed++;
      return;
    }

    if (IsInside(from, to)) {
      result.already_there++;
      return;
    }

    if (IsDirectory(from)) {
      int entries = 0;
      const size_t before = result.scores.size();
      const int songs = result.added + result.already_there + result.failed;
      ImportFolder(from, to + "/" + BaseName(from), 0, entries, result);

      // Beside songs, pictures are something else, such as covers
      const auto start = result.scores.begin() + before;
      if (result.added + result.already_there + result.failed > songs ||
          any_of(start, result.scores.end(), [](const Score &s) { return !s.photo; }))
        result.scores.erase(remove_if(start, result.scores.end(), [](const Score &s) { return s.photo; }), result.scores.end());
    }
    else if (IsMidiName(source) && IsMidiName(from))
      ImportFile(from, to, result);
    else if (IsAudioName(source) && IsAudioName(from))
      list_audio(to);
    else if (IsPhotoName(source) && IsPhotoName(from))
      result.scores.push_back(MakeScore(from, to, true));
    else if (IsScoreName(source) && IsScoreName(from)) {
      const size_t before = result.scores.size();
      const int failed = result.failed;
      ListScore(from, to, result);
      // Dropped by itself, so it was meant to be one
      if (result.scores.size() == before && result.failed == failed)
        result.failed++;
    }
    else
      result.failed++;
  }

  static string Extension(const string &path) {
    const string name = BaseName(path);
    const size_t dot = name.find_last_of('.');
    return dot == string::npos || dot == 0 ? "" : StringLower(name.substr(dot));
  }

  string RecordingName(const string &song) {
    string name = song;
    // Without what's said of the song, from the end: "Song (piano cover, easy) (2)"
    while (name.size() > 3 && name[name.size() - 1] == ')') {
      const size_t open = name.rfind(" (");
      if (open == string::npos || open == 0)
        break;
      const string inside = name.substr(open + 2, name.size() - open - 3);
      const bool number = !inside.empty() && all_of(inside.begin(), inside.end(), [](char c) { return isdigit(static_cast<unsigned char>(c)); });
      const bool said = inside == "piano cover" || inside == "as played" || inside == "easy" || inside == "simpler" || inside == "fuller" ||
                        inside == "piano cover, easy" || inside == "piano cover, simpler" || inside == "piano cover, fuller";
      if (!number && !said)
        break;
      name.erase(open);
    }
    return name;
  }

  static string Folder(const string &path) {
    return path.substr(0, path.find_last_of('/'));
  }

  void KeepRecording(const Score &recording, const string &song) {
    const string music = Path();
    const string from = RealPath(recording.source);
    if (music.empty() || song.empty() || (!from.empty() && IsInside(from, RealPath(music))))
      return;

    // Another song of it may have kept it already
    const string to = Folder(song) + "/" + RecordingName(NameOf(song)) + Extension(recording.source);
    const int in = open(recording.Readable().c_str(), O_RDONLY | O_CLOEXEC);
    const int out = in < 0 ? -1 : open(to.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    bool ok = out >= 0;
    char buffer[65536];
    ssize_t n = 0;
    off_t total = 0;
    while (ok && (n = read(in, buffer, sizeof(buffer))) > 0) {
      total += n;
      ok = total <= MaxAudioSize && write(out, buffer, n) == n;
    }
    ok = ok && n == 0;
    if (out >= 0 && (close(out) != 0 || !ok))
      unlink(to.c_str());
    if (in >= 0)
      close(in);
  }

  string RecordingPath(const string &song) {
    const string base = Folder(song) + "/" + RecordingName(NameOf(song));
    for (const char *extension : { ".mp3", ".flac", ".ogg", ".wav", ".MP3", ".FLAC", ".OGG", ".WAV" })
      if (IsAudio(base + extension))
        return base + extension;
    return "";
  }

  bool RecordingOf(const string &song, Score &recording) {
    const string path = RecordingPath(song);
    if (path.empty())
      return false;
    recording = MakeScore(path, Folder(path), false);
    recording.audio = true;
    recording.open = KeepOpen(path);
    return recording.open != nullptr;
  }

  string NameOf(const string &path) {
    const string name = BaseName(path);
    const size_t dot = name.find_last_of('.');
    return dot == string::npos || dot == 0 || IsDirectory(path) ? name : name.substr(0, dot);
  }

  // The number of the page at the end, or 0. Longer numbers are something else, like dates.
  static int PageNumber(const string &name, string &title) {
    size_t digits = name.size();
    while (digits > 0 && isdigit(static_cast<unsigned char>(name[digits - 1])))
      --digits;
    const size_t count = name.size() - digits;
    if (count < 1 || count > 2 || digits < 2 || name[digits - 1] != '-')
      return 0;
    title = name.substr(0, digits - 1);
    while (title.size() > 1 && title[title.size() - 1] == ' ')
      title.erase(title.size() - 1);
    return atoi(name.c_str() + digits);
  }

  void JoinPages(vector<Score> &scores) {
    typedef map<int, size_t> Pages;
    map<pair<string, string>, Pages> songs;
    for (size_t i = 0; i < scores.size(); ++i) {
      string title;
      const int page = scores[i].photo ? PageNumber(scores[i].name, title) : 0;
      if (page > 0)
        songs[make_pair(scores[i].folder, title)].insert(make_pair(page, i));
    }

    set<size_t> joined;
    for (const auto &song : songs) {
      // All of them, from the first one on
      const Pages &pages = song.second;
      if (pages.size() < 2 || pages.begin()->first != 1 || pages.rbegin()->first != static_cast<int>(pages.size()))
        continue;

      Score &first = scores[pages.begin()->second];
      first.name = song.first.second;
      for (auto p = next(pages.begin()); p != pages.end(); ++p) {
        first.pages.push_back(scores[p->second].source);
        joined.insert(p->second);
      }
    }

    vector<Score> kept;
    for (size_t i = 0; i < scores.size(); ++i)
      if (!joined.count(i))
        kept.push_back(scores[i]);
    scores.swap(kept);
  }

  bool CanRename(const string &path) {
    const string music = Path();
    // The game puts things into these
    return !music.empty() && path != music && path.find("/../") == string::npos && IsInside(path, music) &&
           path != music + "/Sheet Music" && path != music + "/Recordings";
  }

  static bool IsThere(const string &path) {
    struct stat st;
    return lstat(path.c_str(), &st) == 0;
  }

  string Rename(const string &path, const string &wanted, string &new_path) {
    string name = wanted;
    while (!name.empty() && name[name.size() - 1] == ' ')
      name.erase(name.size() - 1);
    name.erase(0, name.find_first_not_of(' '));

    if (name.empty())
      return "It needs a name.";
    if (name[0] == '.' || name.find('/') != string::npos)
      return "It can't begin with a dot, or have a slash in it.";
    if (name.size() > 200)
      return "The name is too long.";
    if (!CanRename(path) || !IsThere(path))
      return "It isn't there any more.";

    const string folder = path.substr(0, path.find_last_of('/')), old_name = NameOf(path);
    if (name == old_name) {
      new_path = path;
      return "";
    }

    // The song first, then what belongs to it
    vector<pair<string, string> > moves;
    moves.push_back(make_pair(path, folder + "/" + name + BaseName(path).substr(old_name.size())));
    if (!IsDirectory(path))
      if (DIR *dir = opendir(folder.c_str())) {
        while (struct dirent *ent = readdir(dir)) {
          const string file = ent->d_name, whole = folder + "/" + file;
          if (BelongsTo(file, old_name) && !IsDirectory(whole))
            moves.push_back(make_pair(whole, folder + "/" + name + file.substr(old_name.size())));
        }
        closedir(dir);
      }

    for (const auto &m : moves)
      if (IsThere(m.second))
        return "There's already something with that name.";
    if (moves[0].second == Path() + "/Sheet Music")
      return "The game uses that name.";

    for (size_t i = 0; i < moves.size(); ++i)
      if (rename(moves[i].first.c_str(), moves[i].second.c_str()) != 0) {
        // All or nothing
        while (i-- > 0)
          rename(moves[i].second.c_str(), moves[i].first.c_str());
        return "It couldn't be renamed.";
      }

    new_path = moves[0].second;
    return "";
  }

  void QueueDrop(const string &path) {
    drops.push_back(path);
  }

  bool HasDrops() {
    return !drops.empty();
  }

  vector<string> TakeDrops() {
    vector<string> taken;
    taken.swap(drops);
    return taken;
  }
};
