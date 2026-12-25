// -*- mode: c++; coding: utf-8 -*-

// Linthesia

// Copyright (C) 2026 rvn-d0t
// See COPYING for license information

#include "FilePicker.h"
#include "SheetMusic.h"

#ifdef __ANDROID__
#include <SDL.h>
#include <jni.h>
static JNIEnv *AndroidEnv() { return static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv()); }
#endif

#include <cstdlib>
#include <mutex>
#include <sstream>
#include <thread>

#include <glib.h>

using namespace std;

namespace FilePicker {

  struct Shared {
    mutex lock;
    bool open = false;
    bool picture = false;
    vector<string> chosen;
  };

  // Never deleted, since a thread may be running when the game ends (or a JNI callback arrives)
  static Shared &State() {
    static Shared *state = new Shared;
    return *state;
  }

#ifndef __ANDROID__
  const static int Timeout = 3600;  // seconds

  static string Find(const char *name) {
    gchar *path = g_find_program_in_path(name);
    const string found = path ? path : "";
    g_free(path);
    return found;
  }

#ifdef __APPLE__
  // In an AppleScript string
  static string Quoted(const string &text) {
    string quoted = "\"";
    for (const char c : text)
      quoted += (c == '"' || c == '\\') ? string("\\") + c : string(1, c);
    return quoted + "\"";
  }

  // The system's own chooser, which every Mac has: osascript, one path to a line
  static vector<string> MacCommand(const string &folder, bool picture) {
    const char *Songs = "\"mid\", \"midi\", \"musicxml\", \"mxl\", \"xml\", \"mscz\", \"mscx\", \"jpg\", \"jpeg\", \"png\", "
                        "\"mp3\", \"wav\", \"flac\", \"ogg\"";
    const char *Pictures = "\"jpg\", \"jpeg\", \"png\", \"bmp\", \"webp\"";
    const string where = g_file_test(folder.c_str(), G_FILE_TEST_IS_DIR) ? " default location (POSIX file " + Quoted(folder) + ")" : "";
    const string choose = string("choose file with prompt ") + (picture ? "\"Choose a picture\"" : "\"Add music\"") +
                          " of type {" + (picture ? Pictures : Songs) + "}" + where + (picture ? "" : " with multiple selections allowed");
    return { "osascript",
             "-e", "set chosen to " + choose,
             "-e", "if class of chosen is not list then set chosen to {chosen}",
             "-e", "set paths to {}",
             "-e", "repeat with aFile in chosen",
             "-e", "set end of paths to POSIX path of aFile",
             "-e", "end repeat",
             "-e", "set text item delimiters to linefeed",
             "-e", "return paths as text" };
  }
#endif

  static vector<string> Command(const string &folder, bool picture = false) {
    const char *Patterns = "*.mid *.midi *.musicxml *.mxl *.xml *.mscz *.mscx *.jpg *.jpeg *.png *.mp3 *.wav *.flac *.ogg "
                           "*.MID *.MIDI *.JPG *.JPEG *.PNG *.XML *.MXL *.MP3 *.WAV *.FLAC *.OGG";
    const char *chosen = getenv("LINTHESIA_PICKER");
    if (chosen)
      return *chosen ? vector<string>(1, chosen) : vector<string>();

#ifdef __APPLE__
    return MacCommand(folder, picture);
#endif

    string program = Find("zenity");
    if (picture) {
      const char *Pictures = "*.jpg *.jpeg *.png *.bmp *.webp *.JPG *.JPEG *.PNG";
      if (!program.empty())
        return { program, "--file-selection", "--title=Choose a picture", "--filename=" + folder + "/",
                 string("--file-filter=Pictures | ") + Pictures };
      program = Find("kdialog");
      if (!program.empty())
        return { program, "--title", "Choose a picture", "--getopenfilename", folder, string(Pictures) + "|Pictures" };
      return vector<string>();
    }
    if (!program.empty())
      return { program, "--file-selection", "--multiple", "--separator=\n", "--title=Add music",
               "--filename=" + folder + "/", string("--file-filter=Songs, scores, photos and audio | ") + Patterns };
    program = Find("kdialog");
    if (!program.empty())
      return { program, "--title", "Add music", "--multiple", "--separate-output", "--getopenfilename", folder,
               string(Patterns) + "|Songs, scores, photos and audio" };
    return vector<string>();
  }

