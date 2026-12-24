#!/bin/sh
# The optional programs, with stand-ins for all that would install something.
#   extras.sh SCRIPT
set -eu

script=$1
commit=$(cat "$(dirname "$script")/homr.version")
dir=$(mktemp -d "${TMPDIR:-/tmp}/linthesia-extras.XXXXXX")
trap 'rm -rf "${dir:?}"' EXIT
trap 'exit 1' INT TERM
bin=${dir:?}/bin
log=${dir:?}/log
fails=0
unset LINTHESIA_HOMR LINTHESIA_AUDIO LINTHESIA_MUSESCORE FORCE

program() { rm -f "${bin:?}/$1"; printf '#!/bin/sh\n%s\n' "$2" > "${bin:?}/$1"; chmod +x "${bin:?}/$1"; }

# Only these are found, and nothing of the system that could install.
# Without the programs that are named.
fresh() {
  rm -rf "${dir:?}/bin" "${dir:?}/home" "${dir:?}/tools"
  mkdir -p "${bin:?}" "${dir:?}/home/.local/bin" "${dir:?}/tools"
  for p in sh cat sed head grep timeout readlink dirname mkdir mktemp cksum chmod rm cp ln printf; do
    # macOS has no timeout
    command -v $p >/dev/null 2>&1 || continue
    ln -s "$(command -v $p)" "${bin:?}/$p"
  done
  : > "$log"
  program id 'echo 1000'
  program sudo "echo \"sudo \$*\" >> '$log'; exec \"\$@\""
  program apt-get "echo \"apt-get \$*\" >> '$log'"
  case " $* " in *" git "*) ;; *) program git 'exit 0' ;; esac
  case " $* " in *" snap "*) ;; *)
    program snap "case \$2 in musescore) printf '#!/bin/sh\necho MuseScore4 4.7.5\n' > '$bin/musescore'; chmod +x '$bin/musescore';;
                  astral-uv) ln -s '$dir/uv' '$bin/uv';; esac" ;;
  esac
  cat > "${dir:?}/uv" <<U
#!/bin/sh
echo "uv \$*" >> '$log'
case "\$*" in *linthesia-audio*)
  case "\$2" in
    install) for last; do :; done
      [ -s "\$last/linthesia_audio.py" ] && [ -s "\$last/versions.txt" ] && [ -s "\$last/linthesia_cover.py" ] || exit 1
      mkdir -p '$dir/tools/linthesia-audio/bin'
      printf '#!/bin/sh\necho "audio \$*" >> "$log"\n[ ! -e "$dir/broken" ]\n' > '$dir/tools/linthesia-audio/bin/linthesia-audio'
      chmod +x '$dir/tools/linthesia-audio/bin/linthesia-audio'
      ln -sf '$dir/tools/linthesia-audio/bin/linthesia-audio' '$dir/home/.local/bin/linthesia-audio' ;;
    uninstall) rm -rf '$dir/tools/linthesia-audio' '$dir/home/.local/bin/linthesia-audio' ;;
  esac
  exit ;;
esac
case "\$1 \$2" in
  "tool dir") echo '$dir/tools' ;;
  "tool install") mkdir -p '$dir/tools/homr/bin' '$dir/tools/homr/lib/python3.12/site-packages/homr-1.dist-info'
    printf '{"url":"https://github.com/liebharc/homr","vcs_info":{"commit_id":"%s"}}' '$commit' > '$dir/tools/homr/lib/python3.12/site-packages/homr-1.dist-info/direct_url.json'
    printf '#!/bin/sh\necho "homr \$*" >> "$log"\n[ ! -e "$dir/broken" ]\n' > '$dir/tools/homr/bin/homr'
    chmod +x '$dir/tools/homr/bin/homr'
    ln -sf '$dir/tools/homr/bin/homr' '$dir/home/.local/bin/homr' ;;
  "tool uninstall") mv '$dir/tools/homr' '$dir/uninstalled'; mv '$dir/home/.local/bin/homr' '$dir/uninstalled-link' ;;
esac
U
  ln -sf "$(command -v mv)" "${bin:?}/mv"
  chmod +x "${dir:?}/uv"
}

