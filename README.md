# plainroot-panel

PlainrootDE's top status bar uses one themed Wayland layer surface on each
enabled output. It reserves 32 logical units on standard outputs and 48 on
outputs under 1000 units wide, under 540 units tall, or at least 1800 units
wide. The local
clock follows the selected locale and uses 24-hour time by default. Hyprland
and compositors that expose `ext_workspace_manager_v1` supply nearby workspaces and workspace
switching. On compact outputs, the active workspace opens the workspace menu
when switching is available. Hyprland and compositors that expose
`zwlr_foreign_toplevel_manager_v1` supply the active window title. Hyprland
also supplies the main keyboard's active layout. Each indicator appears as
its data becomes available. The volume button opens the
system menu directly on its Audio tab, with sliders and mute controls for the
default output and input. Scroll vertically over the bar icon to adjust output
volume. With the icon focused, press `+` or `-` for five percentage points and
`m` to toggle mute. These controls use the default input when only input is available. Muting a
device disables its slider until unmuted. The panel follows
default-device changes on PulseAudio-compatible servers, including PipeWire
with `pipewire-pulse`. Volume adjustments range from 0 to 100 percent.
The network indicator after volume shows Ethernet for a wired connection
and Wi-Fi for a wireless connection. With NetworkManager, the Wi-Fi icon
updates with the active access point's signal strength. Its tooltip and the
Network tab show the percentage when available. The indicator follows local
route changes on systems that use systemd-networkd. Click it to open the
Network tab, which shows local IP addresses and a copy button. NetworkManager
also supplies networking and Wi-Fi switches when supported.
When UPower reports a battery, the end region shows its charge and a gauge for
the active power profile. Click the gauge to open the Power profile tab. The
tab is also accessible from the system menu and offers Power saver, Balanced,
or Performance as supported by the system `org.freedesktop.UPower.PowerProfiles`
service. It follows external changes and reports when profiles are unavailable
or performance is limited. The tray shows active application icons.
Click an icon to activate the application. When more icons are available than
fit, the More button opens the overflow menu. The process keeps running if the
last eligible output is disconnected and creates a bar when it returns.
On narrow outputs the tray has one slot.
The workspace selector, notification indicator, clock and system menu stay
reachable. Keyboard layout and power profile remain available in Control Center.

The three-dot menu opens Control Center. The notification bell, audio,
network, power profile, battery, keyboard layout and clock also open their
corresponding section. Activating an open section's indicator again closes
Control Center. The panel uses logical start and end so the shell mirrors
in Arabic and Hebrew.

Session actions and section tabs stay visible while the selected section
scrolls. Narrow portrait outputs use a sheet, tablets and short landscape
outputs can put media and shortcuts alongside the section, and desktop
outputs use a popup anchored to the bar. The widest layouts give media,
shortcuts and the active section separate columns. Use **Media and
shortcuts** to expand these controls in the single-column view.

The media card follows the most recently opened player with media available.
It supports playback, volume and artwork from MPRIS. Use **Widget settings**
to place a separate desktop Player. The shortcut grid opens Appearance,
System Monitor and About. Restart and shutdown use systemd-logind, logout
ends the compositor session, and Lock screen launches `hyprlock`. The
confirmation dialog initially focuses Cancel.

Notifications lists live and retained entries from the existing notification
service. Filter by source or unread state. **Mark all read** clears the
indicator count, and **Clear noncritical notifications** leaves critical
entries visible. Active applications can supply notification actions. Expired
history snapshots contain text and artwork from the original entry.

The Widget settings switches control the running desktop widget host.
Hiding widgets exits edit mode and
disables the Edit mode switch. Starting the editor closes the menu so it can
receive desktop input. The available widget previews below Edit mode place a
widget at the center of the current display and open the editor. When the
Hyprland widget edit workspace is active, **Exit Edit** replaces the
workspace controls and returns to the previous workspace. Compact bars
label the button **Exit**.

**Panel settings** controls the clock format and seconds, the panel theme,
and workspace labels across all outputs. Choose the system theme or a
saved Appearance palette with light and dark variants for the panel. Color mode independently follows
the system or selects the light or dark variant of the panel palette.
Workspace labels can show the ID, the ID with the
name, or the name with the ID as a fallback. The panel saves these settings
in `$XDG_CONFIG_HOME/plainroot/panel.ini` as you change them.

The panel follows an existing StatusNotifier watcher, or provides one in
a bare session. Tray icons can use application pixmaps, PNG or SVG icon
files, or names in the hicolor and Adwaita fallback themes.

