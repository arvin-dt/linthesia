#!/bin/sh
# Linthesia for Android, with what extra/android.versions says.
#   android.sh prereqs    the JDK, Gradle, the SDK's tools, platform and NDK
#   android.sh build OUT  the libraries, the game, and the APK into folder OUT
#   android.sh install    the APK onto the phone adb sees (ANDROID_DEVICE,
#                         ANDROID_SERIAL: which one, see pick_device)
#   android.sh status     what's there
#   android.sh uninstall  remove what prereqs put in
# ANDROID_HOME is the SDK (Android Studio's ~/Android/Sdk if it isn't set).
# The JDK and Gradle go in ANDROID_HOME/linthesia, only for this. The
# libraries are built in build-android/, which make clean leaves alone.
# ANDROID_JDK is the home of a JDK 17 to use instead of downloading one, such as
# $(brew --prefix openjdk@17)/libexec/openjdk.jdk/Contents/Home on macOS.
set -eu

src=$(cd "$(dirname "$0")/.." && pwd)
. "$src/extra/android.versions"

ANDROID_HOME=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$HOME/Android/Sdk}}
export ANDROID_HOME
tools=$ANDROID_HOME/linthesia
work=$src/build-android
prefix=$work/prefix
version=$(sed -n "s/^ *version *: *'\([^']*\)'.*/\1/p" "$src/meson.build" | head -n 1)

case $(uname -s) in
  Linux)  os=linux; jdk_os=linux; ndk_host=linux-x86_64 ;;
  Darwin) os=mac; jdk_os=mac; ndk_host=darwin-x86_64 ;;
  *) echo "Android builds are made on Linux or macOS"; exit 1 ;;
esac
case $(uname -m) in
  x86_64|amd64) jdk_arch=x64 ;;
  aarch64|arm64) jdk_arch=aarch64 ;;
  *) echo "No JDK for $(uname -m)"; exit 1 ;;
esac

jdk_home=$tools/jdk-$JDK
[ "$os" = mac ] && jdk_home=$jdk_home/Contents/Home
if [ -n "${ANDROID_JDK:-}" ]; then
  [ -x "$ANDROID_JDK/bin/java" ] || { echo "ANDROID_JDK has no bin/java: $ANDROID_JDK" >&2; exit 1; }
  jdk_home=$ANDROID_JDK
fi
gradle=$tools/gradle-$GRADLE/bin/gradle
sdkmanager=$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager
ndk=$ANDROID_HOME/ndk/$NDK
toolchain=$ndk/toolchains/llvm/prebuilt/$ndk_host/bin
cmake=$ANDROID_HOME/cmake/$CMAKE/bin/cmake

# Only into the shell of the script: the user's own Java and Gradle stay
export JAVA_HOME="$jdk_home" GRADLE_USER_HOME="$tools/gradle-home"
export PATH="$jdk_home/bin:$PATH"

jobs=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)

say() { printf '\n== %s\n' "$*"; }

# fetch URL FILE: downloaded once, into FILE
fetch() {
  [ -s "$2" ] && return 0
  mkdir -p "$(dirname "$2")"
  echo "Downloading $1"
  curl -fL --retry 3 --progress-bar -o "$2.part" "$1"
  mv "$2.part" "$2"
}

