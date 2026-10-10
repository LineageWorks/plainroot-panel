project(
  'lattice-panel',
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

toolkit_dep = dependency('lattice-toolkit', version: '>= 0.3.0')

executable(
  'lattice-panel',
  'src/main.cpp',
  dependencies: toolkit_dep,
  install: true,
)
