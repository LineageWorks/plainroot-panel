# lattice-panel

lattice-panel creates an empty layer surface for each configured panel. The
default is one opaque black panel, 36 logical units thick, at the top of every
output. Panels that share an edge stack inward in configuration order and
reserve their space from maximized windows.

The application uses lattice-toolkit for its application loop, Wayland layer
surfaces, and Vulkan rendering. Configuration is loaded through
lattice-config; the panel owns its schema and the toolkit stays independent
of panel settings.

## Configuration

The user config at
$XDG_CONFIG_HOME/lattice-panel/config.lua, or
$HOME/.config/lattice-panel/config.lua when XDG_CONFIG_HOME is unset or
relative, takes precedence over /etc/lattice/panels.lua. If neither exists,
the default black shared panel is used. Pass --config PATH to select a file.
The example is installed at /usr/share/lattice-panel/examples/config.lua and
the staged system config is placed at /etc/lattice/panels.lua.

    return {
      panels = {
        {
          id = "main",
          monitors = "all",
          -- deny_monitors = { "DP-2" },
          anchor = "top",
          background = "#000000",
        },
        {
          id = "external",
          monitors = "DP-1",
          anchor = "start",
          direction = "rtl",
          background = "#18202a",
        },
      },
    }

monitors accepts "all", one exact Wayland monitor name, or a list of exact
monitor names. deny_monitors accepts the same forms and removes matching
outputs after the allow selection; "all" excludes every output for that panel.
For example, monitors = "all" with deny_monitors = { "DP-2" } creates a shared
panel everywhere except DP-2. The optional anchor is "top", "bottom", "start",
or "end" and defaults to "top". Top and bottom create horizontal panels;
start and end create vertical panels. The optional direction is "ltr" or "rtl"
and defaults to "ltr"; it determines which physical edge start and end use.
Multiple panel definitions can target the same monitor and edge; they stack
inward in list order. Each panel requires a unique id, which is also used as
its layer-shell namespace.
Background colors use opaque #RRGGBB hex notation.

## Build and run

From the lattice-desktop development root:

    just build
    just run-panel
    just stage

To select a particular configuration, pass it to the executable:

    ./build/lattice-panel/lattice-panel --config /path/to/config.lua

The staged runner loads .stage/etc/lattice/panels.lua automatically:

    ./scripts/run-staged.sh ./build/lattice-panel/lattice-panel

The compositor must provide the wlr-layer-shell protocol. The panel reports
an error and exits when that capability is unavailable.

## License

This project is licensed under the GNU General Public License, version 3 or any
later version. See LICENSE.