# unpack ARCHIVE FOLDER: into FOLDER, without the archive's own top folder
unpack() {
  rm -rf "$2" && mkdir -p "$2"
  case $1 in
    *.zip) tmp=$2.unzip
           rm -rf "$tmp" && mkdir -p "$tmp" && unzip -q "$1" -d "$tmp"
           (cd "$tmp"/* && tar cf - .) | (cd "$2" && tar xf -)
           rm -rf "$tmp" ;;
    *) tar xf "$1" -C "$2" --strip-components 1 ;;
  esac
}

prereqs() {
  # So uninstall knows whether the SDK is ours to remove: only if there
  # was no such folder at all
  [ -e "$ANDROID_HOME" ] || { mkdir -p "$tools"; touch "$tools/made-sdk"; }
  mkdir -p "$tools"

  if [ ! -x "$jdk_home/bin/java" ]; then
    say "JDK $JDK"
    jdk_url=$(printf 'https://api.adoptium.net/v3/binary/version/jdk-%s/%s/%s/jdk/hotspot/normal/eclipse' \
              "$(echo "$JDK" | sed 's/+/%2B/')" "$jdk_os" "$jdk_arch")
    fetch "$jdk_url" "$tools/downloads/jdk-$JDK-$jdk_os-$jdk_arch.tar.gz"
    unpack "$tools/downloads/jdk-$JDK-$jdk_os-$jdk_arch.tar.gz" "$tools/jdk-$JDK"
  fi

  if [ ! -x "$gradle" ]; then
    say "Gradle $GRADLE"
    fetch "https://services.gradle.org/distributions/gradle-$GRADLE-bin.zip" "$tools/downloads/gradle-$GRADLE-bin.zip"
    unpack "$tools/downloads/gradle-$GRADLE-bin.zip" "$tools/gradle-$GRADLE"
  fi

  # Also when another version is there
  if [ ! -x "$sdkmanager" ] || [ ! -f "$tools/cmdline-tools-$CMDLINE_TOOLS" ]; then
    say "Android command-line tools $CMDLINE_TOOLS"
    fetch "https://dl.google.com/android/repository/commandlinetools-$os-${CMDLINE_TOOLS}_latest.zip" \
          "$tools/downloads/commandlinetools-$os-$CMDLINE_TOOLS.zip"
    unpack "$tools/downloads/commandlinetools-$os-$CMDLINE_TOOLS.zip" "$ANDROID_HOME/cmdline-tools/latest"
    rm -f "$tools"/cmdline-tools-*
    touch "$tools/cmdline-tools-$CMDLINE_TOOLS"
  fi

  # Google's licenses are for whoever builds to accept: asked here, or
  # accepted beforehand with ANDROID_ACCEPT_LICENSES=yes (in CI)
  say "Android SDK licenses"
  if [ "${ANDROID_ACCEPT_LICENSES:-}" = yes ]; then
    yes | "$sdkmanager" --sdk_root="$ANDROID_HOME" --licenses >/dev/null || true
  elif [ -t 0 ]; then
    "$sdkmanager" --sdk_root="$ANDROID_HOME" --licenses
  else
    echo "Run make android-prereqs in a terminal to read and accept them, or set ANDROID_ACCEPT_LICENSES=yes"
  fi

  say "Platform $PLATFORM, build tools $BUILD_TOOLS, NDK $NDK, CMake $CMAKE"
  "$sdkmanager" --sdk_root="$ANDROID_HOME" "platforms;android-$PLATFORM" "build-tools;$BUILD_TOOLS" \
    "ndk;$NDK" "cmake;$CMAKE" "platform-tools"

  status
}

status() {
  for p in "$jdk_home/bin/java" "$gradle" "$sdkmanager" "$ANDROID_HOME/platforms/android-$PLATFORM" \
           "$ANDROID_HOME/build-tools/$BUILD_TOOLS" "$ndk" "$cmake" "$ANDROID_HOME/platform-tools/adb"; do
    if [ -e "$p" ]; then echo "  yes  $p"; else echo "  no   $p"; missing=1; fi
  done
  if [ -n "${missing:-}" ]; then
    echo "Something's missing: make android-prereqs"
    return 1
  fi
}

uninstall() {
  if [ -f "$tools/made-sdk" ]; then
    echo "Removing $ANDROID_HOME, which make android-prereqs made"
    rm -rf "$ANDROID_HOME"
  else
    echo "Removing $tools. The rest of $ANDROID_HOME was there before: left as it is."
    rm -rf "$tools"
  fi
  echo "And $work"
  rm -rf "$work"
}

# A library's stamp, so it's built only once for these versions
built() { [ -f "$work/stamps/$1" ]; }
done_() { mkdir -p "$work/stamps"; touch "$work/stamps/$1"; }

# CMake, for the SDL libraries: Android is one of theirs
cmake_build() {
  name=$1 dir=$2
  shift 2
  "$cmake" -S "$dir" -B "$dir/build-android" -G Ninja \
    -DCMAKE_MAKE_PROGRAM="$ANDROID_HOME/cmake/$CMAKE/bin/ninja" \
    -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI="$ABI" -DANDROID_PLATFORM="android-$MIN_SDK" -DANDROID_STL=c++_static \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" \
    -DCMAKE_FIND_ROOT_PATH="$prefix" -DCMAKE_PREFIX_PATH="$prefix" "$@"
  "$cmake" --build "$dir/build-android" -j "$jobs"
  "$cmake" --install "$dir/build-android"
  done_ "$name"
}

cross_file() {
  cat > "$work/cross.ini" <<EOF
[constants]
toolchain = '$toolchain'
prefix = '$prefix'

[binaries]
c = toolchain / 'aarch64-linux-android$MIN_SDK-clang'
cpp = toolchain / 'aarch64-linux-android$MIN_SDK-clang++'
ar = toolchain / 'llvm-ar'
strip = toolchain / 'llvm-strip'
ranlib = toolchain / 'llvm-ranlib'
pkg-config = 'pkg-config'

[built-in options]
c_args = ['-I' + prefix / 'include', '-fPIC']
cpp_args = ['-I' + prefix / 'include', '-fPIC']
c_link_args = ['-L' + prefix / 'lib']
cpp_link_args = ['-L' + prefix / 'lib', '-static-libstdc++']
default_library = 'static'
prefer_static = true
pkg_config_path = ''

[properties]
pkg_config_libdir = prefix / 'lib' / 'pkgconfig'
libraries = [prefix / 'lib']

[host_machine]
system = 'android'
subsystem = 'android'
kernel = 'linux'
cpu_family = 'aarch64'
cpu = 'aarch64'
endian = 'little'
EOF
}

# meson_build NAME DIR [OPTIONS...]
meson_build() {
  name=$1 dir=$2
  shift 2
  rm -rf "$dir/build-android"
  meson setup "$dir/build-android" "$dir" --cross-file "$work/cross.ini" --prefix "$prefix" \
    --libdir lib --buildtype release "$@"
  ninja -C "$dir/build-android"
  meson install -C "$dir/build-android" --quiet
  done_ "$name"
}

libraries() {
  dl=$work/downloads

  if ! built "sdl2-$SDL2"; then
    say "SDL2 $SDL2"
    fetch "https://github.com/libsdl-org/SDL/releases/download/release-$SDL2/SDL2-$SDL2.tar.gz" "$dl/SDL2-$SDL2.tar.gz"
    unpack "$dl/SDL2-$SDL2.tar.gz" "$work/src/SDL2"
    cmake_build "sdl2-$SDL2" "$work/src/SDL2" -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF
  fi

  if ! built "sdl2-image-$SDL2_IMAGE"; then
    say "SDL2_image $SDL2_IMAGE"
    fetch "https://github.com/libsdl-org/SDL_image/releases/download/release-$SDL2_IMAGE/SDL2_image-$SDL2_IMAGE.tar.gz" \
          "$dl/SDL2_image-$SDL2_IMAGE.tar.gz"
    unpack "$dl/SDL2_image-$SDL2_IMAGE.tar.gz" "$work/src/SDL2_image"
    # PNG and TGA, by stb_image, which needs nothing else
    cmake_build "sdl2-image-$SDL2_IMAGE" "$work/src/SDL2_image" -DBUILD_SHARED_LIBS=OFF \
      -DSDL2IMAGE_SAMPLES=OFF -DSDL2IMAGE_TESTS=OFF -DSDL2IMAGE_VENDORED=OFF -DSDL2IMAGE_BACKEND_STB=ON \
      -DSDL2IMAGE_AVIF=OFF -DSDL2IMAGE_JXL=OFF -DSDL2IMAGE_TIF=OFF -DSDL2IMAGE_WEBP=OFF
  fi

  if ! built "sdl2-ttf-$SDL2_TTF"; then
    say "SDL2_ttf $SDL2_TTF"
    fetch "https://github.com/libsdl-org/SDL_ttf/releases/download/release-$SDL2_TTF/SDL2_ttf-$SDL2_TTF.tar.gz" \
          "$dl/SDL2_ttf-$SDL2_TTF.tar.gz"
    unpack "$dl/SDL2_ttf-$SDL2_TTF.tar.gz" "$work/src/SDL2_ttf"
    # FreeType comes with it
    cmake_build "sdl2-ttf-$SDL2_TTF" "$work/src/SDL2_ttf" -DBUILD_SHARED_LIBS=OFF \
      -DSDL2TTF_SAMPLES=OFF -DSDL2TTF_VENDORED=ON -DSDL2TTF_HARFBUZZ=OFF
  fi

  cross_file

  if ! built "proxy-libintl-$PROXY_LIBINTL"; then
    say "proxy-libintl $PROXY_LIBINTL (gettext, which Android hasn't got)"
    fetch "https://github.com/frida/proxy-libintl/archive/refs/tags/$PROXY_LIBINTL.tar.gz" "$dl/proxy-libintl-$PROXY_LIBINTL.tar.gz"
    unpack "$dl/proxy-libintl-$PROXY_LIBINTL.tar.gz" "$work/src/proxy-libintl"
    meson_build "proxy-libintl-$PROXY_LIBINTL" "$work/src/proxy-libintl"
  fi

  if ! built "glib-$GLIB"; then
    say "GLib $GLIB"
    fetch "https://download.gnome.org/sources/glib/${GLIB%.*}/glib-$GLIB.tar.xz" "$dl/glib-$GLIB.tar.xz"
    unpack "$dl/glib-$GLIB.tar.xz" "$work/src/glib"
    # pcre2 and libffi come as its subprojects
    meson_build "glib-$GLIB" "$work/src/glib" -Dtests=false -Dintrospection=disabled \
      -Dnls=disabled -Dlibmount=disabled -Dselinux=disabled -Dxattr=false -Dman-pages=disabled \
      -Ddocumentation=false -Dsysprof=disabled -Dglib_debug=disabled
  fi

  if ! built "sqlite-$SQLITE"; then
    say "SQLite $SQLITE"
    fetch "https://www.sqlite.org/$SQLITE_YEAR/sqlite-amalgamation-$SQLITE.zip" "$dl/sqlite-amalgamation-$SQLITE.zip"
    unpack "$dl/sqlite-amalgamation-$SQLITE.zip" "$work/src/sqlite"
    "$toolchain/aarch64-linux-android$MIN_SDK-clang" -O2 -fPIC -DSQLITE_THREADSAFE=1 \
      -c "$work/src/sqlite/sqlite3.c" -o "$work/src/sqlite/sqlite3.o"
    mkdir -p "$prefix/lib/pkgconfig" "$prefix/include"
    rm -f "$prefix/lib/libsqlite3.a"
    "$toolchain/llvm-ar" rcs "$prefix/lib/libsqlite3.a" "$work/src/sqlite/sqlite3.o"
    cp "$work/src/sqlite/sqlite3.h" "$work/src/sqlite/sqlite3ext.h" "$prefix/include/"
    printf '%s\n' "prefix=$prefix" 'libdir=${prefix}/lib' 'includedir=${prefix}/include' '' \
      'Name: SQLite' 'Description: SQL database engine' "Version: $SQLITE" \
      'Libs: -L${libdir} -lsqlite3' 'Libs.private: -lm -ldl' 'Cflags: -I${includedir}' \
      > "$prefix/lib/pkgconfig/sqlite3.pc"
    done_ "sqlite-$SQLITE"
  fi

  if ! built "tinysoundfont-$TINYSOUNDFONT"; then
    say "TinySoundFont $TINYSOUNDFONT"
    rm -f "$dl/tsf.h"
    fetch "https://raw.githubusercontent.com/schellingb/TinySoundFont/$TINYSOUNDFONT/tsf.h" "$dl/tsf.h"
    mkdir -p "$prefix/include"
    cp "$dl/tsf.h" "$prefix/include/"
    done_ "tinysoundfont-$TINYSOUNDFONT"
  fi

  # For invites: libdatachannel, and the OpenSSL it encrypts with
  if ! built "openssl-$OPENSSL"; then
    say "OpenSSL $OPENSSL"
    ssl=https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL/openssl-$OPENSSL.tar.gz
    fetch "$ssl" "$dl/openssl-$OPENSSL.tar.gz"
    fetch "$ssl.sha256" "$dl/openssl-$OPENSSL.tar.gz.sha256"
    sum=$( (sha256sum "$dl/openssl-$OPENSSL.tar.gz" 2>/dev/null || shasum -a 256 "$dl/openssl-$OPENSSL.tar.gz") | cut -d' ' -f1)
    grep -qi "^$sum" "$dl/openssl-$OPENSSL.tar.gz.sha256" || { echo "OpenSSL's checksum doesn't match."; exit 1; }
    unpack "$dl/openssl-$OPENSSL.tar.gz" "$work/src/openssl"
    (cd "$work/src/openssl" &&
     export ANDROID_NDK_ROOT="$ndk" PATH="$toolchain:$PATH" &&
     ./Configure android-arm64 -D__ANDROID_API__="$MIN_SDK" no-shared no-tests no-apps no-docs \
       --prefix="$prefix" --libdir=lib >/dev/null &&
     make -j "$jobs" build_libs >/dev/null &&
     make install_dev >/dev/null)
    done_ "openssl-$OPENSSL"
  fi

  # Again when the script that builds it changed
  datachannel=datachannel-$(cksum < "$src/extra/datachannel.sh" | awk '{ print $1 }')-openssl-$OPENSSL
  if ! built "$datachannel"; then
    say "libdatachannel"
    CMAKE_PROGRAM=$cmake NINJA_PROGRAM=$ANDROID_HOME/cmake/$CMAKE/bin/ninja \
      sh "$src/extra/datachannel.sh" "$work/datachannel" \
      -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
      -DANDROID_ABI="$ABI" -DANDROID_PLATFORM="android-$MIN_SDK" -DANDROID_STL=c++_static \
      -DCMAKE_FIND_ROOT_PATH="$prefix" -DOPENSSL_ROOT_DIR="$prefix" -DOPENSSL_USE_STATIC_LIBS=ON
    cp "$work/datachannel/prefix/lib"/*.a "$prefix/lib/"
    cp -R "$work/datachannel/prefix/include/rtc" "$prefix/include/"
    done_ "$datachannel"
  fi

  # Not built, only packed into the APK
  gu=$dl/GeneralUser-GS-$GENERALUSER_GS
  gu_url=https://raw.githubusercontent.com/mrbumpy409/GeneralUser-GS/$GENERALUSER_GS
  fetch "$gu_url/GeneralUser-GS.sf2" "$gu/GeneralUser-GS.sf2"
  fetch "$gu_url/documentation/LICENSE.txt" "$gu/LICENSE.txt"
}

build() {
  out=${1:?"android.sh build OUT"}
  status >/dev/null || { status; exit 1; }
  mkdir -p "$work"
  libraries

  say "Linthesia $version"
  if [ ! -f "$work/game/build.ninja" ]; then
    meson setup "$work/game" "$src" --cross-file "$work/cross.ini" --buildtype debugoptimized
  else
    # A library it can do without may be there now
    meson setup --reconfigure "$work/game" >/dev/null
  fi
  ninja -C "$work/game"

  # What Gradle packs besides the project's own: SDL's Java side, of
  # the same version as the library, the libraries, the icon, and the
  # game's files as make install would put them
  say "APK"
  apk=$work/apk
  rm -rf "$apk" "$work/stage"
  mkdir -p "$apk/java" "$apk/jniLibs/$ABI" "$apk/res/mipmap" "$apk/assets"
  meson install -C "$work/game" --destdir "$work/stage" --no-rebuild --quiet
  cp -R "$work/stage"/*/*/share/linthesia "$apk/assets/"
  # What the game unpacks (AndroidFiles.cpp): a checksum and size, then the path
  (cd "$apk/assets/linthesia" && find . -type f | sed 's|^\./||' | LC_ALL=C sort | \
     while IFS= read -r f; do printf '%s %s\n' "$(cksum < "$f" | awk '{ print $1 "-" $2 }')" "$f"; done > ../files.txt &&
     mv ../files.txt files.txt)
  cp -R "$work/src/SDL2/android-project/app/src/main/java/org" "$apk/java/"
  cp "$prefix/lib/libSDL2.so" "$apk/jniLibs/$ABI/"
  cp "$work/game/src/libmain.so" "$apk/jniLibs/$ABI/"
  # What the icon shows, in the shape the launcher gives icons (ic_launcher.xml)
  cp "$src/graphics/linthesia.png" "$apk/res/mipmap/ic_launcher_art.png"
  # The built-in synth's, read from the APK (not unpacked, as linthesia/ is)
  mkdir -p "$apk/assets/soundfonts"
  cp "$gu/GeneralUser-GS.sf2" "$apk/assets/soundfonts/"
  cp "$gu/LICENSE.txt" "$apk/assets/soundfonts/GeneralUser-GS-LICENSE.txt"

  code=$(echo "$version" | awk -F. '{ printf "%d", $1 * 10000 + $2 * 100 + $3 }')
  (cd "$src/android" && "$gradle" --no-daemon --console plain assembleDebug \
    -Plinthesia.native="$apk" -Plinthesia.version="$version" -Plinthesia.code="$code" \
    -Plinthesia.compileSdk="$PLATFORM" -Plinthesia.minSdk="$MIN_SDK" -Plinthesia.abi="$ABI" \
    -Plinthesia.buildTools="$BUILD_TOOLS" -Plinthesia.ndk="$NDK")

  mkdir -p "$out"
  cp "$src/android/app/build/outputs/apk/debug/app-debug.apk" "$out/Linthesia-$version-$ABI.apk"
  echo
  echo "$out/Linthesia-$version-$ABI.apk"
}

