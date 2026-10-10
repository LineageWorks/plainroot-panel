# lattice-panel

`lattice-panel` is the first panel process for LatticeDesktop. It creates an
opaque black layer surface at the top of every output available when it
starts. Each panel is 36 logical units tall and reserves that space from
maximized windows. The initial panel is intentionally empty.

The application uses `lattice-toolkit` for its application loop, Wayland layer
surfaces, and Vulkan rendering. Positioning, per-output options, configuration,
and panel widgets will be added in later steps.

## Build and run

From the `lattice-desktop` development root:

```sh
just build
just run-panel
```

The compositor must provide the `wlr-layer-shell` protocol. The panel reports
an error and exits when that capability is unavailable.

## License

This project is licensed under the GNU General Public License, version 3 or any
later version. See [LICENSE](LICENSE).
