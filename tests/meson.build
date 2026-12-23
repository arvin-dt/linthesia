# Only built by "meson test" (or "make test")

run = find_program('run.sh')

# What make installs, with stand-ins for everything that would. The
# optional programs are only installed on Linux (make sheet-music etc.)
if host_machine.system() == 'linux'
  test('extras', find_program('extras.sh'), args: [files('../extra/extras.sh')], suite: 'game')
endif

# How recordings are put together, without the models
python = find_program('python3', required: false)
if python.found()
  test('audio', python, args: ['-B', files('audio.py'), meson.project_source_root() / 'extra' / 'audio'], suite: 'game')
endif

# The graphics and music of the sources, instead of the installed ones
test_args = [
  '-UGRAPHDIR', '-DGRAPHDIR="@0@"'.format(source_root / 'graphics'),
  '-UMUSICDIR', '-DMUSICDIR="@0@"'.format(source_root / 'music'),
  # Any that was installed would change what the tests see: LINTHESIA_SHEETS
  '-USHEETDIR', '-DSHEETDIR=""',
]

game = static_library('game-for-tests', game_sources, config, commit,
                      cpp_args: test_args,
                      dependencies: dependencies,
                      include_directories: '../src',
                      build_by_default: false)

# Not a test: makes the sheet music that comes with the game (make sheets)
executable('linthesia-sheets', 'make-sheets.cpp', config,
           dependencies: dependencies,
           include_directories: '../src',
           link_with: [game, libmidi],
           build_by_default: false)

# Tests look inside of the game. Not all of them use all of the harness.
test_flags = test_args + ['-fno-access-control', '-Wno-unused-function', '-Wno-unused-variable']

# The ALSA ones only where there's ALSA
names = ['tape', 'versions', 'network', 'session', 'ensemble', 'invite', 'sections', 'library', 'freeplay', 'split', 'streak', 'help', 'sheet']
if host_machine.system() == 'linux'
  names += ['alsa_metronome', 'alsa_input', 'alsa_synths']
endif

foreach name : names
  program = executable('test-' + name, name + '.cpp', config,
                       cpp_args: test_flags,
                       dependencies: dependencies,
                       include_directories: '../src',
                       link_with: [game, libmidi],
                       build_by_default: false)

  # These use real MIDI connections and real time, so nothing else should run
  if name.startswith('alsa')
    test(name, run, args: ['alsa', program], suite: 'alsa', is_parallel: false, timeout: 120)
  elif name == 'tape' or name == 'versions' or name == 'session' or name == 'invite'
    test(name, run, args: ['none', program], suite: 'game')
  else
    foreach size : [['800', '600'], ['1280', '720']]
      # On macOS the clipboard is the one of the system, so two at once would
      # each read what the other copied
      test('@0@ @1@x@2@'.format(name, size[0], size[1]), run,
           args: ['none', program, size], suite: 'game', timeout: 240,
           # network: both sizes would listen on the same ports of the loopback
           is_parallel: name != 'network' and name != 'ensemble' and (name != 'sheet' or host_machine.system() != 'darwin'))
    endforeach
  endif
endforeach