# The devices adb is connected to, one serial each
devices() {
  "$adb" devices | sed -n 's/^\([^ 	]*\)	device$/\1/p'
}

# One to install on: ANDROID_SERIAL if it's set, or the only one there is.
# Of several, the address ANDROID_DEVICE gives, or else the only one on USB
# (the same phone is often there over USB and Wi-Fi both). Over Wi-Fi it's connected again first: ANDROID_DEVICE=address:port, or
# else what announces itself (Wireless debugging, once paired).
pick_device() {
  if [ -n "${ANDROID_DEVICE:-}" ]; then
    "$adb" connect "$ANDROID_DEVICE" >/dev/null || true
  fi
  if [ -z "$(devices)" ]; then
    for found in $("$adb" mdns services 2>/dev/null | awk '/_adb-tls-connect/ { print $3 }'); do
      echo "Connecting to $found over Wi-Fi"
      "$adb" connect "$found" >/dev/null || true
    done
    sleep 1
  fi
  if [ -n "${ANDROID_SERIAL:-}" ]; then
    devices | grep -qx "$ANDROID_SERIAL" && return 0
    echo "$ANDROID_SERIAL isn't connected. adb sees:" >&2
    devices | sed 's/^/  /' >&2
    echo "Over USB: a cable that carries data, and on the phone Developer options >" >&2
    echo "USB debugging, then allow this computer when it asks." >&2
    exit 1
  fi
  count=$(devices | wc -l)
  if [ "$count" -eq 0 ]; then
    echo "No Android device found. Connect it with USB, or over Wi-Fi: turn on" >&2
    echo "Settings > Developer options > Wireless debugging (it turns off when the" >&2
    echo "device restarts), or give its address: ANDROID_DEVICE=192.168.1.20:41234" >&2
    exit 1
  fi
  if [ "$count" -gt 1 ]; then
    if [ -n "${ANDROID_DEVICE:-}" ] && devices | grep -qx "$ANDROID_DEVICE"; then
      chosen=$ANDROID_DEVICE
    else
      # Only those on USB say where they're plugged in
      chosen=$("$adb" devices -l | awk '$2 == "device" && / usb:/ { print $1 }')
    fi
    if [ -n "$chosen" ] && [ "$(printf '%s\n' "$chosen" | wc -l)" -eq 1 ]; then
      echo "Installing on $chosen"
      export ANDROID_SERIAL="$chosen"
      return 0
    fi
    echo "More than one device: choose one with ANDROID_SERIAL=..." >&2
    devices | sed 's/^/  /' >&2
    exit 1
  fi
}

install_apk() {
  out=${1:?"android.sh install OUT"}
  apk=$out/Linthesia-$version-$ABI.apk
  adb=$ANDROID_HOME/platform-tools/adb
  if [ ! -f "$apk" ]; then
    echo "There's no $apk yet: make android builds it" >&2
    exit 1
  fi
  pick_device
  "$adb" install -r "$apk"
  "$adb" shell am start -n com.github.linthesia/.LinthesiaActivity
}

case ${1:-} in
  prereqs) prereqs ;;
  build) build "${2:-}" ;;
  install) install_apk "${2:-}" ;;
  status) status ;;
  uninstall) uninstall ;;
  *) sed -n '2,10s/^# \{0,1\}//p' "$0"; exit 1 ;;
esac
