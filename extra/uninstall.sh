#!/bin/sh
# Removes what make install put in, from the list meson kept of it.
#   uninstall.sh PREFIX LIST
# Or, after an install, what the one before put in that this one doesn't
# have (songs moved or renamed since):
#   uninstall.sh --stale PREFIX OLD-LIST NEW-LIST
# Only files inside PREFIX, and then the folders of Linthesia's own that are
# left empty. What's in your home folder (settings, progress, your songs) stays,
# and so does anything else that was never on a list.
set -eu

stale=
if [ "${1:-}" = --stale ]; then
  stale=1
  shift
fi
prefix=${1%/} list=$2
[ -n "$prefix" ] || { echo "No prefix given." >&2; exit 1; }
[ -f "$list" ] || { echo "There's no list of what was installed ($list), so nothing is removed. Was it installed with PREFIX=$prefix?" >&2; exit 1; }

# sudo only if the prefix isn't ours to write to
sudo=
[ -w "$prefix" ] || sudo=sudo

# The list may be among what's removed
copy=$(mktemp)
trap 'rm -f "$copy"' EXIT
grep -v '^#' "$list" | grep -v '^$' > "$copy" || true

if [ -n "$stale" ]; then
  # Only what isn't in the new list
  new=$3
  kept=$(mktemp)
  grep -v '^#' "$new" | grep -v '^$' > "$kept" || true
  grep -vxF -f "$kept" "$copy" > "$copy.old" || true
  mv "$copy.old" "$copy"
  rm -f "$kept"
  [ -s "$copy" ] || exit 0
fi

removed=0 outside=0
while IFS= read -r path; do
  case $path in
    "$prefix"/*) ;;
    *) echo "Left alone, as it's outside $prefix: $path"; outside=$((outside + 1)); continue ;;
  esac
  # Folders too, which newer meson lists: removed below, if they're left empty
  if [ -d "$path" ] && [ ! -L "$path" ]; then
    continue
  fi
  if [ -e "$path" ] || [ -L "$path" ]; then
    $sudo rm -f -- "$path"
    removed=$((removed + 1))
  fi
done < "$copy"

# Folders with linthesia in their path, deepest first, if they're empty now
while IFS= read -r path; do
  dir=$path
  [ -d "$path" ] && [ ! -L "$path" ] || dir=$(dirname "$path")
  while :; do
    case $dir in
      "$prefix"/*linthesia*) echo "$dir"; dir=$(dirname "$dir") ;;
      *) break ;;
    esac
  done
done < "$copy" | sort -ru | while IFS= read -r dir; do
  $sudo rmdir -- "$dir" 2>/dev/null || true
done

# So the menus and settings no longer know of it
schemas=$prefix/share/glib-2.0/schemas
if [ -d "$schemas" ] && command -v glib-compile-schemas >/dev/null 2>&1; then
  $sudo glib-compile-schemas "$schemas" >/dev/null 2>&1 || true
fi
icons=$prefix/share/icons/hicolor
if [ -f "$icons/index.theme" ] && command -v gtk-update-icon-cache >/dev/null 2>&1; then
  $sudo gtk-update-icon-cache -q -t -f "$icons" 2>/dev/null || true
fi
if [ -d "$prefix/share/applications" ] && command -v update-desktop-database >/dev/null 2>&1; then
  $sudo update-desktop-database -q "$prefix/share/applications" 2>/dev/null || true
fi

if [ -n "$stale" ]; then
  [ "$removed" = 0 ] || echo "Removed $removed files that the last install put in $prefix, which this one doesn't have (moved or renamed since)."
else
  echo "Removed $removed files from $prefix.$([ "$outside" = 0 ] || echo " $outside outside it were left alone.") Your settings, progress and songs stay."
fi
