// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// See COPYING for license information

#include "MyMusic.h"
#include "StringUtil.h"

#include <glib.h>

#include <algorithm>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace std;

namespace MyMusic {

  const static int MaxFiles = 2000;
  const static int MaxEntries = 50000;
  const static int MaxDepth = 12;
  const static off_t MaxFileSize = 20 * 1024 * 1024;

  static vector<string> drops;

  string Path() {
    const char *music = g_get_user_special_dir(G_USER_DIRECTORY_MUSIC);
    const string path = (music ? string(music) : string(g_get_home_dir()) + "/Music") + "/Linthesia";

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

  bool IsDirectory(const string &path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
  }

  string Result::Message() const {
    string text;
    if (added > 0)
      text = STRING("Added " << added << (added == 1 ? " song" : " songs"));
    if (already_there > 0)
      text += STRING((text.empty() ? "" : ", ") << already_there << " already there");
    if (failed > 0)
      text += STRING((text.empty() ? "" : ", ") << failed << " not usable");
    if (text.empty())
      text = "No MIDI files found";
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

  // Reads regular files that look like MIDI
  static bool ReadMidi(const string &path, string &data) {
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
    return ok && n == 0 && (data.compare(0, 4, "MThd") == 0 || data.compare(0, 4, "RIFF") == 0);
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
    if (!ReadMidi(source, data)) {
      result.failed++;
      return;
    }

    const string name = BaseName(source);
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
          return;
        }
        continue;
      }

      if (g_mkdir_with_parents(folder.c_str(), 0755) == 0 && WriteNew(path, data))
        result.added++;
      else
        result.failed++;
      return;
    }

    result.failed++;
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
          result.added + result.already_there + result.failed >= MaxFiles) {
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

    if (IsInside(from, to)) {
      result.already_there++;
      return;
    }

    if (IsDirectory(from)) {
      int entries = 0;
      ImportFolder(from, to + "/" + BaseName(from), 0, entries, result);
    }
    else if (IsMidiName(source) && IsMidiName(from))
      ImportFile(from, to, result);
    else
      result.failed++;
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
