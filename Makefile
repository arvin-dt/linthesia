# Shortcuts for setting up, building and installing Linthesia on
# Debian and Ubuntu, or macOS with Homebrew. The build itself is done by
# meson (see README.md). Works with the GNU make 3.81 that macOS comes with.

BUILD_DIR ?= build

# Where make ci sends the commit to be built
CI_REMOTE ?= fork

VERSION := $(shell sed -n "s/^ *version *: *'\([^']*\)'.*/\1/p" meson.build | head -n 1)

# Packages: built apart from build/, into build/packages/
RELEASE_DIR := build-release
PACKAGES    := $(BUILD_DIR)/packages
STAGE       := $(RELEASE_DIR)/stage

# Darwin on macOS, Linux otherwise
UNAME := $(shell uname -s 2>/dev/null)
MACOS := $(filter Darwin,$(UNAME))

ifneq ($(MACOS),)
# Homebrew's own folder: /opt/homebrew, or /usr/local on Intel Macs
BREW        := $(shell command -v brew 2>/dev/null)
BREW_PREFIX := $(if $(BREW),$(shell '$(BREW)' --prefix),/usr/local)
PREFIX      ?= $(BREW_PREFIX)
BREW_PKGS   := pkg-config meson ninja gettext glib sqlite sdl2 sdl2_ttf sdl2_image \
               cmake openssl@3
# Formulae that brew keeps out of its prefix, so pkg-config has to be told
KEG_ONLY    := sqlite openssl@3
EMPTY       :=
SPACE       := $(EMPTY) $(EMPTY)
# And its headers and libraries, such as gettext's, which the compiler doesn't look in
MESON_ENV   := CPPFLAGS='-I$(BREW_PREFIX)/include' LDFLAGS='-L$(BREW_PREFIX)/lib'
export PKG_CONFIG_PATH := $(subst $(SPACE),:,$(foreach f,$(KEG_ONLY),$(BREW_PREFIX)/opt/$(f)/lib/pkgconfig))$(if $(PKG_CONFIG_PATH),:$(PKG_CONFIG_PATH))
# make app: Linthesia in /Applications, which starts the game make install installed
APP_DIR     ?= /Applications
APP         := $(APP_DIR)/Linthesia.app
LSREGISTER  := /System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister
else
PREFIX ?= /usr
endif

# sudo only if the prefix isn't ours to write to (Homebrew's is)
# (or, if it isn't there yet, the folder it would be made in)
SUDO = $(if $(shell p='$(PREFIX)'; while [ ! -e "$$p" ] && [ "$$p" != / ]; do p=$$(dirname "$$p"); done; \
              test -w "$$p" && echo yes),,sudo)

# Libraries come from BUILD-DEPENDS. These are the tools to build and
# install with, and what's needed to hear something.
BUILD_TOOLS := build-essential pkg-config meson ninja-build gettext \
               gtk-update-icon-cache
SYNTH       := fluidsynth fluid-soundfont-gm alsa-utils

SERVICE      := fluidsynth.service
TEMPLATE     := extra/fluidsynth-override.conf.in
CONFIG_HOME  := $(or $(XDG_CONFIG_HOME),$(HOME)/.config)
OVERRIDE_DIR := $(CONFIG_HOME)/systemd/user/$(SERVICE).d
OVERRIDE     := $(OVERRIDE_DIR)/override.conf

# Loudness of FluidSynth. Keeps the installed one, unless given: make service GAIN=0.5
INSTALLED_GAIN := $(shell sed -n 's/^ExecStart=.* -g \([0-9.]*\) .*/\1/p' '$(OVERRIDE)' 2>/dev/null)
GAIN           ?= $(or $(INSTALLED_GAIN),0.8)

# Samples of each step, at 48 kHz. Less is quicker to sound, but may crackle.
BUFFER ?= $(or $(shell sed -n 's/^# Buffer: //p' '$(OVERRIDE)' 2>/dev/null),256)

