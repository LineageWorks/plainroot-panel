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

toolkit_dep = dependency('plainroot-toolkit', version: '>= 0.22.11')
ui_dep = dependency('plainroot-ui', version: '>= 0.34.5')
config_dep = dependency('plainroot-config', version: '>= 0.1.0')
i18n_dep = dependency('plainroot-i18n', version: '>= 0.1.0')
image_dep = dependency('plainroot-image')
core_dep = dependency('plainroot-core', version: '>= 0.3.0')
glib_dep = dependency('glib-2.0', version: '>= 2.66')
jansson_dep = dependency('jansson')
threads_dep = dependency('threads')
systemd_dep = dependency('libsystemd')

configuration_sources = [
  'src/panel_config.cpp',
  'src/panel_monitor_selection.cpp',
]

executable(
  'plainroot-panel',
  configuration_sources,
  [
    'src/main.cpp',
    'src/compositor_state.cpp',
    'src/dbus_connection.cpp',
    'src/hyprland_provider.cpp',
    'src/panel_session.cpp',
    'src/panel_control.cpp',
    'src/panel_popup.cpp',
    'src/power_indicator.cpp',
    'src/status_bar_view.cpp',
    'src/status_notifier_watcher.cpp',
    'src/status_notifier_host.cpp',
    'src/tray_icon_lookup.cpp',
    'src/tray_menu.cpp',
    'src/tray_strip.cpp',
    'src/title_tooltip.cpp',
    'src/upower_provider.cpp',
    'src/workspace_strip.cpp',
  ],
  dependencies: [toolkit_dep, ui_dep, config_dep, i18n_dep, core_dep, image_dep, glib_dep,
                 jansson_dep, threads_dep, systemd_dep],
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

output_reconciliation_test = executable(
  'plainroot-panel-output-reconciliation-test',
  configuration_sources,
  'tests/output_reconciliation_test.cpp',
  dependencies: [config_dep, toolkit_dep],
  include_directories: include_directories('src'),
)
test('Panel output reconciliation', output_reconciliation_test,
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

status_bar_test = executable(
  'plainroot-panel-status-bar-test',
  ['tests/status_bar_view_test.cpp', 'src/status_bar_view.cpp',
   'src/workspace_strip.cpp', 'src/power_indicator.cpp'],
  dependencies: [toolkit_dep, ui_dep, i18n_dep],
  include_directories: include_directories('src'),
)
test('Panel fixed adaptive regions', status_bar_test)

compositor_state_test = executable(
  'plainroot-panel-compositor-state-test',
  ['tests/compositor_state_test.cpp', 'src/compositor_state.cpp'],
  dependencies: [jansson_dep],
  include_directories: include_directories('src'),
)
test('Panel Hyprland snapshot decoding', compositor_state_test)

hyprland_provider_probe = executable(
  'plainroot-panel-hyprland-provider-probe',
  ['tests/hyprland_provider_probe.cpp', 'src/hyprland_provider.cpp',
   'src/compositor_state.cpp'],
  dependencies: [glib_dep, jansson_dep, threads_dep],
  include_directories: include_directories('src'),
)

python = find_program('python3')
test('Panel Hyprland provider lifecycle', python,
     args: [files('tests/hyprland_provider_test.py'), hyprland_provider_probe])

executable(
  'plainroot-panel-title-window',
  'tests/wayland_title_window.cpp',
  dependencies: [dependency('plainroot-wayland'), dependency('wayland-client')],
)

upower_probe = executable(
  'plainroot-panel-upower-probe',
  ['tests/upower_probe.cpp', 'src/upower_provider.cpp', 'src/dbus_connection.cpp'],
  dependencies: [glib_dep, systemd_dep],
  include_directories: include_directories('src'),
)
upower_fixture = executable(
  'plainroot-panel-upower-fixture',
  'tests/upower_fixture.cpp',
  dependencies: [systemd_dep],
)
dbus_run_session = find_program('dbus-run-session')
test('Panel UPower service lifecycle', dbus_run_session,
     args: ['--', python.full_path(), files('tests/upower_provider_test.py'),
            upower_probe, upower_fixture])

status_notifier_probe = executable(
  'plainroot-panel-status-notifier-watcher-probe',
  ['tests/status_notifier_watcher_probe.cpp', 'src/status_notifier_watcher.cpp',
   'src/dbus_connection.cpp'],
  dependencies: [glib_dep, systemd_dep],
  include_directories: include_directories('src'),
)
status_notifier_fixture = executable(
  'plainroot-panel-status-notifier-fixture',
  'tests/status_notifier_fixture.cpp',
  dependencies: [systemd_dep],
)
test('Panel StatusNotifier watcher fallback', dbus_run_session,
     args: ['--', python.full_path(), files('tests/status_notifier_watcher_test.py'),
            status_notifier_probe, status_notifier_fixture])

tray_item_fixture = executable(
  'plainroot-panel-tray-item-fixture',
  'tests/tray_item_fixture.cpp',
  dependencies: [systemd_dep],
)
status_notifier_host_probe = executable(
  'plainroot-panel-status-notifier-host-probe',
  ['tests/status_notifier_host_probe.cpp', 'src/status_notifier_host.cpp',
   'src/dbus_connection.cpp', 'src/tray_icon_lookup.cpp', 'src/tray_menu.cpp'],
  dependencies: [glib_dep, systemd_dep, image_dep],
  include_directories: include_directories('src'),
)
test('Panel StatusNotifier host lifecycle', dbus_run_session,
     args: ['--', python.full_path(), '-B', files('tests/status_notifier_host_test.py'),
            status_notifier_probe, status_notifier_host_probe, tray_item_fixture])

executable(
  'plainroot-panel-virtual-keyboard',
  'tests/virtual_keyboard.cpp',
  dependencies: [dependency('wayland-client'), dependency('xkbcommon')],
)
