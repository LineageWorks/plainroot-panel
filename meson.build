project(
  'plainroot-panel',
  ['c', 'cpp'],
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

toolkit_dep = dependency('plainroot-toolkit', version: '>= 0.22.22')
ui_dep = dependency('plainroot-ui', version: '>= 0.34.9')
config_dep = dependency('plainroot-config', version: '>= 0.1.0')
i18n_dep = dependency('plainroot-i18n', version: '>= 0.1.0')
image_dep = dependency('plainroot-image')
core_dep = dependency('plainroot-core', version: '>= 0.3.0')
plugins_client_dep = dependency('plainroot-plugins-client', version: '>= 0.1.3')
notifications_dep = dependency('plainroot-notifications', version: '>= 0.9.0')
notifications_ui_dep = dependency('plainroot-notifications-ui', version: '>= 0.6.0')
glib_dep = dependency('glib-2.0', version: '>= 2.66')
system_info_dep = dependency('plainroot-system-info', version: '>= 0.1.0')
gio_dep = dependency('gio-2.0', version: '>= 2.66')
media_dep = dependency('plainroot-plugins-media')
pulse_dep = dependency('libpulse-mainloop-glib')
jansson_dep = dependency('jansson')
threads_dep = dependency('threads')
systemd_dep = dependency('libsystemd')
wayland_dep = dependency('wayland-client', version: '>= 1.22')
wayland_protocols_dep = dependency('wayland-protocols', version: '>= 1.39')
wayland_scanner = find_program('wayland-scanner')

protocol_sources = []
protocol_test_headers = []
foreach name, xml : {
  'ext-workspace': wayland_protocols_dep.get_variable('pkgdatadir') /
                   'staging/ext-workspace/ext-workspace-v1.xml',
  'foreign-toplevel': 'protocols/wlr-foreign-toplevel-management-unstable-v1.xml',
}
  protocol_sources += [
    custom_target(name + '-client-header',
      input: xml,
      output: name + '-client-protocol.h',
      command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@']),
    custom_target(name + '-private-code',
      input: xml,
      output: name + '-protocol.c',
      command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@']),
  ]
  protocol_test_headers += custom_target(name + '-server-header',
    input: xml,
    output: name + '-server-protocol.h',
    command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'])
endforeach

configuration_sources = [
  'src/panel_config.cpp',
  'src/panel_monitor_selection.cpp',
]

shell_icons = import('gnome').compile_resources(
  'plainroot-panel-icons', 'artwork/shell-icons.gresource.xml',
  source_dir: 'artwork', c_name: 'plainroot_panel_icons')
install_data('artwork/CREDITS.md',
  install_dir: get_option('datadir') / 'doc' / 'plainroot-panel' / 'artwork')

executable(
  'plainroot-panel',
  configuration_sources,
  protocol_sources,
  shell_icons,
  [
    'src/audio_volume_provider.cpp',
    'src/main.cpp',
    'src/media_card.cpp',
    'src/network_control.cpp',
    'src/network_provider.cpp',
    'src/network_traffic.cpp',
    'src/power_profiles.cpp',
    'src/power_profile_control.cpp',
    'src/compositor_state.cpp',
    'src/dbus_connection.cpp',
    'src/hyprland_provider.cpp',
    'src/notification_list.cpp',
    'src/panel_preferences.cpp',
    'src/panel_session.cpp',
    'src/panel_settings.cpp',
    'src/panel_control.cpp',
    'src/panel_popup.cpp',
    'src/power_indicator.cpp',
    'src/session_actions.cpp',
    'src/session_menu.cpp',
    'src/shell_icons.cpp',
    'src/status_bar_view.cpp',
    'src/status_notifier_watcher.cpp',
    'src/status_notifier_host.cpp',
    'src/tray_icon_lookup.cpp',
    'src/tray_menu.cpp',
    'src/tray_strip.cpp',
    'src/title_tooltip.cpp',
    'src/upower_provider.cpp',
    'src/volume_control.cpp',
    'src/wayland_compositor_provider.cpp',
    'src/widget_settings.cpp',
    'src/workspace_strip.cpp',
  ],
  dependencies: [toolkit_dep, ui_dep, config_dep, i18n_dep, core_dep, image_dep, glib_dep, gio_dep, system_info_dep,
                 jansson_dep, threads_dep, systemd_dep, wayland_dep, pulse_dep, plugins_client_dep,
                 notifications_dep, notifications_ui_dep, media_dep],
  install: true,
)

subdir('po')

configuration_test = executable(
  'plainroot-panel-configuration-test',
  configuration_sources,
  'tests/configuration_test.cpp',
  dependencies: [config_dep],
  include_directories: include_directories('src'),
  build_by_default: get_option('build_tests'),
)
test('Panel configuration and legacy filters', configuration_test,
     args: [meson.current_source_dir() / 'tests/fixtures'])

output_reconciliation_test = executable(
  'plainroot-panel-output-reconciliation-test',
  configuration_sources,
  'tests/output_reconciliation_test.cpp',
  dependencies: [config_dep, toolkit_dep],
  include_directories: include_directories('src'),
  build_by_default: get_option('build_tests'),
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
   'src/workspace_strip.cpp', 'src/power_indicator.cpp', 'src/panel_preferences.cpp',
   'src/network_control.cpp', 'src/network_provider.cpp', 'src/network_traffic.cpp',
   'src/power_profile_control.cpp', 'src/power_profiles.cpp'],
  dependencies: [toolkit_dep, ui_dep, i18n_dep, glib_dep, gio_dep, system_info_dep],
  include_directories: include_directories('src'),
  build_by_default: get_option('build_tests'),
)
test('Panel fixed adaptive regions', status_bar_test)

compositor_state_test = executable(
  'plainroot-panel-compositor-state-test',
  ['tests/compositor_state_test.cpp', 'src/compositor_state.cpp'],
  dependencies: [jansson_dep, plugins_client_dep],
  include_directories: include_directories('src'),
  build_by_default: get_option('build_tests'),
)
test('Panel Hyprland snapshot decoding', compositor_state_test)

hyprland_provider_probe = executable(
  'plainroot-panel-hyprland-provider-probe',
  ['tests/hyprland_provider_probe.cpp', 'src/hyprland_provider.cpp',
   'src/compositor_state.cpp'],
  dependencies: [glib_dep, jansson_dep, threads_dep, plugins_client_dep],
  include_directories: include_directories('src'),
  build_by_default: get_option('build_tests'),
)

python = find_program('python3')
test('Panel Hyprland provider lifecycle', python,
     args: [files('tests/hyprland_provider_test.py'), hyprland_provider_probe])

wayland_compositor_test = executable(
  'plainroot-panel-wayland-compositor-test',
  protocol_sources, protocol_test_headers,
  'tests/wayland_compositor_provider_test.cpp',
  'src/wayland_compositor_provider.cpp',
  dependencies: [glib_dep, wayland_dep, dependency('wayland-server', version: '>= 1.22')],
  include_directories: include_directories('src'),
  build_by_default: get_option('build_tests'),
)
test('Panel Wayland compositor capabilities and lifecycle', wayland_compositor_test)

executable(
  'plainroot-panel-title-window',
  'tests/wayland_title_window.cpp',
  dependencies: [dependency('plainroot-wayland'), wayland_dep],
  build_by_default: get_option('build_tests'),
)

upower_probe = executable(
  'plainroot-panel-upower-probe',
  ['tests/upower_probe.cpp', 'src/upower_provider.cpp', 'src/dbus_connection.cpp'],
  dependencies: [glib_dep, systemd_dep],
  include_directories: include_directories('src'),
  build_by_default: get_option('build_tests'),
)
upower_fixture = executable(
  'plainroot-panel-upower-fixture',
  'tests/upower_fixture.cpp',
  dependencies: [systemd_dep],
  build_by_default: get_option('build_tests'),
)
executable(
  'plainroot-panel-session-action-fixture',
  'tests/session_action_fixture.cpp',
  dependencies: [systemd_dep],
  build_by_default: get_option('build_tests'),
)
dbus_run_session = find_program('dbus-run-session')
profiles_test = executable(
  'plainroot-panel-power-profiles-test',
  ['tests/power_profiles_test.cpp', 'src/power_profiles.cpp'],
  dependencies: [gio_dep],
  include_directories: include_directories('src'),
  build_by_default: get_option('build_tests'),
)
test('Panel power profile selection and service lifecycle', dbus_run_session,
     args: ['--', profiles_test])

network_test = executable(
  'plainroot-panel-network-test',
  ['tests/network_provider_test.cpp', 'src/network_provider.cpp'],
  dependencies: [gio_dep],
  include_directories: include_directories('src'),
  build_by_default: get_option('build_tests'),
)
test('Panel network controls and service lifecycle', dbus_run_session,
     args: ['--', network_test], env: ['G_NETWORK_MONITOR=base'])

dbus_connection_test = executable(
  'plainroot-panel-dbus-connection-test',
  ['tests/dbus_connection_test.cpp', 'src/dbus_connection.cpp'],
  dependencies: [glib_dep, systemd_dep],
  include_directories: include_directories('src'),
  build_by_default: get_option('build_tests'),
)
test('Panel idle D-Bus connection', dbus_run_session,
     args: ['--', dbus_connection_test], timeout: 10)

test('Panel UPower service lifecycle', dbus_run_session,
     args: ['--', python.full_path(), files('tests/upower_provider_test.py'),
            upower_probe, upower_fixture])

status_notifier_probe = executable(
  'plainroot-panel-status-notifier-watcher-probe',
  ['tests/status_notifier_watcher_probe.cpp', 'src/status_notifier_watcher.cpp',
   'src/dbus_connection.cpp'],
  dependencies: [glib_dep, systemd_dep],
  include_directories: include_directories('src'),
  build_by_default: get_option('build_tests'),
)
status_notifier_fixture = executable(
  'plainroot-panel-status-notifier-fixture',
  'tests/status_notifier_fixture.cpp',
  dependencies: [systemd_dep],
  build_by_default: get_option('build_tests'),
)
test('Panel StatusNotifier watcher fallback', dbus_run_session,
     args: ['--', python.full_path(), files('tests/status_notifier_watcher_test.py'),
            status_notifier_probe, status_notifier_fixture])

tray_item_fixture = executable(
  'plainroot-panel-tray-item-fixture',
  'tests/tray_item_fixture.cpp',
  dependencies: [systemd_dep],
  build_by_default: get_option('build_tests'),
)
status_notifier_host_probe = executable(
  'plainroot-panel-status-notifier-host-probe',
  ['tests/status_notifier_host_probe.cpp', 'src/status_notifier_host.cpp',
   'src/dbus_connection.cpp', 'src/tray_icon_lookup.cpp', 'src/tray_menu.cpp'],
  dependencies: [glib_dep, systemd_dep, image_dep],
  include_directories: include_directories('src'),
  build_by_default: get_option('build_tests'),
)
test('Panel StatusNotifier host lifecycle', dbus_run_session,
     args: ['--', python.full_path(), '-B', files('tests/status_notifier_host_test.py'),
            status_notifier_probe, status_notifier_host_probe, tray_item_fixture])

executable(
  'plainroot-panel-virtual-keyboard',
  'tests/virtual_keyboard.cpp',
  dependencies: [wayland_dep, dependency('xkbcommon')],
  build_by_default: get_option('build_tests'),
)