# Another piano for the same program: none, salamander (1.4 GB of memory), or the path of an .sf2
PIANO      ?= $(or $(shell sed -n 's/^# Piano: //p' '$(OVERRIDE)' 2>/dev/null),none)
SOUNDFONTS := $(or $(XDG_DATA_HOME),$(HOME)/.local/share)/soundfonts
SALAMANDER := $(SOUNDFONTS)/SalamanderGrandPiano.sf2
PIANO_FILE  = $(if $(filter none,$(PIANO)),,$(if $(filter salamander,$(PIANO)),$(SALAMANDER),$(PIANO)))

# PipeWire if it's running and FluidSynth knows it
DRIVER = $(shell systemctl --user is-active --quiet pipewire.service && \
           fluidsynth -a help 2>&1 | grep -q "'pipewire'" && echo pipewire || echo pulseaudio)

.DEFAULT_GOAL := help
.PHONY: all full sheets sheets-publish sheets-fetch sheets-status android android-prereqs android-install android-deploy android-status android-clean android-uninstall clean uninstall install-user uninstall-user ci ci-status packages deb rpm appimage dmg release release-build app app-uninstall macos-only sheet-music photos audio links loopback audio-uninstall extras extras-status extras-check photos-uninstall help prereqs build test test-alsa install linux-only not-root service service-update \
        service-restart service-status service-uninstall salamander salamander-uninstall

help: ## Show this help
	@awk -F ':.*## ' '/^[a-z-]+:.*## / { printf "  make %-21s %s\n", $$1, $$2 }' Makefile

all: ## Set up everything but the extras: prereqs, build, test, install, then the app (macOS) or the service (Linux, unless it's there)
	@$(MAKE) --no-print-directory prereqs
	@$(MAKE) --no-print-directory build
	@$(MAKE) --no-print-directory test
	@$(MAKE) --no-print-directory install
ifneq ($(MACOS),)
	@$(MAKE) --no-print-directory app
else
	@if test -f '$(OVERRIDE)' && grep -q 'make service' '$(OVERRIDE)'; then \
	  echo "The FluidSynth service is installed already (make service to change it)."; \
	else $(MAKE) --no-print-directory service; fi
endif

full: ## make all, and the extras: MuseScore, homr, audio, links, the sheet music, and a check of them
	@$(MAKE) --no-print-directory all
	@$(MAKE) --no-print-directory extras
	@$(MAKE) --no-print-directory links
	@$(MAKE) --no-print-directory extras-check
	@$(MAKE) --no-print-directory sheets-fetch || echo "No sheet music fetched, but all else is done. Make it with make sheets, or SHEETS=none."

prereqs: ## Install everything needed to build and play (uses sudo, or Homebrew on macOS)
ifneq ($(MACOS),)
	@xcode-select -p >/dev/null 2>&1 || \
	  { echo "The compiler is missing. Run: xcode-select --install"; exit 1; }
	@test -n '$(BREW)' || { echo "Homebrew is missing. Get it from https://brew.sh"; exit 1; }
	'$(BREW)' install $(BREW_PKGS)
else
	sudo apt-get update
	sudo apt-get install -y $(BUILD_TOOLS) $(SYNTH) $$(grep -v '^ *#' BUILD-DEPENDS)
endif

build: ## Build into build/
	@if test -f '$(BUILD_DIR)/build.ninja' && ! grep -qF -- '$(CURDIR)' '$(BUILD_DIR)/build.ninja'; then \
	  echo "$(BUILD_DIR)/ was set up for another checkout or machine. Setting it up again."; \
	  rm -rf '$(BUILD_DIR)'; fi
	@test -f '$(BUILD_DIR)/build.ninja' || $(MESON_ENV) meson setup --prefix '$(PREFIX)' '$(BUILD_DIR)'
	ninja -C '$(BUILD_DIR)'

datachannel: ## Build libdatachannel, for playing over the internet by invite (needs cmake, and OpenSSL's headers)
ifneq ($(MACOS),)
	sh extra/datachannel.sh '$(CURDIR)/build-datachannel' -DOPENSSL_ROOT_DIR='$(BREW_PREFIX)/opt/openssl@3'
else
	sh extra/datachannel.sh
