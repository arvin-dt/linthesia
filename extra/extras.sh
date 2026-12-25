#!/bin/sh
# Installs the optional programs, or tells about them. Called by the Makefile.
#   extras.sh sheet-music | photos | audio | links | all | status | check | uninstall-photos | uninstall-audio
# What is there already is left alone. FORCE=1 replaces another version of homr.
set -eu

[ "$(id -u)" != 0 ] || { echo "Run this as your own user, without sudo." >&2; exit 1; }

dir=$(cd "$(dirname "$0")" && pwd)
commit=$(cat "$dir/homr.version")
repo=https://github.com/liebharc/homr
spec="homr[cpu] @ git+$repo@$commit"

say() { echo "$*"; }
darwin() { [ "$(uname -s)" = Darwin ]; }

# macOS has no timeout
with_timeout() {
  if command -v timeout >/dev/null 2>&1; then timeout "$@"
  elif command -v gtimeout >/dev/null 2>&1; then gtimeout "$@"
  else shift; "$@"; fi
}

need_brew() {
  command -v brew >/dev/null 2>&1 || fail "There's no Homebrew here, so this can't install $1. Get it from https://brew.sh"
}
fail() { echo "$*" >&2; exit 1; }

# The same programs as the game looks for (see SheetMusic.cpp and PhotoScan.cpp)
musescore_at() {
  path=$(command -v "$1" 2>/dev/null) || return 1
  version=$(with_timeout 20 "$path" --version 2>/dev/null | sed -n 's/.*MuseScore[^ ]* \([0-9][0-9.]*\).*/\1/p' | head -n 1)
  case $version in
    ''|[0-3]|[0-3].*) return 1 ;;
    *) echo "$path $version" ;;
  esac
}

find_musescore() {
  if [ "${LINTHESIA_MUSESCORE+set}" ]; then
    names=$LINTHESIA_MUSESCORE
  else
    names="musescore mscore musescore4 mscore4 mscore4portable org.musescore.MuseScore
           /var/lib/flatpak/exports/bin/org.musescore.MuseScore"
  fi
  for name in $names; do
    musescore_at "$name" && return 0
  done
  if darwin && [ "${LINTHESIA_MUSESCORE+set}" != set ]; then
    # Where its installer puts it, which isn't in PATH (names may have spaces)
    for apps in /Applications "$HOME/Applications"; do
      musescore_at "$apps/MuseScore 4.app/Contents/MacOS/mscore" && return 0
    done
  fi
  return 1
}

find_uv() {
  for name in uv astral-uv.uv "$HOME/.local/bin/uv"; do
    command -v "$name" 2>/dev/null && return 0
  done
  return 1
}

find_homr() {
  if [ "${LINTHESIA_HOMR+set}" ]; then
    [ -n "$LINTHESIA_HOMR" ] && command -v "$LINTHESIA_HOMR"
  else
    command -v homr 2>/dev/null || command -v "$HOME/.local/bin/homr"
  fi
}

# Where uv has it, if it does
homr_tool() {
  uv=$(find_uv) || return 1
  tool=$("$uv" tool dir 2>/dev/null)/homr
  [ -d "$tool" ] && echo "$tool"
}

# The commit uv installed it from. Nothing if it's from elsewhere.
homr_commit() {
  tool=$(homr_tool) || return 0
  for info in "$tool"/lib/python*/site-packages/homr-*.dist-info/direct_url.json; do
    if [ -f "$info" ] && grep -q "$repo" "$info"; then
      sed -n 's/.*"commit_id" *: *"\([0-9a-f]*\)".*/\1/p' "$info"
      return 0
    fi
  done
}

# The one that's found, and not another one beside it
homr_is_tool() {
  tool=$(homr_tool) && path=$(find_homr) && [ "$(readlink -f "$path")" = "$(readlink -f "$tool/bin/homr")" ]
}

need_snap() {
  command -v snap >/dev/null 2>&1 || fail "There's no snap here, so this can't install $1. $2"
}

sheet_music() {
  if [ "${LINTHESIA_MUSESCORE+set}" ] && [ -z "$LINTHESIA_MUSESCORE" ]; then
    say "MuseScore: turned off by LINTHESIA_MUSESCORE, so nothing is done."
    return 0
  fi
  if found=$(find_musescore); then
    say "MuseScore: already there ($found)"
    return 0
  fi
  [ -z "${LINTHESIA_MUSESCORE:-}" ] || fail "LINTHESIA_MUSESCORE is $LINTHESIA_MUSESCORE, which isn't MuseScore 4. Unset or correct it."

  if darwin; then
    need_brew "MuseScore 4"
    say "Installing MuseScore 4 with Homebrew"
    brew install --cask musescore
  else
    need_snap "MuseScore 4" "Get it from https://musescore.org"
    say "Installing MuseScore 4 (sudo asks for your password)"
    sudo snap install musescore
  fi
  found=$(find_musescore) || fail "MuseScore was installed, but doesn't run. Maybe log out and in again, then: make extras-status"
  say "MuseScore: installed ($found)"
}

