project(
  'plainroot-panel',
  'cpp',
  version: '0.1.0',
  license: 'GPL-3.0-or-later',
  license_files: ['LICENSE'],
  meson_version: '>= 1.3.0',
  default_options: [
    'warning_level=3',
    'cpp_std=c++23',
    'default_library=shared',
  ],
)

toolkit_dep = dependency('plainroot-toolkit', version: '>= 0.22.4')
config_dep = dependency('plainroot-config', version: '>= 0.1.0')
i18n_dep = dependency('plainroot-i18n', version: '>= 0.1.0')
core_dep = dependency('plainroot-core', version: '>= 0.3.0')
glib_dep = dependency('glib-2.0', version: '>= 2.66')

configuration_sources = [
  'src/panel_config.cpp',
  'src/panel_monitor_selection.cpp',
]

executable(
  'plainroot-panel',
  configuration_sources,
  [
    'src/main.cpp',
    'src/panel_session.cpp',
  ],
  dependencies: [toolkit_dep, config_dep, i18n_dep, core_dep, glib_dep],
  install: true,
)

subdir('po')

configuration_test = executable(
  'plainroot-panel-configuration-test',
  configuration_sources,
  'tests/configuration_test.cpp',
  dependencies: [config_dep],
  include_directories: include_directories('src'),
)
test('Panel configuration and legacy filters', configuration_test,
     args: [meson.current_source_dir() / 'tests/fixtures'])

install_data(
  'examples/config.lua',
  install_dir: get_option('datadir') / 'plainroot-panel/examples',
)
install_data(
  'examples/config.lua',
  install_dir: '/etc/plainroot',
  rename: 'panels.lua',
)
