#!/bin/sh
# Downloads the Salamander Grand Piano, or removes it.
#   salamander.sh install | uninstall FILE.sf2
# By Alexander Holm, as SF2 by FreePats. CC BY 3.0, so its readme stays beside it.
set -eu

action=$1 file=$2
readme=${file%.sf2}.txt
name=SalamanderGrandPiano-SF2-V3+20200602
url=https://freepats.zenvoid.org/Piano/SalamanderGrandPiano/$name.tar.xz
# Of what was tested. FreePats doesn't publish any.
sum=15edb061d7ba60d58332f72dba8f8ce40988048cc703f935e6320f37d650e213
size=1266462334

if [ "$action" = uninstall ]; then
  rm -f "$file" "$readme"
  echo "Removed $file"
  exit 0
fi
[ "$action" = install ] || { echo "Use install or uninstall" >&2; exit 1; }

if [ -f "$file" ] && [ "$(stat -c %s "$file")" = $size ]; then
  echo "Salamander: already there ($file)"
  exit 0
fi

folder=$(dirname "$file")
mkdir -p "$folder"
free=$(df -Pk "$folder" | awk 'NR == 2 { print $4 }')
[ "$free" -gt 1800000 ] || { echo "It needs 1.8 GB of space in $folder" >&2; exit 1; }

# On the same disk, so that it's only moved there whole
work=$(mktemp -d "$folder/.salamander.XXXXXX")
trap 'rm -rf "${work:?}"' EXIT
trap 'exit 1' INT TERM

# SALAMANDER_ARCHIVE can name one that was downloaded before
if [ -n "${SALAMANDER_ARCHIVE:-}" ]; then
  cp "$SALAMANDER_ARCHIVE" "$work/archive"
else
  echo "Downloading 296 MB from freepats.zenvoid.org"
  curl -fL --progress-bar -o "$work/archive" "$url"
fi
echo "$sum  $work/archive" | sha256sum -c --quiet - || { echo "It isn't the file that was tested, so it isn't used." >&2; exit 1; }
tar -xJf "$work/archive" -C "$work" --no-same-owner "$name/SalamanderGrandPiano-V3+20200602.sf2" "$name/readme.txt"
mv "$work/$name/readme.txt" "$readme"
mv "$work/$name/SalamanderGrandPiano-V3+20200602.sf2" "$file"
echo "Salamander: installed ($file)"
echo "To play with it, which takes 1.4 GB of memory: make service PIANO=salamander"