endif
	@if test -f '$(BUILD_DIR)/build.ninja'; then meson setup --reconfigure '$(BUILD_DIR)' >/dev/null; fi

clean: ## Remove build/, so the next build sets it up again
	rm -rf '$(BUILD_DIR)'

test: build ## Run the tests, without MIDI or a screen
	meson test -C '$(BUILD_DIR)' --suite game --print-errorlogs

test-alsa: linux-only build ## (Linux only) Run the tests which need the ALSA sequencer (takes a while)
	meson test -C '$(BUILD_DIR)' --suite alsa --print-errorlogs

# GitHub builds the ci branch (.github/workflows/build.yml). It's moved to
# the last commit here, without leaving the branch you're on.
ci: ## Build the last commit on GitHub, on Linux and macOS (CI_REMOTE=fork)
	@git rev-parse --verify -q HEAD >/dev/null || { echo "Nothing is committed yet."; exit 1; }
	@git diff --quiet HEAD || echo "Not sent, as they aren't committed: $$(git diff --name-only HEAD | tr '\n' ' ')"
	@if test "$$(git symbolic-ref -q --short HEAD)" = ci; then :; else git branch -f ci HEAD; fi
	git push --force '$(CI_REMOTE)' HEAD:refs/heads/ci
	@$(MAKE) --no-print-directory ci-status

ci-status: ## Where to see how the build on GitHub goes
	@url=$$(git remote get-url '$(CI_REMOTE)' | sed -E 's#^git@github.com:#https://github.com/#; s#\.git$$##'); \
	  echo "Builds of $$(git rev-parse --short HEAD) ($$(git log -1 --format=%s)): $$url/actions?query=branch%3Aci"

# A tag of the version in meson.build. GitHub builds the packages for it,
# and makes them a release.
release: ## Tag the last commit with the version in meson.build and push it, for GitHub to make a release of its packages (CI_REMOTE=fork)
	@git diff --quiet HEAD || echo "Not in the release, as they aren't committed: $$(git diff --name-only HEAD | tr '\n' ' ')"
	@! git rev-parse -q --verify 'refs/tags/v$(VERSION)' >/dev/null || \
	  { echo "v$(VERSION) is tagged already. Raise the version in meson.build first."; exit 1; }
	@# Not above the newest tag, here or on the remote: the version wasn't raised
	@last=$$( { git tag -l 'v*'; git ls-remote --tags --refs '$(CI_REMOTE)' 2>/dev/null | sed 's#.*refs/tags/##'; } | grep -E '^v[0-9]' | sed 's/^v//' | sort -V | tail -n 1); \
	  if test -n "$$last" && test "$$(printf '%s\n%s\n' "$$last" '$(VERSION)' | sort -V | tail -n 1)" != '$(VERSION)'; then \
	    echo "The version is $(VERSION), but v$$last is tagged already. Raise it in meson.build first."; exit 1; fi
	@# A tag of a commit GitHub doesn't have would build nothing
	@git branch -r --contains HEAD 2>/dev/null | grep -q '^ *$(CI_REMOTE)/' || \
	  { echo "This commit isn't on $(CI_REMOTE). Push it first (git push, or make ci)."; exit 1; }
	@if test -f extra/sheets.version && test "$$(git log -1 --format=%ct -- music)" -gt "$$(git log -1 --format=%ct -- extra/sheets.version)" 2>/dev/null; then \
	  echo "Warning: music/ changed after extra/sheets.version did. The packages may have old sheet music (make sheets, sheets-publish)."; fi
	git tag -a 'v$(VERSION)' -m 'Linthesia $(VERSION)'
	git push '$(CI_REMOTE)' 'v$(VERSION)'
	@url=$$(git remote get-url '$(CI_REMOTE)' | sed -E 's#^git@github.com:#https://github.com/#; s#\.git$$##'); \
	  echo "The packages will be at $$url/releases/tag/v$(VERSION) when the build is done: $$url/actions"