Right-click an icon or an entry under More to open the application's
context menu. With keyboard focus on the icon or entry, use Menu or
Shift+F10. Enter opens the menu directly for menu-only items. Use Up and
Down to choose actions, Back to return from a submenu, and Escape to
dismiss the popup.

The panel uses plainroot-toolkit for Wayland, Vulkan, and desktop theme
integration. See the desktop status bar roadmap for design decisions and
verification.

The compositor adapter builds with wayland-protocols 1.39 or later. The
network provider uses `gio-2.0` and the
volume provider builds with `libpulse-mainloop-glib`. The media card discovers
MPRIS players over D-Bus, including host players when a staged session uses the
host Wayland display. Artwork downloads use libcurl 7.85 or later.
The bundled foreign-toplevel protocol XML comes from wlroots 0.20.2
(`d783533489e1f75d6886c2ab5c5960090ef268f8`).

## Configuration

`--config PATH` selects a configuration file. Otherwise the panel looks for
`$XDG_CONFIG_HOME/plainroot/panel/config.lua`, falling back to
`$HOME/.config/plainroot/panel/config.lua` when `XDG_CONFIG_HOME` is unset or
relative, and then to `/etc/plainroot/panels.lua`. With no configuration, all
outputs are enabled.

    return {
      monitors = "all",
      deny_monitors = { "DP-2" },
    }

`monitors` and `deny_monitors` accept `"all"`, an exact Wayland output name,
or a list of names. A disconnected named output can become eligible when it
connects.

Existing `panels` lists still load. The panel applies each entry's inclusion
and exclusion rules and takes the union of the selected outputs. Old
placement, direction, and background values are accepted for migration.
The new bar uses the top edge, locale direction, and the selected desktop
theme. Existing files are left as written.

## Build and run

From the plainroot-desktop development root:

    just build
    just run-panel
    just --set locale ar run-panel
    just stage

To select a particular configuration, pass it to the executable:

    ./build/plainroot-panel/plainroot-panel --config /path/to/config.lua

The staged runner loads .stage/etc/plainroot/panels.lua automatically:

    ./scripts/run-staged.sh ./build/plainroot-panel/plainroot-panel

The compositor must provide the wlr-layer-shell protocol. The panel reports
an error and exits when that capability is unavailable.

## Performance benchmarks

Measure a running panel by PID from the workspace root:

    python3 -B plainroot-panel/tests/panel_performance_live.py --pid PANEL_PID

For a repeatable two-output title workload in a private Hyprland session:

    PLAINROOT_DEBUG_SKIP_WALLPAPERD=1 PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 \
      ./scripts/debug-session.sh --tablet-size 1366x768 --orientation landscape -- \
      python3 -B plainroot-panel/tests/panel_performance_live.py \
      --build build/plainroot-panel --outputs 2 --workload title

Use `--workload idle` for an idle run and `--binary PATH` to compare another
build in the same session. The `tray`, `popup`, and `hotplug` workloads also
record memory after activity stops. Use `--cycles` to sample repeated
workloads in the same process. The runner reports one JSON record per sample
with CPU normalized to one core, per-thread CPU and context switches, and
RSS and PSS in KiB. A separate `--runs 1 --profile PATH` run records Toolkit
layout and rendering diagnostics and counts frames submitted during the sample.

## Keyboard access

Bind `plainroot-panel --focus` to a compositor shortcut. It requests focus
for the bar on the focused output when available. Pass an output name after
`--focus` to target a specific bar.

This Hyprland Lua binding uses Super+Alt+P.

    hl.bind("SUPER + ALT + P", hl.dsp.exec_cmd("plainroot-panel --focus"))

Use Tab and Shift+Tab to move between controls, Enter or Space to activate
one, and Escape to return to the previous app. Inside a popup, Escape first
closes that menu. Activating a workspace or tray application also releases
the bar's keyboard focus.

When the window title is truncated, hover or Tab to it to see the full
title in a wrapped tooltip. Escape dismisses the tooltip and keeps focus
on the title.

The keyboard probe runs the complete entry and exit flow in an isolated
session with a temporary compositor binding:

    PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 just debug-session --phone -- \
      python3 plainroot-panel/tests/keyboard_focus_live_test.py build/plainroot-panel ar

## Live output and menu checks

The widget picker probe uses PyGObject for accessible menu activation and
Pillow for screen captures. It requires the Editor virtual pointer fixture
under `PLAINROOT_CONSUMERS_BUILD_ROOT`. The optional final argument selects
the widget daemon's locale.

    PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 just debug-session \
      --agent-project plainroot-panel --laptop --daemons settingsd -- \
      python3 -B plainroot-panel/tests/widget_picker_live_test.py build/plainroot-panel ar