# Its output, and how it ended
run() {
  code=0
  out=$(HOME=$dir/home PATH=$bin sh "$script" "$@" 2>&1) || code=$?
}

check() {
  if ! eval "$1"; then
    fails=$((fails + 1))
    echo "FAIL: $1"
    echo "$out" | sed 's/^/    /'
  fi
}
has() { case $out in *"$1"*) ;; *) return 1 ;; esac; }
did() { grep -qF -- "$1" "$log"; }

# Nothing there
fresh
run status
check '[ $code = 0 ] && has "make sheet-music" && has "make photos" && ! did sudo'
run photos
check '[ $code = 0 ] && did "sudo snap install musescore" && did "sudo snap install astral-uv --classic"'
check 'did "homr[cpu] @ git+https://github.com/liebharc/homr@$commit" && did "homr --init" && did "homr --help"'
check 'has "homr: installed" && has "MuseScore: installed"'

# Again, there's nothing to do
: > "$log"
run photos
check '[ $code = 0 ] && has "homr: already there" && has "MuseScore: already there" && ! did sudo && ! did "tool install"'
run status
check 'has "the version that was tested"'

# A file chooser only with extras
run all
check '[ $code = 0 ] && did "apt-get install -y zenity"'
: > "$log"
program zenity 'exit 0'
run all
check '! did apt-get'

# Another version is left alone, unless told otherwise
f="$dir"/tools/homr/lib/python3.12/site-packages/homr-1.dist-info/direct_url.json
sed "s/$commit/0123456789012345678901234567890123456789/" "$f" > "$f.new" && mv "$f.new" "$f"
: > "$log"
run photos
check '[ $code = 0 ] && has "left alone" && has "FORCE=1" && ! did "tool install"'
run status
check 'has "another version"'
export FORCE=1
run photos
unset FORCE
check '[ $code = 0 ] && did "tool install"'

# Only homr is removed
run uninstall-photos
check '[ $code = 0 ] && did "uv tool uninstall homr" && [ ! -e "$dir/tools/homr" ] && [ -e "$bin/musescore" ]'
: > "$log"
run uninstall-photos
check '[ $code = 0 ] && has "nothing is done" && ! did uninstall'

# One from elsewhere is never touched
program homr 'exit 0'
export FORCE=1
run photos
unset FORCE
check '[ $code = 0 ] && has "installed by uv" && ! did "tool install"'

# Nor one of uv that's something else
fresh
ln -s "${dir:?}/uv" "${bin:?}/uv"
mkdir -p "${dir:?}/tools/homr"
run uninstall-photos
check '[ $code = 1 ] && has "left alone" && [ -d "$dir/tools/homr" ]'

# Also if uv has the tested one beside it, but it isn't the one that's found
fresh
ln -s "${dir:?}/uv" "${bin:?}/uv"
run photos
program homr 'exit 0'
: > "$log"
run photos
check 'has "installed by uv" && ! did "tool install"'

# Links: yt-dlp with uv, and ffmpeg with the system
fresh
run links
check '[ $code = 0 ] && did "uv tool install yt-dlp" && did "apt-get install -y ffmpeg"'
fresh
program ffmpeg 'exit 0'
program yt-dlp 'exit 0'
run links
check '[ $code = 0 ] && has "yt-dlp: left alone" && ! did apt-get && ! did "tool install"'
run status
check 'has "Links:" && ! has "ffmpeg isn'"'"'t there"'

# Too old
fresh
program mscore 'echo MuseScore3 3.2.3'
run sheet-music
check 'did "sudo snap install musescore" && has "MuseScore: installed"'

# Turned off, or somewhere else
fresh
export LINTHESIA_MUSESCORE= LINTHESIA_HOMR= LINTHESIA_AUDIO=
run all
check '[ $code = 0 ] && has "turned off by LINTHESIA_HOMR" && has "turned off by LINTHESIA_AUDIO" && ! did "snap install"'
unset LINTHESIA_AUDIO
: > "$log"
export LINTHESIA_MUSESCORE=/not/there LINTHESIA_HOMR=/not/there
run sheet-music
check '[ $code = 1 ] && has "LINTHESIA_MUSESCORE" && ! did sudo'
unset LINTHESIA_MUSESCORE
run photos
check '[ $code = 1 ] && has "LINTHESIA_HOMR is" && ! did "tool install"'
unset LINTHESIA_HOMR

