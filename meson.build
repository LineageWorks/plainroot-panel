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

toolkit_dep = dependency('plainroot-toolkit', version: '>= 0.4.0')
config_dep = dependency('plainroot-config', version: '>= 0.1.0')
i18n_dep = dependency('plainroot-i18n', version: '>= 0.1.0')
core_dep = dependency('plainroot-core', version: '>= 0.3.0')

executable(
  'plainroot-panel',
  [
    'src/main.cpp',
    'src/panel_config.cpp',
    'src/panel_monitor_selection.cpp',
    'src/panel_placement.cpp',
  ],
  dependencies: [toolkit_dep, config_dep, i18n_dep, core_dep],
  install: true,
)

install_data(
  'examples/config.lua',
  install_dir: get_option('datadir') / 'plainroot-panel/examples',
)
install_data(
  'examples/config.lua',
  install_dir: '/etc/plainroot',
  rename: 'panels.lua',
)