install_uv() {
  find_uv >/dev/null && return 0
  if darwin; then
    need_brew uv
    say "Installing uv, which installs ${1:-homr}, with Homebrew"
    brew install uv
  else
    need_snap uv "Get it from https://docs.astral.sh/uv and run this again."
    say "Installing uv, which installs ${1:-homr} (sudo asks for your password)"
    sudo snap install astral-uv --classic
  fi
  find_uv >/dev/null || fail "uv was installed, but isn't found. Open a new terminal and run this again."
}

# Downloads what's missing of them
models() {
  say "Checking the models of homr"
  "$1" --init >/dev/null 2>&1 || fail "The models of homr couldn't be downloaded. Run this again to retry."
  "$1" --help >/dev/null 2>&1 || fail "homr is there, but doesn't run: $1"
}

photos() {
  if [ "${LINTHESIA_HOMR+set}" ] && [ -z "$LINTHESIA_HOMR" ]; then
    say "homr: turned off by LINTHESIA_HOMR, so nothing is done."
    return 0
  fi

  if path=$(find_homr); then
    # Another program of the user's
    if ! homr_is_tool; then
      say "homr: left alone, it wasn't installed by uv ($path)"
      return 0
    fi
    have=$(homr_commit)
    if [ "$have" = "$commit" ]; then
      models "$path"
      say "homr: already there ($path)"
      return 0
    fi
    if [ "${FORCE:-}" != 1 ]; then
      say "homr: left alone, it's another version (${have:-unknown}, tested with $commit)."
      say "      To replace it: make photos FORCE=1"
      return 0
    fi
  elif [ -n "${LINTHESIA_HOMR:-}" ]; then
    fail "LINTHESIA_HOMR is $LINTHESIA_HOMR, which isn't there. Unset or correct it."
  fi

  command -v git >/dev/null 2>&1 || fail "git is needed to get homr: sudo apt-get install git"
  install_uv
  uv=$(find_uv)
  say "Installing homr, about 700 MB with its models"
  "$uv" tool install --force --python 3.12 "$spec"
  path=$(find_homr) || fail "homr was installed, but isn't found. Maybe it's in: $("$uv" tool dir --bin)"
  models "$path"
  say "homr: installed ($path)"
}

find_audio() {
  if [ "${LINTHESIA_AUDIO+set}" ]; then
    [ -n "$LINTHESIA_AUDIO" ] && command -v "$LINTHESIA_AUDIO"
  else
    command -v linthesia-audio 2>/dev/null || command -v "$HOME/.local/bin/linthesia-audio"
  fi
}

audio_tool() {
  uv=$(find_uv) || return 1
  tool=$("$uv" tool dir 2>/dev/null)/linthesia-audio
  [ -d "$tool" ] && echo "$tool"
}

audio_is_tool() {
  tool=$(audio_tool) && path=$(find_audio) && [ "$(readlink -f "$path")" = "$(readlink -f "$tool/bin/linthesia-audio")" ]
}

# Of what's in the source, and what was installed
audio_source() { cat "$dir/audio/linthesia_audio.py" "$dir/audio/linthesia_cover.py" "$dir/audio/linthesia_follow.py" "$dir/audio/pyproject.toml" "$dir/audio/versions.txt" "$dir/audio/overrides.txt" | cksum; }
audio_have() { tool=$(audio_tool) && cat "$tool/linthesia.version" 2>/dev/null; }

audio_models() {
  say "Checking the models of linthesia-audio"
  "$1" --init >/dev/null 2>&1 || fail "A model couldn't be downloaded. Run this again to retry."
  "$1" --check >/dev/null 2>&1 || fail "linthesia-audio is there, but doesn't run: $1"
}

