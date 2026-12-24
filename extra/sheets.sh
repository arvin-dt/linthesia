#!/bin/sh
# The sheet music that comes with the game, for its own songs. MuseScore
# makes it once, on a computer that has it; packages fetch the result.
#
#   sh extra/sheets.sh make [BUILD_DIR] [REMOTE]   all songs into sheets/, an archive of it
#                                                  into BUILD_DIR/packages, and
#                                                  extra/sheets.version naming it
#   sh extra/sheets.sh publish [BUILD_DIR]         the archive, on GitHub (gh), in the
#                                                  release "sheets" of the repository
#                                                  extra/sheets.version names
#   sh extra/sheets.sh fetch [BUILD_DIR]           sheets/, as extra/sheets.version says,
#                                                  unless it's there already
#   sh extra/sheets.sh status
#
# sheets/ is what meson installs with the game. SHEETS=none leaves it out of
# packages, which otherwise fail if it can't be fetched.
set -eu

cd "$(dirname "$0")/.."
VERSION_FILE=extra/sheets.version
OUT=sheets
TAG=sheets

field() { sed -n "s/^$1 //p" "$VERSION_FILE" 2>/dev/null | head -n 1; }

sha256() {
  if command -v sha256sum >/dev/null; then sha256sum "$1" | cut -d' ' -f1
  else shasum -a 256 "$1" | cut -d' ' -f1; fi
}

# What sheets/ was made or fetched from
have() { cat "$OUT/.sha256" 2>/dev/null || true; }

musescore_version() {
  for p in ${LINTHESIA_MUSESCORE:-} musescore mscore musescore4 mscore4 mscore4portable \
           "/Applications/MuseScore 4.app/Contents/MacOS/mscore" "$HOME/Applications/MuseScore 4.app/Contents/MacOS/mscore"; do
    if command -v "$p" >/dev/null 2>&1; then
      # "MuseScore4 4.6.5": the number after the name
      "$p" --version 2>/dev/null | sed -n 's/^MuseScore[^ ]* \([0-9][0-9.]*\).*/\1/p' | head -n 1
      return
    fi
  done
}

# owner/name of a remote's repository on GitHub
repository() {
  git remote get-url "$1" 2>/dev/null | sed -E 's#^(git@github.com:|https://github.com/)##; s#\.git$##'
}

cmd=${1:-status}
build=${2:-build}
packages=$build/packages

case $cmd in
make)
  remote=${3:-fork}
  repo=$(repository "$remote")
  [ -n "$repo" ] || { echo "No GitHub repository for the remote $remote (CI_REMOTE=...)"; exit 1; }
  ninja -C "$build" tests/linthesia-sheets
  # A profile of its own: the tracks each song starts with, not the ones
  # chosen here
  profile=$(mktemp -d)
  trap 'rm -rf "$profile"' EXIT
  XDG_CONFIG_HOME=$profile "$build/tests/linthesia-sheets" music "$OUT" ${JOBS:-}
  rm -f "$OUT/.sha256"

  # The same files make the same archive
  mkdir -p "$packages"
  tmp=$packages/sheets.tar.gz
  if tar --version 2>/dev/null | grep -q GNU; then
    tar --sort=name --mtime=@0 --owner=0 --group=0 --numeric-owner -cf - "$OUT" | gzip -n -9 > "$tmp"
  else
    # bsdtar (macOS): no --sort or --mtime, so the order and the times are set here
    find "$OUT" -exec env TZ=UTC touch -h -t 197001010000 {} +
    find "$OUT" | LC_ALL=C sort | COPYFILE_DISABLE=1 tar --uid 0 --gid 0 --numeric-owner --no-recursion -cf - -T - | gzip -n -9 > "$tmp"
  fi
  sum=$(sha256 "$tmp")
  name=sheets-$(echo "$sum" | cut -c1-12).tar.gz
  mv "$tmp" "$packages/$name"
  echo "$sum" > "$OUT/.sha256"

  {
    echo "# The sheet music of the songs, made by make sheets, published by make sheets-publish"
    echo "url https://github.com/$repo/releases/download/$TAG/$name"
    echo "sha256 $sum"
    echo "musescore $(musescore_version)"
    echo "songs $(find "$OUT" -mindepth 1 -maxdepth 1 -type d | wc -l | tr -d ' ')"
  } > "$VERSION_FILE"
  echo "Made $packages/$name ($(du -h "$packages/$name" | cut -f1)). Next: make sheets-publish, then commit $VERSION_FILE."
  ;;