# What fails isn't called installed
fresh
: > "${dir:?}/broken"
run photos
check '[ $code = 1 ] && has "models of homr" && ! has "homr: installed"'
mv "${dir:?}/broken" "${dir:?}/mended"
run photos
check '[ $code = 0 ] && has "homr: already there"'
fresh
program snap 'exit 1'
run photos
check '[ $code != 0 ] && ! has "installed (" && ! did "tool install"'
fresh snap
run photos
check '[ $code = 1 ] && has "musescore.org" && ! did sudo'
fresh git
run photos
check '[ $code = 1 ] && has "git is needed" && ! did "astral-uv"'

# Checking: what is found, and its result. Never installs.
fresh
run check
check '[ $code = 1 ] && has "no MuseScore 4" && ! did sudo'
program musescore 'echo MuseScore4 4.7.5'
run check
check '[ $code = 1 ] && has "python3 is needed"'
ln -s "$(command -v python3)" "${bin:?}/python3"
ln -s "$(command -v nice)" "${bin:?}/nice"
page=$(dirname "$script")/check/page.musicxml

# One that does nothing
run check
check '[ $code = 1 ] && has "FAIL" && has "homr wasn" && ! did sudo && ! did "tool install"'

# homr that reads it, or reads something wrong. What MuseScore does is seen apart from it.
program cp "exec $(command -v cp) \"\$@\""
program homr "cp '$page' \"\${1%.*}.musicxml\""
run check
check '[ $code = 1 ] && has "ok    reads a page" && has "ok    with all of its notes"'
program homr "sed 's/<step>E/<step>F/' '$page' > \"\${1%.*}.musicxml\""
run check
check '[ $code = 1 ] && has "FAIL  with all of its notes" && has "missing"'
program homr 'exit 1'
run check
check '[ $code = 1 ] && has "FAIL  reads a page"'
check '[ -z "$(ls -d "$dir"/home/linthesia-check.* 2>/dev/null)" ]'

# Recordings. Neither MuseScore nor git is needed.
fresh git
run status
check 'has "make audio"'
run audio
check '[ $code = 0 ] && has "linthesia-audio: installed" && did "astral-uv" && ! did "snap install musescore"'
check 'did "--constraints" && did "audio --init" && did "audio --check"'
check '[ -z "$(ls -d "$dir"/home/linthesia-audio.* 2>/dev/null)" ]'
: > "$log"
run audio
check '[ $code = 0 ] && has "already there" && ! did "tool install" && ! did sudo'
run status
check 'has "the version of this source"'

# Another version is replaced, as it's the game's own
echo old > "$dir/tools/linthesia-audio/linthesia.version"
run status
check 'has "another version than this source"'
run audio
check '[ $code = 0 ] && did "tool install" && has "linthesia-audio: installed"'

# What fails isn't called installed
: > "${dir:?}/broken"
run audio
check '[ $code = 1 ] && has "couldn" && ! has "already there"'
rm "${dir:?}/broken"
run uninstall-audio
check '[ $code = 0 ] && did "tool uninstall linthesia-audio" && [ ! -e "$dir/tools/linthesia-audio" ]'
run uninstall-audio
check '[ $code = 0 ] && has "nothing is done"'

# One from elsewhere is never touched
program linthesia-audio 'exit 0'
: > "$log"
run audio
check '[ $code = 0 ] && has "left alone" && ! did "tool install"'
export LINTHESIA_AUDIO=/not/there
run audio
check '[ $code = 1 ] && has "LINTHESIA_AUDIO is"'
unset LINTHESIA_AUDIO

# Not as root
fresh
program id 'echo 0'
run photos
check '[ $code = 1 ] && has "without sudo" && [ ! -s "$log" ]'
run nonsense
check '[ $code = 1 ]'

[ $fails = 0 ] && echo "All passed"
exit $fails