audio() {
  if [ "${LINTHESIA_AUDIO+set}" ] && [ -z "$LINTHESIA_AUDIO" ]; then
    say "linthesia-audio: turned off by LINTHESIA_AUDIO, so nothing is done."
    return 0
  fi

  if path=$(find_audio); then
    if ! audio_is_tool; then
      say "linthesia-audio: left alone, it wasn't installed by uv ($path)"
      return 0
    fi
    if [ "$(audio_have)" = "$(audio_source)" ]; then
      audio_models "$path"
      say "linthesia-audio: already there ($path)"
      return 0
    fi
  elif [ -n "${LINTHESIA_AUDIO:-}" ]; then
    fail "LINTHESIA_AUDIO is $LINTHESIA_AUDIO, which isn't there. Unset or correct it."
  fi

  install_uv linthesia-audio
  uv=$(find_uv)
  say "Installing linthesia-audio, about 1.2 GB with its models"
  say "The one for piano covers isn't for commercial use (see extra/audio/linthesia_cover.py)"
  # A copy, as building leaves files. In the home folder, since uv may be a snap.
  copy=$(mktemp -d "$HOME/linthesia-audio.XXXXXX")
  trap 'rm -rf "${copy:?}"' EXIT
  trap 'exit 1' INT TERM
  cp "$dir/audio/linthesia_audio.py" "$dir/audio/linthesia_cover.py" "$dir/audio/linthesia_follow.py" "$dir/audio/pyproject.toml" "$dir/audio/versions.txt" "$dir/audio/overrides.txt" "$copy/"
  if darwin; then
    # PyPI's own PyTorch for the Mac, which has no "+cpu" versions and no graphics card parts
    sed 's/+cpu$//' "$copy/versions.txt" > "$copy/versions.mac" && mv "$copy/versions.mac" "$copy/versions.txt"
    "$uv" tool install --force --reinstall-package linthesia-audio --python 3.12 \
      --constraints "$copy/versions.txt" --overrides "$copy/overrides.txt" "$copy"
  else
    # PyTorch without what's only for graphics cards, which is several GB
    "$uv" tool install --force --reinstall-package linthesia-audio --python 3.12 \
      --index https://download.pytorch.org/whl/cpu --index-strategy unsafe-best-match \
      --constraints "$copy/versions.txt" --overrides "$copy/overrides.txt" "$copy"
  fi
  path=$(find_audio) || fail "linthesia-audio was installed, but isn't found. Maybe it's in: $("$uv" tool dir --bin)"
  audio_models "$path"
  tool=$(audio_tool) && audio_source > "$tool/linthesia.version"
  say "linthesia-audio: installed ($path)"
}

# yt-dlp changes often, as the pages do, so it's always the newest
links() {
  if uv=$(find_uv) && "$uv" tool list 2>/dev/null | grep -q '^yt-dlp '; then
    say "Updating yt-dlp"
    "$uv" tool upgrade yt-dlp
  elif path=$(command -v yt-dlp 2>/dev/null || command -v "$HOME/.local/bin/yt-dlp"); then
    say "yt-dlp: left alone, it wasn't installed by uv ($path)"
  else
    install_uv yt-dlp
    say "Installing yt-dlp"
    "$(find_uv)" tool install yt-dlp
  fi

  if command -v ffmpeg >/dev/null 2>&1; then
    say "ffmpeg: already there"
  elif darwin && command -v brew >/dev/null 2>&1; then
    say "Installing ffmpeg, which yt-dlp needs, with Homebrew"
    brew install ffmpeg
  elif command -v apt-get >/dev/null 2>&1; then
    say "Installing ffmpeg, which yt-dlp needs (sudo asks for your password)"
    sudo apt-get install -y ffmpeg
  else
    say "ffmpeg: install it with the programs of your system."
  fi
}

# Where a Mac's own sound can be recorded from: a driver that shows up as an input
have_loopback() {
  ls -d /Library/Audio/Plug-Ins/HAL/BlackHole*.driver /Library/Audio/Plug-Ins/HAL/Loopback*.driver \
        /Library/Audio/Plug-Ins/HAL/Soundflower*.driver >/dev/null 2>&1
}

# macOS only: what Record audio needs to record what the computer plays
loopback() {
  darwin || fail "A loopback device is only needed on a Mac. Linux records what it plays by itself."
  command -v brew >/dev/null 2>&1 || fail "Homebrew is missing. Get it from https://brew.sh"
  if ! command -v ffmpeg >/dev/null 2>&1; then
    say "Installing ffmpeg, which records from it, with Homebrew"
    brew install ffmpeg
  fi
  if have_loopback; then
    say "A loopback device is already there"
  else
    say "Installing BlackHole, with Homebrew (the installer asks for your password)"
    brew install --cask blackhole-2ch
  fi
  cat <<'TEXT'

BlackHole is installed. To record what the computer plays:
  1. Open Audio MIDI Setup, press + at the bottom left, and choose Create Multi-Output Device.
  2. Tick your speakers (first) and BlackHole 2ch.
  3. Choose that Multi-Output Device as the sound output (System Settings, Sound, Output).
  4. In Linthesia: My Music, Record audio, What this plays.
Its volume can't be changed with the keys while it's the output: use the volume of Linthesia.
If BlackHole isn't listed yet, restart the Mac (or: sudo killall coreaudiod).
TEXT
}

