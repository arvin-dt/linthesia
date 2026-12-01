# Shortcuts for setting up, building and installing Linthesia on
# Debian and Ubuntu. The build itself is done by meson (see README.md).

PREFIX    ?= /usr
BUILD_DIR ?= build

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

.DEFAULT_GOAL := help
.PHONY: sheet-music photos extras extras-status extras-check photos-uninstall help prereqs build test test-alsa install not-root service service-update \
        service-restart service-status service-uninstall

help: ## Show this help
	@awk -F ':.*## ' '/^[a-z-]+:.*## / { printf "  make %-18s %s\n", $$1, $$2 }' Makefile

prereqs: ## Install everything needed to build and play (uses sudo)
	sudo apt-get update
	sudo apt-get install -y $(BUILD_TOOLS) $(SYNTH) $$(grep -v '^ *#' BUILD-DEPENDS)

build: ## Build into build/
	@test -f '$(BUILD_DIR)/build.ninja' || meson setup --prefix '$(PREFIX)' '$(BUILD_DIR)'
	ninja -C '$(BUILD_DIR)'

test: build ## Run the tests, without MIDI or a screen
	meson test -C '$(BUILD_DIR)' --suite game --print-errorlogs

test-alsa: build ## Run the tests which need the ALSA sequencer (takes a while)
	meson test -C '$(BUILD_DIR)' --suite alsa --print-errorlogs

install: build ## Build, and install the game (uses sudo)
	sudo ninja -C '$(BUILD_DIR)' install

# Optional programs. Only installed when asked for, and not if they're there.
sheet-music: ## Optional: MuseScore 4, for sheet music and scores (uses sudo)
	@sh extra/extras.sh sheet-music

photos: ## Optional: that and homr, to read photos (700 MB, uses sudo)
	@FORCE='$(FORCE)' sh extra/extras.sh photos

extras: ## Optional: all of those, and a file chooser (uses sudo)
	@FORCE='$(FORCE)' sh extra/extras.sh all

extras-status: ## Show which optional programs are there
	@sh extra/extras.sh status

extras-check: ## Check that they still work, with a page whose notes are known
	@sh extra/extras.sh check

photos-uninstall: ## Remove homr and its models
	@sh extra/extras.sh uninstall-photos

# The service belongs to the user who is logged in
not-root:
	@test "$$(id -u)" != 0 || { echo "Run this as your own user, without sudo."; exit 1; }

service: not-root ## Install or update the FluidSynth service, and restart it (GAIN=0.8)
	@echo '$(GAIN)' | grep -Eqx '[0-9]+(\.[0-9]+)?' && \
	  awk 'BEGIN { exit !($(GAIN) > 0 && $(GAIN) <= 10) }' || \
	  { echo "GAIN has to be a number above 0, up to 10."; exit 1; }
	@systemctl --user cat $(SERVICE) >/dev/null 2>&1 || \
	  { echo "FluidSynth isn't installed. Run: make prereqs"; exit 1; }
	@test -f /usr/share/sounds/sf2/FluidR3_GM.sf2 || \
	  { echo "The soundfont isn't installed. Run: make prereqs"; exit 1; }
	@mkdir -p '$(OVERRIDE_DIR)'
	@if test -f '$(OVERRIDE)' && ! grep -q 'make service' '$(OVERRIDE)'; then \
	  cp --backup=numbered '$(OVERRIDE)' '$(OVERRIDE).bak'; echo "Kept your previous override as $(OVERRIDE).bak"; fi
	@sed 's/@GAIN@/$(GAIN)/' $(TEMPLATE) > '$(OVERRIDE).new' && mv '$(OVERRIDE).new' '$(OVERRIDE)'
	@echo "Installed $(OVERRIDE) (gain $(GAIN))"
	systemctl --user daemon-reload
	systemctl --user enable $(SERVICE)
	@$(MAKE) --no-print-directory service-restart

service-update: service ## Same as service

service-restart: not-root ## Restart FluidSynth, and reconnect Linthesia if it's open
	@sh extra/restart-fluidsynth.sh $(SERVICE)

service-status: ## Show how the service is doing
	@systemctl --user --no-pager status $(SERVICE) || true

service-uninstall: not-root ## Stop the service and remove our changes to it
	-systemctl --user disable --now $(SERVICE)
	rm -f '$(OVERRIDE)'
	-rmdir '$(OVERRIDE_DIR)'
	systemctl --user daemon-reload