The Control Center probe checks indicator switching on one surface,
click-away dismissal, and Escape in an isolated session:

    PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 just debug-session --phone -- \
      python3 plainroot-panel/tests/control_center_routes_live_test.py build/plainroot-panel en

The title probe checks hover, keyboard focus, and title changes in the
isolated session. Oversized tooltips get a scroll viewport within the output.

    PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 just debug-session --phone -- \
      python3 plainroot-panel/tests/title_tooltip_live_test.py build/plainroot-panel ar

Use a generated Appearance theme bundle to check live palette selection and
larger text. The probe writes its modified copies only to the isolated
session's data directory and then runs the title probe with the larger theme.

    PLAINROOT_DEBUG_MONITOR_MODE=390x844@60 PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 \
      just debug-session --phone --orientation landscape -- \
      python3 plainroot-panel/tests/theme_live_test.py \
      build/plainroot-panel de /path/to/generated-theme.json

The settings probe checks that long menus stay usable in landscape and that
the panel palette and color mode persist after a restart.

    PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 just debug-session --phone --orientation landscape -- \
      python3 plainroot-panel/tests/panel_settings_live_test.py \
      build/plainroot-panel he /path/to/generated-theme.json

The hotplug probe runs in an isolated nested Hyprland session:

    PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 just debug-session --phone -- \
      python3 plainroot-panel/tests/output_lifecycle.py build/plainroot-panel/plainroot-panel

The live compositor-state probe also requires `grim` and Python Pillow:

    PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 just debug-session --laptop -- \
      python3 plainroot-panel/tests/hyprland_live_test.py build/plainroot-panel

The Labwc probe starts private headless displays on an isolated session
bus. It checks the bar, clock, and tray with compositor state withheld,
workspace switching and title updates with both protocols available, and
keyboard access to the title tooltip with only the title protocol
available. It uses Mesa software Vulkan and runs without UPower.

    VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json MESA_VK_WSI_DEBUG=sw \
      python3 plainroot-panel/tests/compositor_fallback_live_test.py \
      build/plainroot-panel /path/to/labwc

The power rendering probe uses a private UPower fixture with the same tools:

    PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 just debug-session --laptop -- \
      python3 plainroot-panel/tests/upower_live_test.py build/plainroot-panel

The volume probe uses its own PulseAudio server with virtual devices. It
requires `pulseaudio` and `pactl` and runs inside a debug session.

    PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 just debug-session --phone -- \
      python3 plainroot-panel/tests/volume_live_test.py build/plainroot-panel ar

To exercise power profiles inside a private debug session, start
`build/plainroot-panel/plainroot-panel-power-profiles-test --serve` on its
session bus and launch the panel with `DBUS_SYSTEM_BUS_ADDRESS="$DBUS_SESSION_BUS_ADDRESS"`.
The fixture offers all three profiles and switching affects only the fixture.

The network probe checks direct icon entry and tab navigation on an isolated
output. On a machine with a local IP address, add `--check-clipboard` to
verify clipboard transfer to a second Wayland client.

    PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 just debug-session --laptop -- \
      python3 plainroot-panel/tests/network_live_test.py build/plainroot-panel en --check-clipboard

The tray probe also uses the editor's virtual pointer client to click the
tray in the isolated session:

    PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 just debug-session --laptop -- \
      python3 plainroot-panel/tests/status_notifier_live_test.py build/plainroot-panel \
      ../plainroot-desktop-consumers/build/plainroot-editor/plainroot-editor-virtual-pointer en

To exercise a menu-only app hidden under More with the keyboard, run:

    PLAINROOT_DEBUG_MONITOR_MODE=390x844@60 PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 \
      just debug-session --phone -- \
      python3 plainroot-panel/tests/tray_menu_live_test.py build/plainroot-panel ar --overflow

Test the workspace menu and its keyboard and pointer interactions in the
isolated session. The optional scale check changes the nested output's scale
while the menu is open.

    PLAINROOT_POPUP_TEST_SCALE=1.25 PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 \
      just debug-session --phone-size 400x850 -- \
      python3 plainroot-panel/tests/layer_popup_live_test.py build/plainroot-panel \
      ../plainroot-desktop-consumers/build/plainroot-editor/plainroot-editor-virtual-pointer ar

## License

This project is licensed under the GNU General Public License, version 3 or any
later version. See LICENSE.