publish)
  [ -f "$VERSION_FILE" ] || { echo "Nothing to publish: make sheets first."; exit 1; }
  url=$(field url) sum=$(field sha256)
  name=${url##*/}
  repo=$(echo "$url" | sed -E 's#^https://github.com/([^/]+/[^/]+)/.*#\1#')
  file=$packages/$name
  [ -f "$file" ] && [ "$(sha256 "$file")" = "$sum" ] || { echo "$file isn't the one $VERSION_FILE names: make sheets again."; exit 1; }
  command -v gh >/dev/null || { echo "gh, GitHub's command, is needed: https://cli.github.com"; exit 1; }
  gh release view "$TAG" -R "$repo" >/dev/null 2>&1 ||
    gh release create "$TAG" -R "$repo" --title "Sheet music of the songs" --latest=false \
      --notes "Made by make sheets, for the packages. Not a release of the game."
  gh release upload "$TAG" "$file" -R "$repo" --clobber
  echo "Published $url. Commit $VERSION_FILE for packages to use it."
  ;;

fetch)
  if [ "${SHEETS:-}" = none ]; then echo "Without sheet music (SHEETS=none)"; exit 0; fi
  if [ ! -f "$VERSION_FILE" ]; then
    echo "No sheet music is published yet ($VERSION_FILE): the game comes without it."
    exit 0
  fi
  url=$(field url) sum=$(field sha256)
  [ "$(have)" = "$sum" ] && exit 0
  name=${url##*/}
  file=$packages/$name
  mkdir -p "$packages"
  # One that was made here, or fetched before, isn't fetched again
  if [ ! -f "$file" ] || [ "$(sha256 "$file")" != "$sum" ]; then
    echo "Fetching $url"
    curl -fL --retry 3 -o "$file.part" "$url" || { rm -f "$file.part"; echo "Couldn't fetch the sheet music (SHEETS=none to go without)"; exit 1; }
    mv "$file.part" "$file"
  fi
  [ "$(sha256 "$file")" = "$sum" ] || { echo "$file isn't what $VERSION_FILE says (sha256)"; exit 1; }
  rm -rf "$OUT.part" "$OUT"
  mkdir "$OUT.part"
  tar -xzf "$file" -C "$OUT.part"
  mv "$OUT.part/$OUT" "$OUT"
  rmdir "$OUT.part"
  echo "$sum" > "$OUT/.sha256"
  echo "Sheet music: $(find "$OUT" -mindepth 1 -maxdepth 1 -type d | wc -l | tr -d ' ') songs"
  ;;

status)
  if [ -f "$VERSION_FILE" ]; then
    echo "Named in $VERSION_FILE: $(field url) (MuseScore $(field musescore), $(field songs) songs)"
    if curl -fsIL -o /dev/null "$(field url)" 2>/dev/null; then echo "  It's published."
    else echo "  Not published, or not reachable: make sheets-publish"; fi
  else
    echo "Named in $VERSION_FILE: none yet (make sheets)"
  fi
  if [ -d "$OUT" ]; then
    state=other
    [ "$(have)" = "$(field sha256)" ] && state="the one it names"
    echo "Here: $OUT/, $(find "$OUT" -mindepth 1 -maxdepth 1 -type d | wc -l | tr -d ' ') songs, $state"
  else
    echo "Here: none (make sheets-fetch, or make sheets with MuseScore)"
  fi
  ;;

*)
  echo "Which: make, publish, fetch or status?"
  exit 1
  ;;
esac
