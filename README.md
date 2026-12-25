# linthesia

![Build Status](https://github.com/arvin-dt/linthesia/actions/workflows/build.yml/badge.svg)

Linthesia is a game for learning to play the piano. You play a MIDI keyboard (or your computer keyboard) along with a `.mid` file, and the notes fall toward the keys.

It began as a fork of Synthesia, which was open source up to version 0.6.1a.

## About this fork

This is a continuation of [linthesia/linthesia](https://github.com/linthesia/linthesia), whose last release was 0.8.0 (February 2022) and which is no longer maintained. It keeps the `linthesia` name, binary and desktop file, so it can replace the older version, and it stays under GPL version 2 only (see `COPYING`). Original copyright notices are kept; files added since 0.8.0 carry their own.

What it adds since 0.8.0:

- **Practice:** learn a song in parts, split hands, sections and chunks, streaks and scores, count-in, looping, difficulty grades, a Free Play mode, and a metronome.
- **Your music:** record yourself, import audio, photos or sheet music (optional MuseScore, homr and AMT tools), and keep everything in My Music with progress per profile.
- **Playing together:** share songs and play as an ensemble over LAN, VPN or the internet, with no server or account.
- **Platforms:** macOS (CoreMIDI and the built-in synth) and Android (USB and BLE MIDI), besides Linux, with builds for AppImage, deb, dmg and APK.
- **Interface:** scalable fonts, themes, avatars, keyboard navigation, an in-game Help, and a bundled library of music that may be shared (`music/SOURCES.md`).
- **Project:** automated tests, and CI that builds and releases the packages.

## Build

To compile, you need a basic C++ toolchain and the dependencies listed in the `BUILD-DEPENDS` file. Then:

    $ meson --prefix /usr build
    $ ninja -C build
    $ ninja -C build install #probably with sudo

### macOS

With [Homebrew](https://brew.sh) and Xcode's command line tools (`xcode-select --install`):

    $ make prereqs   # brew install of what's needed
    $ make install   # into Homebrew's folder, without sudo
    $ make app       # and Linthesia in /Applications, for Launchpad, Spotlight and the Dock

MIDI goes through CoreMIDI. The sound is the *Built-in synth* (macOS's own General MIDI instruments), unless another output is chosen, so FluidSynth and `make service` aren't needed, and are only for Linux.

The optional programs (sheet music, photos, recordings of a piano, links) are installed by the same `make sheet-music`, `photos`, `audio`, `extras` and `links` as on Linux, with Homebrew instead of snap and apt-get. macOS has its own file chooser. `make help` marks the targets that are only for one system.

Everything, on Linux or macOS:

    $ make all     # prereqs, build, test, install, then the app (macOS) or the FluidSynth service (Linux, if it isn't there)
    $ make full    # that, and the extras: MuseScore, homr, linthesia-audio, yt-dlp, ffmpeg, the sheet music, and a check of them

## Releases and CI

`make ci` pushes the last commit to the `ci` branch, and `make release` tags the version in `meson.build` as `v<version>` and pushes the tag. Only those, and the Actions tab's button, start the build in `.github/workflows/build.yml`: pushes of other branches don't. It runs the same targets as here (`make build`, `test`, `deb`, `appimage`, `dmg`, `android`), and for a tag it makes a GitHub release of the packages. It doesn't run `make all` or `full`, which install on this computer.

To release:

    $ # raise the version in meson.build, and commit
    $ make sheets sheets-publish   # only if the songs changed, then commit extra/sheets.version
    $ git push
    $ make release

`make release` refuses if the version isn't above the newest tag, or if the commit isn't on GitHub yet. The packages carry the sheet music `extra/sheets.version` names, and it warns if `music/` changed since.

## Test

    $ make test       # the game itself, without MIDI or a screen
    $ make test-alsa  # the metronome and recording, through the ALSA sequencer

The tests are in `tests/`, and only built to be run. They use a temporary folder instead of your settings and music. To see what they draw, set `LINTHESIA_TEST_SHOTS` to the whole path of a folder where the screenshots should be saved.

## How to use
- In most cases, just run `/usr/bin/linthesia`.
- Linthesia installs several songs in `/usr/share/linthesia/music/`. Use `--lib-path` to choose another folder (see `linthesia -h`; the last path used is remembered). Only music that may be shared is shipped: drills, songs arranged for each level from first steps to medium, holiday and old popular songs, classical pieces and ragtime in the public domain, and the Learning and Keyboard Classics songs. `music/SOURCES.md` says where each comes from.
- Linthesia plays sound through whatever it finds. You may want to install `fluidsynth` or `TiMidity++` as the MIDI synthesizer it needs to make sound. Your keyboard's own sound output can also be used.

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

## Playing together

Linthesia on several devices can share songs and play them together. There's no server and no account: one device hosts, and the others join it. Turn **Network** on in each, with the button at the top right. It then tells others your device's name.

| How | When | Encrypted | Comes back by itself after a drop |
|---|---|---|---|
| **Join**, in the list of devices | Same network (Wi-Fi) | No | Yes |
| **Join by address** (under *Advanced*) | A VPN such as [Tailscale](https://tailscale.com); TCP port 47820 | By the VPN only | Yes |
| **Invite** | Anywhere over the internet | Yes (DTLS) | No, send a new invite |

The first two send everything as plain text and let anyone who can reach the host join, so use them on networks you trust, or over a VPN. Don't open the port to the internet on your router.

### Invites

1. On the host, press **Create invite**. The code is copied: send it by a chat or mail you trust. It starts with `LIN-C:`, or with your own name of up to 4 letters and digits, typed beside *code name* first.
2. The guest copies it, presses **Paste invite**, and sends back the reply (`LIN-D:`), which is copied too.
3. The host copies the reply and presses **Paste reply**.

One invite is for one device. The codes hold your network addresses, so send them only to who you mean to play with. To learn its public address, each side asks a public STUN server (Google's). Some networks don't let two devices reach each other directly, and then an invite can't connect them: there's no relay server.

On Linux and macOS, invites need a library built first. It needs `cmake` and OpenSSL: `libssl-dev` on Linux, and on macOS `make prereqs` installs both.

    $ make datachannel
    $ make build

`make android` builds it by itself.

### While playing

- **Ctrl+N** opens the Network panel with the network on. Pressed again, it closes it, and turns the network off if nobody is connected. It also turns itself off after 30 minutes with nobody connected.
- The Network button is grey when off, blue when on, green when connected, and flashes green while someone takes a break or the song is paused.
- A banner tells when a connection goes quiet, and counts down: 10 seconds, or 25 by invite, before giving up. A phone that switched to another app is given 60 seconds.
- **Taking a break**, in the Network panel, tells the others and allows 5 minutes of silence. It doesn't pause the song, and a locked phone may still be disconnected.
- **Sharing songs and playlists:** with the Network on, the share button on a song, or on a playlist, sends it (with its sheet music, if there is some) to one device, to everyone, or to an address typed under *Or an address*, such as a VPN's (`100.64.0.5`). The devices are those found on the network and those in the session, which includes ones that joined by invite. The other device is asked first, and keeps a playlist's songs in My Music with a playlist of the same name. The other device needs its Network on too.
- **Others one bar late** (Free Play) delays what the others play by a bar, so a slow connection doesn't pull the beat apart.

## Sheet music (optional)

With [MuseScore](https://musescore.org) 4 installed, Linthesia can write songs and recordings as sheet music, and show it while you play (F7). Scores (`.musicxml`, `.mxl`, `.mscz`, `.mscx`) dropped onto the window become songs in My Music. Everything else works without it.

    $ make sheet-music    # snap on Linux, Homebrew on macOS (or install it yourself)

The `musescore` and `musescore3` packages of Ubuntu are too old. For an AppImage, set `LINTHESIA_MUSESCORE` to its whole path, or to nothing to never use MuseScore. Help (the Sheet tab) tells whether it was found.

## Photos of sheet music (optional)

With [homr](https://github.com/liebharc/homr) and MuseScore 4 installed, photos or scans of printed sheet music dropped onto the window become songs in My Music, with the MusicXML beside them to correct in MuseScore. Photos called `name-1.jpg`, `name-2.jpg` and so on become one song. It runs on this computer, takes half a minute or more and 2 GB of memory for each page, and makes mistakes.

    $ make photos            # MuseScore, uv and homr: what's missing of them
    $ make extras-status     # what's there
    $ make extras-check      # whether they still work, such as after an update
    $ make photos-uninstall  # removes homr and its models

It's for Ubuntu and macOS (with Homebrew), as your own user, and skips what's there. Elsewhere, install MuseScore 4 and uv first. The version of homr is the one in `extra/homr.version`.

Set `LINTHESIA_HOMR` to the whole path of homr if it's elsewhere, or to nothing to never use it. Help (the Photos tab) tells whether it was found.

## Recordings of a piano (optional)

Recordings (`.mp3`, `.wav`, `.flac`, `.ogg`) dropped onto the window become songs in My Music, with a track for each hand. The notes are read by [Transkun](https://github.com/Yujia-Yan/Transkun) and the beats by [beat_this](https://github.com/CPJKU/beat_this). It runs on this computer, takes one to three times as long as the recording and 1.5 GB of memory, and makes mistakes. MuseScore isn't needed.

Of songs with other instruments or voices, it makes a piano cover instead, with [AMT-APC](https://github.com/misya11p/amt-apc). You're asked which one it is. The code of AMT-APC is under the MIT license, but its weights, which `make audio` downloads from its authors, come from a model that's CC BY-NC-SA, so covers aren't for commercial use.

    $ make audio            # uv and linthesia-audio (1.2 GB): what's missing of them
    $ make audio-uninstall  # removes linthesia-audio and its models

Recordings can also be made in the game: *Record audio* in My Music records what the computer plays, or a microphone, with whichever of `pw-record`, `parecord`, `ffmpeg` or `arecord` works. It stops by itself 8 seconds after the song ends, and the silence before and after it is cut. It's kept as FLAC if `flac` or `ffmpeg` is there, otherwise as WAV. On a Mac, what the computer plays can only be recorded through a loopback device: `make loopback` installs BlackHole and says how to send the sound to it. *Add from a link* takes the sound of a web page with [yt-dlp](https://github.com/yt-dlp/yt-dlp) and ffmpeg; only use it for what you may download.

    $ make links            # yt-dlp (with uv) and ffmpeg (uses sudo): what's missing of them

A song from sheet music can be matched to a recording of it, a file, one that's recorded, or a link: *Match*, below your songs in My Music, or drop one onto the window again and choose *Match a recording*. Its notes, hands and bars stay, the timing and how loud each note is come from the recording, and notes misread by a semitone or an octave are corrected to what's heard. Run `make audio` again for it.

Any song can get a simpler version, with only the melody in the right hand and a bass note on the beats in the left: *Simpler* below hard songs, *Cover and simpler one* when a recording is read, or drop a song of My Music onto the window again. Others get *Fuller* instead: all of the song, with notes of its chords under the melody and above the bass, and if that isn't a level harder yet, long bass notes broken into eighths. (Not "easier" and "harder", which are how hard songs are.) The recording a song was made of is kept beside it, so a piano cover can be read again as a piano.

Hands that were guessed wrong can be fixed in the song: pause it, press *Hands*, and right click or double click a falling note to give it to the other hand. That's for your songs with a track for each hand. The song as it was is kept hidden beside it, and *Undo all* puts it back.

Run `make audio` again after updating the source. Set `LINTHESIA_AUDIO` to the whole path of linthesia-audio if it's elsewhere, or to nothing to never use it. Help (the Audio tab) tells whether it was found.

## Third-party assets

Linthesia is under the GNU GPL version 2 only (`COPYING`). These parts are not, and are kept apart from the program, as data or as tools it runs:

| What | Where | License |
|---|---|---|
| Roboto font | `graphics/Roboto-Regular.ttf` | Apache 2.0, `graphics/Roboto-LICENSE.txt` |
| Songs | `music/` | Public domain, or shared with their arranger's consent: `music/SOURCES.md` |
| Salamander Grand Piano (optional, `make salamander`) | downloaded | CC BY 3.0, Alexander Holm |
| TinySoundFont and GeneralUser GS (Android sound) | downloaded when building the APK | MIT, and the GeneralUser GS license |
| libdatachannel (invites, optional) | built by `make datachannel` | MPL 2.0 |
| MuseScore, homr, Transkun, beat_this, AMT-APC, yt-dlp, ffmpeg (optional) | installed by `make extras`, run as separate programs | Their own; the AMT-APC weights are CC BY-NC-SA |

## Credits

Maintained at https://github.com/arvin-dt/linthesia, a continuation of the original project at https://github.com/linthesia/linthesia. Thanks to its contributors, and to Nicholas Piegdon, author of Synthesia.
