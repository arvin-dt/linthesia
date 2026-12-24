#!/bin/sh
# libdatachannel (MPL 2.0), for invites: playing together over the internet
# without a server or a VPN. Fetched at a fixed commit and built here, as
# static libraries in build-datachannel/prefix, where meson looks. Without
# them the game builds too, only without invites. Needs git, cmake, ninja
# and OpenSSL's headers (libssl-dev, or Homebrew's openssl@3).
#   datachannel.sh [WORK [CMAKE_OPTIONS...]]   for Android (extra/android.sh):
#                                              into WORK/prefix
set -eu

commit=a782fe7d2863baa2c1221801e61476c6c2e4f6cf
root=$(cd "$(dirname "$0")/.." && pwd)
work=${1:-$root/build-datachannel}
[ $# -eq 0 ] || shift
src=$work/src
prefix=$work/prefix
cmake=${CMAKE_PROGRAM:-cmake}
ninja=${NINJA_PROGRAM:-ninja}

for tool in git "$cmake" "$ninja"; do
  command -v "$tool" >/dev/null || { echo "$tool is missing."; exit 1; }
done

mkdir -p "$src"
cd "$src"
[ -d .git ] || git init -q
git cat-file -e "$commit^{commit}" 2>/dev/null ||
  git fetch -q --depth 1 https://github.com/paullouisageneau/libdatachannel.git $commit
git checkout -qf $commit
git submodule update -q --init --recursive --depth 1

# How long it waits for the other side before giving up: 39.5 s, but the
# codes of an invite go by hand, through a chat
agent=deps/libjuice/src/agent.h
git -C deps/libjuice checkout -q src/agent.h
sed -i.bak 's/^#define ICE_PAC_TIMEOUT .*/#define ICE_PAC_TIMEOUT 600000 \/\/ msecs/' $agent
rm -f $agent.bak
grep -q '^#define ICE_PAC_TIMEOUT 600000' $agent || { echo "The timeout isn't where it was."; exit 1; }

"$cmake" -S . -B "$work/build" -G Ninja -DCMAKE_MAKE_PROGRAM="$(command -v "$ninja")" -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DNO_WEBSOCKET=ON -DNO_MEDIA=ON -DNO_EXAMPLES=ON -DNO_TESTS=ON "$@" >/dev/null
"$ninja" -C "$work/build" datachannel-static juice-static usrsctp

mkdir -p "$prefix/lib" "$prefix/include"
cp -r include/rtc "$prefix/include/"
for lib in libdatachannel-static.a libjuice-static.a libusrsctp.a; do
  found=$(find "$work/build" -name "$lib" | head -n 1)
  [ -n "$found" ] || { echo "$lib wasn't built."; exit 1; }
  cp "$found" "$prefix/lib/"
done
echo "libdatachannel is in $prefix"
