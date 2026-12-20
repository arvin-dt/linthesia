subdir('libmidi')

conf_data = configuration_data()
conf_data.set_quoted('PACKAGE_VERSION', meson.project_version())
config = configure_file(output : 'config.h',
                        configuration : conf_data)

# MIDI: ALSA's sequencer on Linux, CoreMIDI (and its synth) on macOS
if host_machine.system() == 'darwin'
  platform_dependencies = [
    dependency('appleframeworks', modules: ['CoreMIDI', 'AudioToolbox', 'CoreFoundation']),
    # gettext isn't in the C library, as it is with glibc
    meson.get_compiler('cpp').find_library('intl'),
  ]
  midi_source = files('MidiCommMac.cpp')
else
  platform_dependencies = [dependency('alsa')]
  midi_source = files('MidiComm.cpp')
endif

dependencies = platform_dependencies + [
  dependency('gl'),
  dependency('giomm-2.4'),
  dependency('sqlite3'),
  dependency('SDL2'),
  dependency('SDL2_ttf'),
  dependency('SDL2_image'),
  dependency('threads')
]

game_sources = files(
  'Appearance.cpp',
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
  'TrackSelectionState.cpp',
  'GameState.cpp',
  'Keyboard.cpp',
  'Renderer.cpp',
  'Fireworks.cpp',
  'FrameAverage.cpp',
  'StatsState.cpp',
  'LinthesiaError.cpp',
  'SongLibState.cpp',
  'DpmsThread.cpp',
  'FileSelector.cpp',
) + midi_source

executable('linthesia',
           config,
           game_sources,
           'main.cpp',
           dependencies : dependencies,
           link_with: libmidi,
           # Where libmidi is installed: macOS doesn't look there by itself, and
           # Linux only does in /usr (make install-user puts it in ~/.local)
           install_rpath: host_machine.system() == 'darwin' or prefix != '/usr' ? prefix / get_option('libdir') : '',
           install : true)
