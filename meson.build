project('linthesia', 'cpp',
  version : '0.8.0',
  meson_version: '>=0.57.0',
  default_options : ['warning_level=3', 'cpp_std=c++14'])

project_name = meson.project_name()
prefix = get_option('prefix')
datadir = get_option('datadir')

common_flags = []

musicdir = datadir / project_name / 'music'
if get_option('musicdir') != ''
  musicdir = get_option('musicdir')
endif
common_flags += [
  '-DMUSICDIR="@0@"'.format(prefix / musicdir)
]

install_subdir('music', install_dir: datadir / project_name )

# Sheet music of the songs above, made with MuseScore by make sheets, or
# fetched by make sheets-fetch. Only there if one of those put it in.
sheetdir = datadir / project_name / 'sheets'
common_flags += [
  '-DSHEETDIR="@0@"'.format(prefix / sheetdir)
]
# Read only so that meson looks again when it changes
if import('fs').is_file('extra/sheets.version')
  import('fs').read('extra/sheets.version')
endif
if import('fs').is_dir('sheets')
  install_subdir('sheets', install_dir: datadir / project_name, exclude_files: ['.sha256'])
endif

graphdir = datadir / project_name / 'graphics'
if get_option('graphdir') != ''
  graphdir = get_option('graphdir')
endif
common_flags += [
  '-DGRAPHDIR="@0@"'.format(prefix / graphdir)
]


# The version of homr that's known to work, and where make can install it
common_flags += [
  '-DHOMR_COMMIT="@0@"'.format(import('fs').read('extra/homr.version').strip()),
  '-DSOURCE_FOLDER="@0@"'.format(meson.current_source_dir()),
]

add_project_arguments(common_flags, language: 'cpp')

i18n = import('i18n')
gettext = project_name

source_root = meson.current_source_dir()
po_dir = source_root / 'po'

subdir('extra')
subdir('graphics')
subdir('po')
subdir('src')
subdir('tests')

# Nothing is installed for Android: the APK is made of it (make android)
if host_machine.system() != 'android'
  import('gnome').post_install(
    # There's no icon theme on macOS, nor its tool without GTK
    gtk_update_icon_cache: host_machine.system() != 'darwin',
  )
endif