  static bool Show(const string &folder, bool picture) {
    const vector<string> command = Command(folder, picture);
    if (command.empty())
      return false;

    lock_guard<mutex> guard(State().lock);
    if (State().open)
      return true;

    State().open = true;
    State().picture = picture;
    State().chosen.clear();
    thread([=] {
      string text;
      const bool ok = SheetMusic::Run(command, Timeout, &text);
      lock_guard<mutex> guard(State().lock);
      istringstream lines(ok ? text : "");
      for (string line; getline(lines, line);)
        if (!line.empty() && line[0] == '/')
          State().chosen.push_back(line);
      State().open = false;
    }).detach();
    return true;
  }

#endif // __ANDROID__

  bool Available() {
#ifdef __ANDROID__
    return true;
#else
    return !Command("/").empty();
#endif
  }

#ifdef __ANDROID__
  bool Start(const string &folder) {
    (void)folder;
    JNIEnv *env = AndroidEnv();
    if (!env) return false;
    jclass cls = env->FindClass("com/github/linthesia/LinthesiaActivity");
    if (!cls) return false;
    jmethodID mid = env->GetStaticMethodID(cls, "openFilePicker", "(Z)V");
    if (!mid) return false;
    env->CallStaticVoidMethod(cls, mid, (jboolean)JNI_FALSE);
    lock_guard<mutex> guard(State().lock);
    State().open = true;
    State().picture = false;
    State().chosen.clear();
    return true;
  }
  bool StartPicture(const string &folder) {
    (void)folder;
    JNIEnv *env = AndroidEnv();
    if (!env) return false;
    jclass cls = env->FindClass("com/github/linthesia/LinthesiaActivity");
    if (!cls) return false;
    jmethodID mid = env->GetStaticMethodID(cls, "openFilePicker", "(Z)V");
    if (!mid) return false;
    env->CallStaticVoidMethod(cls, mid, (jboolean)JNI_TRUE);
    lock_guard<mutex> guard(State().lock);
    State().open = true;
    State().picture = true;
    State().chosen.clear();
    return true;
  }
#else
  bool Start(const string &folder) { return Show(folder, false); }
  bool StartPicture(const string &folder) { return Show(folder, true); }
#endif

  bool IsOpen() {
    lock_guard<mutex> guard(State().lock);
    return State().open;
  }

  vector<string> Take() {
    lock_guard<mutex> guard(State().lock);
    vector<string> taken;
    if (!State().picture)
      taken.swap(State().chosen);
    return taken;
  }

  string TakePicture() {
    lock_guard<mutex> guard(State().lock);
    if (!State().picture || State().chosen.empty())
      return "";
    const string path = State().chosen.front();
    State().chosen.clear();
    return path;
  }
};

#ifdef __ANDROID__
// Called from Java when a file has been copied to the cache
extern "C" JNIEXPORT void JNICALL Java_com_github_linthesia_LinthesiaActivity_fileChosen(
    JNIEnv *env, jclass, jstring jpath) {
  const char *raw = env->GetStringUTFChars(jpath, nullptr);
  const std::string path = raw ? raw : "";
  if (raw) env->ReleaseStringUTFChars(jpath, raw);
  if (path.empty() || path[0] != '/')
    return;
  lock_guard<mutex> guard(FilePicker::State().lock);
  FilePicker::State().chosen.push_back(path);
  // Mark closed once at least one file arrived; Java calls this once per file
  FilePicker::State().open = false;
}
#endif