# Built for /usr (or /usr/local on macOS), installed into a folder of its own,
# with the sheet music of the songs (SHEETS=none: without it)
release-build: sheets-fetch
	@test -f '$(RELEASE_DIR)/build.ninja' || $(MESON_ENV) meson setup --buildtype release --prefix '$(if $(MACOS),/usr/local,/usr)' '$(RELEASE_DIR)'
	ninja -C '$(RELEASE_DIR)'
	rm -rf 'build-release/stage'
	DESTDIR="$(CURDIR)/$(STAGE)" meson install -C '$(RELEASE_DIR)' --no-rebuild --quiet

packages: $(if $(MACOS),dmg,deb appimage) ## Make the packages for this system, into build/packages/

deb: linux-only release-build ## (Linux only) Make a .deb, for Debian and Ubuntu
	@rm -rf 'build-release/deb'
	@cp -a '$(STAGE)' '$(RELEASE_DIR)/deb'
	@# Made by dpkg when it installs, for every package
	@rm -f '$(RELEASE_DIR)/deb/usr/share/icons/hicolor/icon-theme.cache'
	@mkdir -p '$(RELEASE_DIR)/deb/DEBIAN' '$(RELEASE_DIR)/deb/debian' '$(PACKAGES)'
	@echo 'Source: linthesia' > '$(RELEASE_DIR)/deb/debian/control'
	@cd '$(RELEASE_DIR)/deb' && depends=$$(dpkg-shlibdeps -O --ignore-missing-info -e usr/bin/linthesia 2>/dev/null | sed -n 's/^shlibs:Depends=//p') && \
	  rm -r debian && \
	  printf '%s\n' 'Package: linthesia' 'Version: $(VERSION)' "Architecture: $$(dpkg --print-architecture)" \
	    'Maintainer: Linthesia developers <https://github.com/linthesia/linthesia>' \
	    "Depends: $$depends" 'Recommends: fluidsynth, fluid-soundfont-gm' \
	    'Section: games' 'Priority: optional' "Installed-Size: $$(du -sk usr | cut -f1)" \
	    'Homepage: https://github.com/linthesia/linthesia' \
	    'Description: game for learning to play the piano' \
	    ' Falling notes show what to play, from a MIDI keyboard. Hundreds of songs' \
	    ' and drills come with it, sorted by how hard they are.' > DEBIAN/control
	dpkg-deb --root-owner-group --build '$(RELEASE_DIR)/deb' '$(PACKAGES)/linthesia_$(VERSION)_'"$$(dpkg --print-architecture)"'.deb'

# linuxdeploy copies in the libraries, except those every system has (glibc, GL, ALSA)
LINUXDEPLOY     := $(RELEASE_DIR)/tools/linuxdeploy-$(shell uname -m).AppImage
LINUXDEPLOY_URL := https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-$(shell uname -m).AppImage

$(LINUXDEPLOY):
	@mkdir -p '$(dir $@)'
	curl -fsSL -o '$@' '$(LINUXDEPLOY_URL)'
	chmod +x '$@'

