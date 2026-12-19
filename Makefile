# Shortcuts for setting up, building and installing Linthesia on
# Debian and Ubuntu, or macOS with Homebrew. The build itself is done by
# meson (see README.md). Works with the GNU make 3.81 that macOS comes with.

BUILD_DIR ?= build

# Where make ci sends the commit to be built
CI_REMOTE ?= fork

# Darwin on macOS, Linux otherwise
UNAME := $(shell uname -s 2>/dev/null)
MACOS := $(filter Darwin,$(UNAME))

ifneq ($(MACOS),)
# Homebrew's own folder: /opt/homebrew, or /usr/local on Intel Macs
BREW        := $(shell command -v brew 2>/dev/null)
BREW_PREFIX := $(if $(BREW),$(shell '$(BREW)' --prefix),/usr/local)
PREFIX      ?= $(BREW_PREFIX)
BREW_PKGS   := pkg-config meson ninja gettext glib glibmm@2.66 sqlite sdl2 sdl2_ttf sdl2_image
# Formulae that brew keeps out of its prefix, so pkg-config has to be told
KEG_ONLY    := sqlite glibmm@2.66
EMPTY       :=
SPACE       := $(EMPTY) $(EMPTY)
# And its headers and libraries, such as gettext's, which the compiler doesn't look in
MESON_ENV   := CPPFLAGS='-I$(BREW_PREFIX)/include' LDFLAGS='-L$(BREW_PREFIX)/lib'
export PKG_CONFIG_PATH := $(subst $(SPACE),:,$(foreach f,$(KEG_ONLY),$(BREW_PREFIX)/opt/$(f)/lib/pkgconfig))$(if $(PKG_CONFIG_PATH),:$(PKG_CONFIG_PATH))
# make app: Linthesia in /Applications, which starts the game make install installed
APP_DIR     ?= /Applications
APP         := $(APP_DIR)/Linthesia.app
VERSION     := $(shell sed -n "s/^ *version *: *'\([^']*\)'.*/\1/p" meson.build | head -n 1)
LSREGISTER  := /System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister
else
PREFIX ?= /usr
endif

# sudo only if the prefix isn't ours to write to (Homebrew's is)
SUDO = $(if $(shell test -w '$(PREFIX)' && echo yes),,sudo)

# Libraries come from BUILD-DEPENDS. These are the tools to build and
# install with, and what's needed to hear something.
BUILD_TOOLS := build-essential pkg-config meson ninja-build gettext \
               libgl-dev libglib2.0-bin gtk-update-icon-cache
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
.PHONY: clean ci ci-status app app-uninstall macos-only sheet-music photos audio links audio-uninstall extras extras-status extras-check photos-uninstall help prereqs build test test-alsa install linux-only not-root service service-update \
        service-restart service-status service-uninstall salamander salamander-uninstall

help: ## Show this help
	@awk -F ':.*## ' '/^[a-z-]+:.*## / { printf "  make %-21s %s\n", $$1, $$2 }' Makefile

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

clean: ## Remove build/, so the next build sets it up again
	rm -rf '$(BUILD_DIR)'

test: build ## Run the tests, without MIDI or a screen
	meson test -C '$(BUILD_DIR)' --suite game --print-errorlogs

test-alsa: linux-only build ## Run the tests which need the ALSA sequencer (takes a while) (Linux only)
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

install: build ## Build, and install the game (uses sudo if the prefix needs it)
	$(SUDO) ninja -C '$(BUILD_DIR)' install

app: macos-only install ## Add Linthesia to /Applications, for Launchpad, Spotlight and the Dock (macOS only)
	@test -w '$(APP_DIR)' || { echo "$(APP_DIR) isn't yours to write to. Try: make app APP_DIR=$$HOME/Applications"; exit 1; }
	@rm -rf '$(APP)'
	@mkdir -p '$(APP)/Contents/MacOS' '$(APP)/Contents/Resources' '$(BUILD_DIR)/linthesia.iconset'
	@sed 's/@VERSION@/$(VERSION)/g' extra/Info.plist.in > '$(APP)/Contents/Info.plist'
	@printf '#!/bin/sh\n# Started from Finder, PATH has no Homebrew in it\nexport PATH="%s/bin:$$PATH"\nexec "%s/bin/linthesia" "$$@"\n' \
	  '$(BREW_PREFIX)' '$(PREFIX)' > '$(APP)/Contents/MacOS/linthesia'
	@chmod +x '$(APP)/Contents/MacOS/linthesia'
	@for s in 16 32 128 256 512; do \
	  sips -z $$s $$s graphics/linthesia.png --out '$(BUILD_DIR)/linthesia.iconset/icon_'$$s'x'$$s'.png' >/dev/null && \
	  sips -z $$((s*2)) $$((s*2)) graphics/linthesia.png --out '$(BUILD_DIR)/linthesia.iconset/icon_'$$s'x'$$s'@2x.png' >/dev/null || exit 1; done
	@iconutil -c icns -o '$(APP)/Contents/Resources/linthesia.icns' '$(BUILD_DIR)/linthesia.iconset'
	@'$(LSREGISTER)' -f '$(APP)' 2>/dev/null || touch '$(APP)'
	@echo "Added $(APP). It starts $(PREFIX)/bin/linthesia, so run make app again after moving Homebrew."

app-uninstall: macos-only ## Remove Linthesia from /Applications (macOS only)
	rm -rf '$(APP)'

# Optional programs. Only installed when asked for, and not if they're there.
sheet-music: linux-only ## Optional: MuseScore 4, for sheet music and scores (uses sudo) (Linux only)
	@sh extra/extras.sh sheet-music

photos: linux-only ## Optional: that and homr, to read photos (700 MB, uses sudo) (Linux only)
	@FORCE='$(FORCE)' sh extra/extras.sh photos

audio: linux-only ## Optional: to read recordings of a piano (1.2 GB, uses sudo if uv is missing) (Linux only)
	@sh extra/extras.sh audio

extras: linux-only ## Optional: all of those, and a file chooser (uses sudo) (Linux only)
	@FORCE='$(FORCE)' sh extra/extras.sh all

links: linux-only ## Optional: yt-dlp and ffmpeg, to add songs from links (uses sudo for ffmpeg) (Linux only)
	@sh extra/extras.sh links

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

service: not-root ## Install or update the FluidSynth service, and restart it (GAIN=0.8 BUFFER=256 PIANO=none) (Linux only)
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

service-update: service ## Same as service (Linux only)

service-restart: not-root ## Restart FluidSynth, and reconnect Linthesia if it's open (Linux only)
	@sh extra/restart-fluidsynth.sh $(SERVICE)

service-status: linux-only ## Show how the service is doing (Linux only)
	@systemctl --user --no-pager status $(SERVICE) || true
	@sh extra/fluidsynth-health.sh $(SERVICE)

service-uninstall: not-root ## Stop the service and remove our changes to it (Linux only)
	-systemctl --user disable --now $(SERVICE)
	rm -f '$(OVERRIDE)'
	-rmdir '$(OVERRIDE_DIR)'
	systemctl --user daemon-reload

salamander: not-root ## Optional: download the Salamander piano (300 MB, 1.3 GB on disk), for make service PIANO=salamander (Linux only)
	@sh extra/salamander.sh install '$(SALAMANDER)'

salamander-uninstall: not-root ## Remove it (Linux only)
	@! grep -q '^# Piano: salamander' '$(OVERRIDE)' 2>/dev/null || \
	  { echo "The service uses it. First: make service PIANO=none"; exit 1; }
	@sh extra/salamander.sh uninstall '$(SALAMANDER)'
