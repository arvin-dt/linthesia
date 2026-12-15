# linthesia

![Build Status](https://github.com/linthesia/linthesia/actions/workflows/c-cpp.yml/badge.svg)


Linthesia is a fork of the Windows/Mac game called Synthesia. It is a game of playing music using a MIDI keyboard (or your PC keyboard), following a .mid file.

Synthesia up to version 0.6.1a is Open Source. This project uses the latest source from sourceforge.

## Build

To compile, you need a basic c++ toolchain, and satisfy all dependences which are on BUILD-DEPENDS file. Then, just:

    $ meson --prefix /usr build
    $ ninja -C build
    $ ninja -C build install #probably with sudo

### macOS

With [Homebrew](https://brew.sh) and Xcode's command line tools (`xcode-select --install`):

    $ make prereqs   # brew install of what's needed
    $ make install   # into Homebrew's folder, without sudo
    $ make app       # and Linthesia in /Applications, for Launchpad, Spotlight and the Dock

MIDI goes through CoreMIDI. The sound is the *Built-in synth* (macOS's own General MIDI instruments), unless another output is chosen, so FluidSynth and `make service` aren't needed, and are only for Linux.

Not done yet for macOS: the optional programs (sheet music, photos, recordings of a piano, links and the file chooser) are installed with snap and apt-get, so `make sheet-music`, `photos`, `audio`, `extras` and `links` are only for Linux. `make help` marks every target that is.

## Test

    $ make test       # the game itself, without MIDI or a screen
    $ make test-alsa  # the metronome and recording, through the ALSA sequencer

The tests are in `tests/`, and only built to be run. They use a temporary folder instead of your settings and music. To see what they draw, set `LINTHESIA_TEST_SHOTS` to the whole path of a folder where the screenshots should be saved.

## How to use
- In most case, just run `/usr/bin/linthesia` binary, and Enjoy :-)
- Linthesia provides you with several musics that will be installed in `/usr/share/linthesia/music/` you can use `--lib-path` to define an other path when required. (read `linthesia -h` since last used path is preserved). Only music that may be shared is shipped: drills, songs arranged for each level from first steps to medium, holiday and old popular songs, classical pieces and ragtime in the public domain, and the Learning and Keyboard Classics songs. `music/SOURCES.md` says where each comes from.
- Linthesia will use anything it finds to play sound. You might want to install `fluidsynth` or `TiMidity++` to run the midi server required for it to produce a sound. You keyboard might provide output that can (probably) be used too, if wanted.

## Sound

    $ make service                   # FluidSynth as a service, also to update it
    $ make service BUFFER=512        # if it crackles (256 otherwise)
    $ make service GAIN=0.5          # quieter
    $ make service-status            # also tells whether it's in swap, and real-time

Settings are kept until they're given again. The soundfont is kept out of swap, and with PipeWire the sound has real-time priority.

A better piano, by Alexander Holm (CC BY 3.0), is optional. It takes 1.4 GB of memory, so not with less than 8 GB:

    $ make salamander                # downloads 296 MB
    $ make service PIANO=salamander  # or PIANO=none, or the path of another .sf2
    $ make salamander-uninstall

## Sheet music (optional)

With [MuseScore](https://musescore.org) 4 installed, Linthesia can write songs and recordings as sheet music, and show it while you play (F7). Scores (`.musicxml`, `.mxl`, `.mscz`, `.mscx`) dropped onto the window become songs in My Music. Everything else works without it.

    $ make sheet-music    # or: sudo snap install musescore

The `musescore` and `musescore3` packages of Ubuntu are too old. For an AppImage, set `LINTHESIA_MUSESCORE` to its whole path, or to nothing to never use MuseScore. Help (the Sheet tab) tells whether it was found.

## Photos of sheet music (optional)

With [homr](https://github.com/liebharc/homr) and MuseScore 4 installed, photos or scans of printed sheet music dropped onto the window become songs in My Music, with the MusicXML beside them to correct in MuseScore. Photos called `name-1.jpg`, `name-2.jpg` and so on become one song. It runs on this computer, takes half a minute or more and 2 GB of memory for each page, and makes mistakes.

    $ make photos            # MuseScore, uv and homr: what's missing of them
    $ make extras-status     # what's there
    $ make extras-check      # whether they still work, such as after an update
    $ make photos-uninstall  # removes homr and its models

It's for Ubuntu, as your own user, and skips what's there. Elsewhere, install MuseScore 4 and uv first. The version of homr is the one in `extra/homr.version`.

Set `LINTHESIA_HOMR` to the whole path of homr if it's elsewhere, or to nothing to never use it. Help (the Photos tab) tells whether it was found.

## Recordings of a piano (optional)

Recordings (`.mp3`, `.wav`, `.flac`, `.ogg`) dropped onto the window become songs in My Music, with a track for each hand. The notes are read by [Transkun](https://github.com/Yujia-Yan/Transkun) and the beats by [beat_this](https://github.com/CPJKU/beat_this). It runs on this computer, takes one to three times as long as the recording and 1.5 GB of memory, and makes mistakes. MuseScore isn't needed.

Of songs with other instruments or voices, it makes a piano cover instead, with [AMT-APC](https://github.com/misya11p/amt-apc). You're asked which one it is. The code of AMT-APC is under the MIT license, but its weights, which `make audio` downloads from its authors, come from a model that's CC BY-NC-SA, so covers aren't for commercial use.

    $ make audio            # uv and linthesia-audio (1.2 GB): what's missing of them
    $ make audio-uninstall  # removes linthesia-audio and its models

Recordings can also be made in the game: *Record audio* in My Music records what the computer plays, or a microphone, with whichever of `pw-record`, `parecord`, `ffmpeg` or `arecord` works. It stops by itself 8 seconds after the song ends, and the silence before and after it is cut. It's kept as FLAC if `flac` or `ffmpeg` is there, otherwise as WAV. *Add from a link* takes the sound of a web page with [yt-dlp](https://github.com/yt-dlp/yt-dlp) and ffmpeg; only use it for what you may download.

    $ make links            # yt-dlp (with uv) and ffmpeg (uses sudo): what's missing of them

A song from sheet music can be matched to a recording of it, a file, one that's recorded, or a link: *Match*, below your songs in My Music, or drop one onto the window again and choose *Match a recording*. Its notes, hands and bars stay, the timing and how loud each note is come from the recording, and notes misread by a semitone or an octave are corrected to what's heard. Run `make audio` again for it.

Any song can get a simpler version, with only the melody in the right hand and a bass note on the beats in the left: *Simpler* below hard songs, *Cover and simpler one* when a recording is read, or drop a song of My Music onto the window again. Others get *Fuller* instead: all of the song, with notes of its chords under the melody and above the bass, and if that isn't a level harder yet, long bass notes broken into eighths. (Not "easier" and "harder", which are how hard songs are.) The recording a song was made of is kept beside it, so a piano cover can be read again as a piano.

Hands that were guessed wrong can be fixed in the song: pause it, press *Hands*, and right click or double click a falling note to give it to the other hand. That's for your songs with a track for each hand. The song as it was is kept hidden beside it, and *Undo all* puts it back.

Run `make audio` again after updating the source. Set `LINTHESIA_AUDIO` to the whole path of linthesia-audio if it's elsewhere, or to nothing to never use it. Help (the Audio tab) tells whether it was found.

## Credits

Visit https://github.com/linthesia/linthesia for more info.

Join the chat at https://gitter.im/linthesia/linthesia
