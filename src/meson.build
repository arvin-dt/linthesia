subdir('libmidi')

conf_data = configuration_data()
conf_data.set_quoted('PACKAGE_VERSION', meson.project_version())
conf_data.set_quoted('DESKTOP_URL', get_option('desktop_url'))
config = configure_file(output : 'config.h',
                        configuration : conf_data)

# The commit it's built from, shown in Help: made again at each build, so it
# stays right without setting up again. When there are uncommitted changes, the
# build timestamp is shown instead of "-dirty", so each build is identifiable.
commit = vcs_tag(command : ['sh', '-c',
                            'cd "$1" && hash=$(git describe --always --abbrev=7 --exclude="*" 2>/dev/null || echo unknown); ' +
                            'if git diff --quiet HEAD 2>/dev/null; then echo "$hash"; ' +
                            'else echo "$hash-$(date +%Y%m%d-%H%M)"; fi', '_',
                            meson.project_source_root()],
                 input : 'Commit.h.in',
                 output : 'Commit.h',
                 fallback : 'unknown')

# MIDI: ALSA's sequencer on Linux, CoreMIDI (and its synth) on macOS
if host_machine.system() == 'darwin'
  platform_dependencies = [
    dependency('appleframeworks', modules: ['CoreMIDI', 'AudioToolbox', 'CoreFoundation']),
    # gettext isn't in the C library, as it is with glibc
    meson.get_compiler('cpp').find_library('intl'),
  ]
  platform_sources = files('MidiCommMac.cpp')
elif host_machine.system() == 'android'
  # gettext from proxy-libintl, made by make android with the rest, in
  # the folder its cross file names
  cpp = meson.get_compiler('cpp')
  platform_dependencies = [
    cpp.find_library('intl', dirs: meson.get_external_property('libraries', [])),
    cpp.find_library('log'),
    cpp.find_library('android'),
    # AMidi, Android 10's MIDI in C
    cpp.find_library('amidi'),
    # AAudio, for the built-in synth's low latency
    cpp.find_library('aaudio'),
  ]
  # BuiltInSynth: TinySoundFont's tsf.h, fetched into the cross file's prefix
  platform_sources = files('MidiCommAndroid.cpp', 'AndroidFiles.cpp', 'BuiltInSynth.cpp')
else
  platform_dependencies = [dependency('alsa')]
  platform_sources = files('MidiComm.cpp')
endif

dependencies = platform_dependencies + [
  dependency('glib-2.0'),
  dependency('gio-2.0'),
  dependency('sqlite3'),
  # SDL_RenderGeometry
  dependency('SDL2', version: '>= 2.0.18'),
  dependency('SDL2_ttf'),
  dependency('SDL2_image'),
  dependency('threads')
]

# Invites (Invite.cpp), if extra/datachannel.sh built the library for them:
# for Android it's with the other libraries, made by make android
datachannel = meson.project_source_root() / 'build-datachannel' / 'prefix' / 'lib'
if host_machine.system() == 'android'
  datachannel = meson.get_external_property('libraries', [''])[0]
endif
if ['linux', 'android', 'darwin'].contains(host_machine.system()) and import('fs').is_file(datachannel / 'libdatachannel-static.a')
  cpp = meson.get_compiler('cpp')
  dependencies += declare_dependency(
    compile_args: ['-DHAVE_DATACHANNEL', '-DRTC_STATIC', '-isystem', datachannel / '..' / 'include'],
    dependencies: [
      cpp.find_library('datachannel-static', dirs: datachannel, static: true),
      cpp.find_library('juice-static', dirs: datachannel, static: true),
      cpp.find_library('usrsctp', dirs: datachannel, static: true),
      dependency('openssl'),
    ])
endif

game_sources = files(
  'Appearance.cpp',
  'HitEffects.cpp',
  'Avatar.cpp',
  'Backdrop.cpp',
  'AppearancePanel.cpp',
  'ProfilePanel.cpp',
  'Progress.cpp',
  'ProgressState.cpp',
  'HelpState.cpp',
  'MenuLayout.cpp',
  'CompatibleSystem.cpp',
  'Streak.cpp',
  'StatIcons.cpp',
  'DataPaths.cpp',
  'SystemTheme.cpp',
  'TileIcons.cpp',
  'HomeButton.cpp',
  'Header.cpp',
  'FullscreenButton.cpp',
  'MyMusic.cpp',
  'VolumeSlider.cpp',
  'ProfileSettings.cpp',
  'SectionStore.cpp',
  'TrackStore.cpp',
  'Tape.cpp',
  'Notation.cpp',
  'Playability.cpp',
  'Versions.cpp',
  'HandEdit.cpp',
  'SongFile.cpp',
  'SongTrim.cpp',
  'SongInstrument.cpp',
  'Devices.cpp',
  'Synths.cpp',
  'Network.cpp',
  'NetworkPanel.cpp',
  'Session.cpp',
  'Ensemble.cpp',
  'Invite.cpp',
  'SharePanel.cpp',
  'Learn.cpp',
  'LearnState.cpp',
  'AudioScan.cpp',
  'AudioSources.cpp',
  'PhotoScan.cpp',
  'Uploads.cpp',
  'UploadsState.cpp',
  'LibraryPanels.cpp',
  'LibrarySearch.cpp',
  'Playlists.cpp',
  'FilePicker.cpp',
  'ScoreImport.cpp',
  'SheetMusic.cpp',
  'SheetTracks.cpp',
  'SheetPages.cpp',
  'SheetView.cpp',
  'Metronome.cpp',
  'FreePlayState.cpp',
  'Tga.cpp',
  'SongRemoval.cpp',
  'SongPaths.cpp',
  'SongTile.cpp',
  'TrackTile.cpp',
  'UserSettings.cpp',
  'TextWriter.cpp',
  'PlayingState.cpp',
  'KeyboardDisplay.cpp',
  'KeyArt.cpp',
  'InstrumentIcon.cpp',
  'TrackSelectionState.cpp',
  'GameState.cpp',
  'Keyboard.cpp',
  'Renderer.cpp',
  'Fireworks.cpp',
  'FrameAverage.cpp',
  'StatsState.cpp',
  'LinthesiaError.cpp',
  'SongLibState.cpp',
  'SongSample.cpp',
  'DpmsThread.cpp',
  'FileSelector.cpp',
) + platform_sources

if host_machine.system() == 'android'
  # Loaded by SDL's Java activity, which calls main() in it
  shared_library('main',
                 config,
                 commit,
                 game_sources,
                 'main.cpp',
                 dependencies : dependencies,
                 link_with: libmidi,
                 link_args: ['-Wl,--no-undefined'],
                 install : false)
else
  executable('linthesia',
             config,
             commit,
             game_sources,
             'main.cpp',
             dependencies : dependencies,
             link_with: libmidi,
             install : true)
endif