picker() {
  # macOS has its own
  if darwin; then say "File chooser: macOS has one"; return 0; fi
  if command -v zenity >/dev/null 2>&1 || command -v kdialog >/dev/null 2>&1; then
    say "File chooser: already there"
  elif command -v apt-get >/dev/null 2>&1; then
    say "Installing zenity, to choose files with (sudo asks for your password)"
    sudo apt-get install -y zenity
  else
    say "File chooser: install zenity or kdialog with the programs of your system."
  fi
}

status() {
  if found=$(find_musescore); then say "MuseScore:    $found"; else say "MuseScore:    4 isn't there (make sheet-music)"; fi
  if path=$(find_homr); then
    if ! homr_is_tool; then say "homr:         $path, not installed by uv"
    elif [ "$(homr_commit)" = "$commit" ]; then say "homr:         $path, the version that was tested"
    else say "homr:         $path, another version than was tested (make photos FORCE=1)"
    fi
  else
    say "homr:         isn't there (make photos)"
  fi
  if path=$(find_audio); then
    if ! audio_is_tool; then say "Audio:        $path, not installed by uv"
    elif [ "$(audio_have)" = "$(audio_source)" ]; then say "Audio:        $path, the version of this source"
    else say "Audio:        $path, another version than this source (make audio)"
    fi
  else
    say "Audio:        linthesia-audio isn't there (make audio)"
  fi
  if path=$(command -v yt-dlp 2>/dev/null || command -v "$HOME/.local/bin/yt-dlp"); then say "Links:        $path"
  else say "Links:        yt-dlp isn't there (make links)"; fi
  if ! command -v ffmpeg >/dev/null 2>&1; then say "              ffmpeg isn't there, which links need (make links)"; fi
  if uv=$(find_uv); then say "uv:           $uv"; else say "uv:           isn't there (make photos, or audio)"; fi
  if darwin; then
    if have_loopback; then say "Loopback:     there, for recording what the Mac plays"
    else say "Loopback:     none, to record what the Mac plays (make loopback)"; fi
    say "File chooser: macOS has one"
  elif chooser=$(command -v zenity || command -v kdialog); then say "File chooser: $chooser"
  else say "File chooser: isn't there (make extras)"; fi
}

# Whether they still do what the game needs. Nothing is installed or changed.
check() {
  found=$(find_musescore) || fail "There's no MuseScore 4 to check (make sheet-music)"
  command -v python3 >/dev/null 2>&1 || fail "python3 is needed for this: sudo apt-get install python3 (or brew install python)"
  homr=$(find_homr) || homr=
  code=0
  python3 "$dir/check/check.py" "${found% *}" ${homr:+"$homr"} || code=$?
  [ -n "$homr" ] || say "homr wasn't checked, it isn't there (make photos)"
  if audio=$(find_audio); then
    if "$audio" --check >/dev/null 2>&1; then say "linthesia-audio loads its models"
    else say "FAIL: linthesia-audio doesn't load its models (make audio)"; code=1; fi
  else
    say "linthesia-audio wasn't checked, it isn't there (make audio)"
  fi
  return $code
}

uninstall_photos() {
  tool=$(homr_tool) || { say "homr: uv has none, so nothing is done."; return 0; }
  [ -n "$(homr_commit)" ] || fail "The homr of uv isn't from $repo, so it's left alone: $tool"
  "$(find_uv)" tool uninstall homr
  say "homr and its models are gone. MuseScore, uv and your songs stay."
}

uninstall_audio() {
  tool=$(audio_tool) || { say "linthesia-audio: uv has none, so nothing is done."; return 0; }
  "$(find_uv)" tool uninstall linthesia-audio
  say "linthesia-audio and its models are gone. uv and your songs stay."
}

case ${1:-} in
  sheet-music) sheet_music ;;
  photos) sheet_music; photos ;;
  audio) audio ;;
  links) links ;;
  loopback) loopback ;;
  all) sheet_music; photos; audio; picker ;;
  status) status ;;
  check) check ;;
  uninstall-photos) uninstall_photos ;;
  uninstall-audio) uninstall_audio ;;
  *) fail "Use make sheet-music, photos, audio, links, extras, extras-status, extras-check, photos-uninstall or audio-uninstall" ;;
esac
