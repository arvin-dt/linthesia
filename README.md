# linthesia

![Build Status](https://github.com/linthesia/linthesia/actions/workflows/c-cpp.yml/badge.svg)


Linthesia is a fork of the Windows/Mac game called Synthesia. It is a game of playing music using a MIDI keyboard (or your PC keyboard), following a .mid file.

Synthesia up to version 0.6.1a is Open Source. This project uses the latest source from sourceforge.

## Build

To compile, you need a basic c++ toolchain, and satisfy all dependences which are on BUILD-DEPENDS file. Then, just:

    $ meson --prefix /usr build
    $ ninja -C build
    $ ninja -C build install #probably with sudo

## Test

    $ make test       # the game itself, without MIDI or a screen
    $ make test-alsa  # the metronome and recording, through the ALSA sequencer

The tests are in `tests/`, and only built to be run. They use a temporary folder instead of your settings and music. To see what they draw, set `LINTHESIA_TEST_SHOTS` to the whole path of a folder where the screenshots should be saved.

## How to use
- In most case, just run `/usr/bin/linthesia` binary, and Enjoy :-)
- Linthesia provides you with several musics that will be installed in `/usr/share/linthesia/music/` you can use `--lib-path` to define an other path when required. (read `linthesia -h` since last used path is preserved).
- Linthesia will use anything it finds to play sound. You might want to install `fluidsynth` or `TiMidity++` to run the midi server required for it to produce a sound. You keyboard might provide output that can (probably) be used too, if wanted.

## Sheet music (optional)

With [MuseScore](https://musescore.org) 4 installed, Linthesia can write songs and recordings as sheet music, and show it while you play (F7). Everything else works without it.

    $ sudo snap install musescore

The `musescore` and `musescore3` packages of Ubuntu are too old. For an AppImage, set `LINTHESIA_MUSESCORE` to its whole path, or to nothing to never use MuseScore. Help (the Sheet tab) tells whether it was found.

## Credits

Visit https://github.com/linthesia/linthesia for more info.

Join the chat at https://gitter.im/linthesia/linthesia
