# plainroot-panel

PlainrootDE's top status bar uses one themed Wayland layer surface on each
enabled output and reserves 36 logical units of work area. The local
24-hour clock follows the selected locale. On Hyprland, workspace controls
show nearby workspaces and switch between them, the focused output shows
its visible window title, and the end region shows the main keyboard's
active layout. When UPower is available, the end region also shows battery
level and charge state or AC power. The tray shows active application icons.
Click an icon to activate the application. When more icons are available than
fit, the More button cycles through them. The process keeps running if the
last eligible output is disconnected and creates a bar when it returns.

The panel follows an existing StatusNotifier watcher, or provides one in
a bare session. Tray icons can use application pixmaps, PNG or SVG icon
files, or names in the hicolor and Adwaita fallback themes.

The panel uses plainroot-toolkit for Wayland, Vulkan, and desktop theme
integration. See the desktop status bar roadmap for the upcoming built-in
components.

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

The hotplug probe runs in an isolated nested Hyprland session:

    PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 just debug-session --phone -- \
      python3 plainroot-panel/tests/output_lifecycle.py build/plainroot-panel/plainroot-panel

The live compositor-state probe also requires `grim` and Python Pillow:

    PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 just debug-session --laptop -- \
      python3 plainroot-panel/tests/hyprland_live_test.py build/plainroot-panel

The power rendering probe uses a private UPower fixture with the same tools:

    PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 just debug-session --laptop -- \
      python3 plainroot-panel/tests/upower_live_test.py build/plainroot-panel

The tray probe also uses the editor's virtual pointer client to click the
tray in the isolated session:

    PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 just debug-session --laptop -- \
      python3 plainroot-panel/tests/status_notifier_live_test.py build/plainroot-panel \
      build/plainroot-editor/plainroot-editor-virtual-pointer en

The layer-popup preview uses a compact workspace selector and a tray
overflow menu. The live probes enable the preview for the test panel.
Set the Vulkan driver for the isolated run when reproducing the Mesa
verification:

    VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json \
      PLAINROOT_DEBUG_EXIT_SESSION_ON_APP_EXIT=1 just debug-session --phone -- \
      python3 plainroot-panel/tests/layer_popup_live_test.py build/plainroot-panel \
      build/plainroot-editor/plainroot-editor-virtual-pointer en

The preview remains opt-in because popup teardown on the tested NVIDIA
580.178.04 driver can crash the bar renderer.

## License

This project is licensed under the GNU General Public License, version 3 or any
later version. See LICENSE.
