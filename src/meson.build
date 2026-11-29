subdir('libmidi')

conf_data = configuration_data()
conf_data.set_quoted('PACKAGE_VERSION', meson.project_version())
config = configure_file(output : 'config.h',
                        configuration : conf_data)

dependencies = [
  dependency('alsa'),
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
  'StringTile.cpp',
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
  'Metronome.cpp',
  'FreePlayState.cpp',
  'TitleState.cpp',
  'Tga.cpp',
  'SongTile.cpp',
  'TrackTile.cpp',
  'UserSettings.cpp',
  'TextWriter.cpp',
  'EnumTile.cpp',
  'PlayingState.cpp',
  'KeyboardDisplay.cpp',
  'TrackSelectionState.cpp',
  'GameState.cpp',
  'Keyboard.cpp',
  'MidiComm.cpp',
  'Renderer.cpp',
  'DeviceTile.cpp',
  'Fireworks.cpp',
  'FrameAverage.cpp',
  'StatsState.cpp',
  'LinthesiaError.cpp',
  'SongLibState.cpp',
  'DpmsThread.cpp',
  'FileSelector.cpp',
)

executable('linthesia',
           config,
           game_sources,
           'main.cpp',
           dependencies : dependencies,
           link_with: libmidi,
           install : true)