rpm: linux-only ## (Linux only) Make an .rpm and its source .rpm, for Fedora and openSUSE (needs rpmbuild)
	@command -v rpmbuild >/dev/null || { echo "rpmbuild is missing (rpm-build)."; exit 1; }
	@rm -rf '$(RELEASE_DIR)/rpm'
	@mkdir -p '$(RELEASE_DIR)/rpm' '$(PACKAGES)'
	git archive --format=tar.gz --prefix='linthesia-$(VERSION)/' -o '$(RELEASE_DIR)/rpm/linthesia-$(VERSION).tar.gz' HEAD
	rpmbuild -ba packaging/linthesia.spec --define '_topdir $(CURDIR)/$(RELEASE_DIR)/rpm' \
	  --define '_sourcedir $(CURDIR)/$(RELEASE_DIR)/rpm' --define 'pkg_version $(VERSION)'
	cp '$(RELEASE_DIR)'/rpm/RPMS/*/*.rpm '$(RELEASE_DIR)'/rpm/SRPMS/*.rpm '$(PACKAGES)/'

appimage: linux-only release-build $(LINUXDEPLOY) ## (Linux only) Make an AppImage, which runs on most Linux systems
	@rm -rf 'build-release/AppDir'
	@mkdir -p '$(RELEASE_DIR)/AppDir' '$(PACKAGES)'
	@cp -a '$(STAGE)/usr' '$(RELEASE_DIR)/AppDir/'
	cd '$(RELEASE_DIR)' && APPIMAGE_EXTRACT_AND_RUN=1 NO_STRIP=1 LINUXDEPLOY_OUTPUT_VERSION='$(VERSION)' \
	  "$(CURDIR)/$(LINUXDEPLOY)" --appdir AppDir --output appimage \
	  -d AppDir/usr/share/applications/linthesia.desktop -i AppDir/usr/share/icons/hicolor/128x128/apps/linthesia.png
	mv '$(RELEASE_DIR)'/Linthesia*-'$(VERSION)'-*.AppImage '$(PACKAGES)/Linthesia-$(VERSION)-$(shell uname -m).AppImage'

# The program with its files and Homebrew's libraries inside the app, so
# it needs nothing else. Not signed by a developer: the first time, it's
# opened with right-click > Open.
DMG_DIR := $(RELEASE_DIR)/dmg
DMG_APP := $(DMG_DIR)/Linthesia.app

dmg: macos-only release-build ## (macOS only) Make a .dmg with Linthesia.app, which needs no Homebrew
	@command -v dylibbundler >/dev/null || { echo "dylibbundler is missing: brew install dylibbundler"; exit 1; }
	@rm -rf 'build-release/dmg'
	@mkdir -p '$(DMG_APP)/Contents/MacOS' '$(DMG_APP)/Contents/Resources' '$(DMG_APP)/Contents/Frameworks' \
	  '$(RELEASE_DIR)/linthesia.iconset' '$(PACKAGES)'
	@sed 's/@VERSION@/$(VERSION)/g' extra/Info.plist.in > '$(DMG_APP)/Contents/Info.plist'
	cp '$(STAGE)/usr/local/bin/linthesia' '$(DMG_APP)/Contents/MacOS/'
	cp -R '$(STAGE)/usr/local/share' '$(DMG_APP)/Contents/Resources/'
	dylibbundler -of -b -x '$(DMG_APP)/Contents/MacOS/linthesia' -d '$(DMG_APP)/Contents/Frameworks' \
	  -p @executable_path/../Frameworks/ -s '$(STAGE)/usr/local/lib' $(foreach f,$(KEG_ONLY),-s '$(BREW_PREFIX)/opt/$(f)/lib')
	swift extra/macos-icon.swift graphics/linthesia.png '$(RELEASE_DIR)/linthesia-macos.png'
	@for s in 16 32 128 256 512; do \
	  sips -z $$s $$s '$(RELEASE_DIR)/linthesia-macos.png' --out '$(RELEASE_DIR)/linthesia.iconset/icon_'$$s'x'$$s'.png' >/dev/null && \
	  sips -z $$((s*2)) $$((s*2)) '$(RELEASE_DIR)/linthesia-macos.png' --out '$(RELEASE_DIR)/linthesia.iconset/icon_'$$s'x'$$s'@2x.png' >/dev/null || exit 1; done
	iconutil -c icns -o '$(DMG_APP)/Contents/Resources/linthesia.icns' '$(RELEASE_DIR)/linthesia.iconset'
	@# Apple Silicon runs nothing unsigned: signed for no one in particular
	codesign --force --deep --sign - '$(DMG_APP)'
	ln -s /Applications '$(DMG_DIR)/Applications'
	hdiutil create -volname 'Linthesia $(VERSION)' -srcfolder '$(DMG_DIR)' -ov -format UDZO \
	  '$(PACKAGES)/Linthesia-$(VERSION)-$(shell uname -m).dmg'

# What make install put in, kept where make clean doesn't remove it
INSTALL_LIST := $(PREFIX)/share/linthesia/install-log.txt

# Also removes what the install before put in that this one doesn't have,
# such as songs moved or renamed since. With sudo, meson's log of it in
# build/ is given back, or an install without sudo couldn't write it.
# Android: the tools in ANDROID_HOME (~/Android/Sdk if it isn't set), the
# libraries in build-android/, the versions in extra/android.versions
# SERIAL=... chooses the device, when adb sees more than one
ANDROID := $(if $(SERIAL),ANDROID_SERIAL='$(SERIAL)' )sh extra/android.sh
SHEETS_SH := sh extra/sheets.sh

sheets: build ## Make the sheet music of all songs with MuseScore, for the packages (JOBS=4; takes a while)
	$(SHEETS_SH) make '$(BUILD_DIR)' '$(CI_REMOTE)'

sheets-publish: ## Put the sheet music make sheets made on GitHub, for packages to fetch (needs gh)
	$(SHEETS_SH) publish '$(BUILD_DIR)'

sheets-fetch: ## Get the sheet music extra/sheets.version names, unless it's here already (packages do this)
	$(SHEETS_SH) fetch '$(BUILD_DIR)'

sheets-status: ## Which sheet music is published, and which is here
	$(SHEETS_SH) status

android-prereqs: ## Android: get the JDK, Gradle, the Android SDK and NDK, without sudo (about 4 GB)
	$(ANDROID) prereqs

android: sheets-fetch ## Android: build the APK, into build/packages/ (the libraries take a while the first time)
	$(ANDROID) build '$(PACKAGES)'

android-install: android ## Android: build it, install it on the phone that adb sees, and start it
	$(ANDROID) install '$(PACKAGES)'

android-deploy: ## Android: install the APK that was built last, and start it, without building (SERIAL=... to choose one, ANDROID_DEVICE=address:port over Wi-Fi)
	$(ANDROID) install '$(PACKAGES)'

android-status: ## Android: show which of the tools are there
	$(ANDROID) status

android-clean: ## Android: remove build-android/, so the libraries are built again
	rm -rf build-android

android-uninstall: ## Android: remove what make android-prereqs put in, and build-android/
	$(ANDROID) uninstall

install: build ## Build, and install the game (uses sudo if the prefix needs it; PREFIX=/usr, or Homebrew's on macOS)
	@# build/ may have been set up for another prefix
	@meson configure '$(BUILD_DIR)' -Dprefix='$(PREFIX)' >/dev/null
	@old=$$(mktemp) && \
	  { cat '$(INSTALL_LIST)' 2>/dev/null || cat '$(BUILD_DIR)/meson-logs/install-log.txt' 2>/dev/null || :; } > "$$old" && \
	  echo "$(SUDO) ninja -C '$(BUILD_DIR)' install" && $(SUDO) ninja -C '$(BUILD_DIR)' install && \
	  { test -z '$(SUDO)' || $(SUDO) chown "$$(id -u):$$(id -g)" '$(BUILD_DIR)/meson-logs/install-log.txt'; } && \
	  { cat '$(BUILD_DIR)/meson-logs/install-log.txt'; echo '$(INSTALL_LIST)'; } | $(SUDO) tee '$(INSTALL_LIST)' >/dev/null && \
	  sh extra/uninstall.sh --stale '$(PREFIX)' "$$old" '$(INSTALL_LIST)'; \
	  status=$$?; rm -f "$$old"; exit $$status

# Only for you, without sudo: the game in ~/.local/bin, and in the menus
install-user: ## Install the game for you only, in ~/.local, without sudo
	@$(MAKE) --no-print-directory install PREFIX='$(HOME)/.local'
	@case ":$$PATH:" in *":$(HOME)/.local/bin:"*) ;; \
	  *) echo "$(HOME)/.local/bin isn't in your PATH yet. It is after you log in again, or start it from the menu." ;; esac

uninstall-user: ## Remove what make install-user put in
	@$(MAKE) --no-print-directory uninstall PREFIX='$(HOME)/.local'

uninstall: ## Remove what make install put in, and on macOS what make app did (uses sudo if the prefix needs it; PREFIX=/usr, or Homebrew's on macOS)
	@if test -f '$(INSTALL_LIST)'; then sh extra/uninstall.sh '$(PREFIX)' '$(INSTALL_LIST)'; \
	elif test -f '$(BUILD_DIR)/meson-logs/install-log.txt'; then sh extra/uninstall.sh '$(PREFIX)' '$(BUILD_DIR)/meson-logs/install-log.txt'; \
	else echo "Nothing to remove: there's no list of what make install put in $(PREFIX)."; fi
ifneq ($(MACOS),)
	@! test -d '$(APP)' || { rm -r '$(APP)' && echo "Removed $(APP)."; }
endif

app: macos-only install ## (macOS only) Add Linthesia to /Applications, for Launchpad, Spotlight and the Dock
	@test -w '$(APP_DIR)' || { echo "$(APP_DIR) isn't yours to write to. Try: make app APP_DIR=$$HOME/Applications"; exit 1; }
	@rm -rf '$(APP)'
	@mkdir -p '$(APP)/Contents/MacOS' '$(APP)/Contents/Resources' '$(BUILD_DIR)/linthesia.iconset'
	@sed 's/@VERSION@/$(VERSION)/g' extra/Info.plist.in > '$(APP)/Contents/Info.plist'
	@printf '#!/bin/sh\n# Started from Finder, PATH has no Homebrew in it\nexport PATH="%s/bin:$$PATH"\nexec "%s/bin/linthesia" "$$@"\n' \
	  '$(BREW_PREFIX)' '$(PREFIX)' > '$(APP)/Contents/MacOS/linthesia'
	@chmod +x '$(APP)/Contents/MacOS/linthesia'
	@swift extra/macos-icon.swift graphics/linthesia.png '$(BUILD_DIR)/linthesia-macos.png'
	@for s in 16 32 128 256 512; do \
	  sips -z $$s $$s '$(BUILD_DIR)/linthesia-macos.png' --out '$(BUILD_DIR)/linthesia.iconset/icon_'$$s'x'$$s'.png' >/dev/null && \
	  sips -z $$((s*2)) $$((s*2)) '$(BUILD_DIR)/linthesia-macos.png' --out '$(BUILD_DIR)/linthesia.iconset/icon_'$$s'x'$$s'@2x.png' >/dev/null || exit 1; done
	@iconutil -c icns -o '$(APP)/Contents/Resources/linthesia.icns' '$(BUILD_DIR)/linthesia.iconset'
	@'$(LSREGISTER)' -f '$(APP)' 2>/dev/null || touch '$(APP)'
	@echo "Added $(APP). It starts $(PREFIX)/bin/linthesia, so run make app again after moving Homebrew."

app-uninstall: macos-only ## (macOS only) Remove Linthesia from /Applications
	rm -rf '$(APP)'

# Optional programs. Only installed when asked for, and not if they're there.
sheet-music: ## Optional: MuseScore 4, for sheet music and scores (uses sudo; Homebrew on macOS)
	@sh extra/extras.sh sheet-music

photos: ## Optional: that and homr, to read photos (700 MB, uses sudo)
	@FORCE='$(FORCE)' sh extra/extras.sh photos

audio: ## Optional: to read recordings of a piano (1.2 GB, uses sudo if uv is missing)
	@sh extra/extras.sh audio

extras: ## Optional: all of those, and a file chooser (uses sudo)
	@FORCE='$(FORCE)' sh extra/extras.sh all

links: ## Optional: yt-dlp and ffmpeg, to add songs from links (uses sudo for ffmpeg)
	@sh extra/extras.sh links

loopback: macos-only ## (macOS only) Optional: BlackHole and ffmpeg, to record what the Mac plays (asks for your password)
	@sh extra/extras.sh loopback

extras-status: ## Show which optional programs are there
	@sh extra/extras.sh status

extras-check: ## Check that they still work, with a page whose notes are known
	@sh extra/extras.sh check

photos-uninstall: ## Remove homr and its models
	@sh extra/extras.sh uninstall-photos

audio-uninstall: ## Remove linthesia-audio and its models
	@sh extra/extras.sh uninstall-audio

# FluidSynth as a systemd service, and the ALSA sequencer, are Linux's
linux-only:
	@test -z '$(MACOS)' || { echo "make $(MAKECMDGOALS) is only for Linux."; exit 1; }

macos-only:
	@test -n '$(MACOS)' || { echo "make $(MAKECMDGOALS) is only for macOS."; exit 1; }

# The service belongs to the user who is logged in
not-root: linux-only
	@test "$$(id -u)" != 0 || { echo "Run this as your own user, without sudo."; exit 1; }

service: not-root ## (Linux only) Install or update the FluidSynth service, and restart it (GAIN=0.8 BUFFER=256 PIANO=none)
	@echo '$(GAIN)' | grep -Eqx '[0-9]+(\.[0-9]+)?' && \
	  awk 'BEGIN { exit !($(GAIN) > 0 && $(GAIN) <= 10) }' || \
	  { echo "GAIN has to be a number above 0, up to 10."; exit 1; }
	@systemctl --user cat $(SERVICE) >/dev/null 2>&1 || \
	  { echo "FluidSynth isn't installed. Run: make prereqs"; exit 1; }
	@test -f /usr/share/sounds/sf2/FluidR3_GM.sf2 || \
	  { echo "The soundfont isn't installed. Run: make prereqs"; exit 1; }
	@echo '$(BUFFER)' | grep -Eqx '64|128|256|512|1024|2048' || \
	  { echo "BUFFER has to be 64, 128, 256, 512, 1024 or 2048."; exit 1; }
	@test -z '$(PIANO_FILE)' || { echo '$(PIANO_FILE)' | grep -Eqx '/[A-Za-z0-9/._+-]+' && test -r '$(PIANO_FILE)'; } || \
	  { echo "PIANO has to be none, salamander (after: make salamander), or the whole path of an .sf2 without spaces."; exit 1; }
	@mkdir -p '$(OVERRIDE_DIR)'
	@if test -f '$(OVERRIDE)' && ! grep -q 'make service' '$(OVERRIDE)'; then \
	  cp --backup=numbered '$(OVERRIDE)' '$(OVERRIDE).bak'; echo "Kept your previous override as $(OVERRIDE).bak"; fi
	@sed -e 's/@GAIN@/$(GAIN)/' -e 's/@BUFFER@/$(BUFFER)/' -e 's/@DRIVER@/$(DRIVER)/' \
	  -e 's|@PIANO@|$(PIANO)|' -e 's|@PIANOFILE@|$(if $(PIANO_FILE), $(PIANO_FILE))|' $(TEMPLATE) > '$(OVERRIDE).new' && mv '$(OVERRIDE).new' '$(OVERRIDE)'
	@echo "Installed $(OVERRIDE) (gain $(GAIN), buffer $(BUFFER), piano $(PIANO), $(DRIVER))"
	systemctl --user daemon-reload
	systemctl --user enable $(SERVICE)
	@$(MAKE) --no-print-directory service-restart

service-update: service ## (Linux only) Same as service

service-restart: not-root ## (Linux only) Restart FluidSynth, and reconnect Linthesia if it's open
	@sh extra/restart-fluidsynth.sh $(SERVICE)

service-status: linux-only ## (Linux only) Show how the service is doing
	@systemctl --user --no-pager status $(SERVICE) || true
	@sh extra/fluidsynth-health.sh $(SERVICE)

service-uninstall: not-root ## (Linux only) Stop the service and remove our changes to it
	-systemctl --user disable --now $(SERVICE)
	rm -f '$(OVERRIDE)'
	-rmdir '$(OVERRIDE_DIR)'
	systemctl --user daemon-reload

salamander: not-root ## (Linux only) Optional: download the Salamander piano (300 MB, 1.3 GB on disk), for make service PIANO=salamander
	@sh extra/salamander.sh install '$(SALAMANDER)'

salamander-uninstall: not-root ## (Linux only) Remove it
	@! grep -q '^# Piano: salamander' '$(OVERRIDE)' 2>/dev/null || \
	  { echo "The service uses it. First: make service PIANO=none"; exit 1; }
	@sh extra/salamander.sh uninstall '$(SALAMANDER)'
