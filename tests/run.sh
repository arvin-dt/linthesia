#!/bin/sh
# Runs a test away from the user's settings, music and progress.
#   run.sh SCHEMA ALSA PROGRAM [ARGS...]
# ALSA is "alsa" to use the real sequencer, or "none" to have no MIDI at all.
set -eu

schema=$1 alsa=$2
shift 2

dir=$(mktemp -d "${TMPDIR:-/tmp}/linthesia-test.XXXXXX")
trap 'rm -rf "$dir"' EXIT
trap 'exit 1' INT TERM

mkdir -p "$dir/schema" "$dir/home" "$dir/config" "$dir/data" "$dir/cache" "$dir/files"
cp "$schema" "$dir/schema/"
glib-compile-schemas "$dir/schema"

export LINTHESIA_TEST_DIR="$dir/files"
export HOME="$dir/home" XDG_CONFIG_HOME="$dir/config" XDG_DATA_HOME="$dir/data" XDG_CACHE_HOME="$dir/cache"
export GSETTINGS_BACKEND=memory GSETTINGS_SCHEMA_DIR="$dir/schema"
export SDL_VIDEODRIVER=offscreen
# A test that needs one brings its own
export LINTHESIA_MUSESCORE= LINTHESIA_HOMR= LINTHESIA_AUDIO= LINTHESIA_PICKER= LINTHESIA_SOURCE=
[ "$alsa" = alsa ] || export ALSA_CONFIG_PATH=/dev/null LINTHESIA_NO_MIDI=1

status=0
"$@" || status=$?
exit $status
