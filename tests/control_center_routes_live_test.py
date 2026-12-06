"""Verify that one Control Center surface serves the panel's indicators."""

import json
import os
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True
from hyprland_live_test import hypr, wait_for


def main():
    if len(sys.argv) != 3:
        raise SystemExit("Usage: control_center_routes_live_test.py PANEL_BUILD LOCALE")
    runtime = os.environ.get("XDG_RUNTIME_DIR")
    if not runtime or runtime != os.environ.get("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR"):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")

    source = Path(__file__).resolve().parents[1]
    build, locale = Path(sys.argv[1]).resolve(), sys.argv[2]
    monitor = json.loads(hypr("-j", "monitors"))[0]
    width, height = monitor["width"], monitor["height"]
    output = monitor["name"]
    rtl = locale.split("_", 1)[0] in ("ar", "he")
    pointer = (Path(os.environ["PLAINROOT_CONSUMERS_BUILD_ROOT"]) /
               "plainroot-editor/plainroot-editor-virtual-pointer")

    def click(distance_from_end, y):
        x = distance_from_end if rtl else width - distance_from_end
        subprocess.run([pointer, str(x), str(y), str(width), str(height)], check=True)

    def layer(name):
        levels = json.loads(hypr("-j", "layers"))[output]["levels"]
        return next((entry for level in levels.values() for entry in level
                     if entry["namespace"] == name and entry["h"] > 0), None)

    def center():
        return layer("org.plainroot.Panel.ControlCenter")

    def backdrop():
        return layer("org.plainroot.Panel.ControlCenterBackdrop")

    def frame(bounds):
        x, y = bounds["x"], bounds["y"]
        geometry = f'{x + 16},{y + 120} {bounds["w"] - 32}x112'
        return subprocess.check_output(["grim", "-s", "1", "-g", geometry, "-"], timeout=4)

    panel = subprocess.Popen([source.parent / "scripts/run-localized.sh", locale,
                              build / "po", build / "plainroot-panel",
                              "--config", source / "examples/config.lua"])
    try:
        hypr("dismissnotify")
        wait_for(lambda: layer("org.plainroot.Panel"), "the panel did not map")
        click(20, 16)
        original = wait_for(center, "the menu did not open Control Center")
        wait_for(backdrop, "Control Center did not map its backdrop")
        previous = frame(original)
        click(74, 16)
        wait_for(lambda: (current := center()) and current["address"] == original["address"]
                 and frame(current) != previous, "clock did not switch the open Control Center")
        click(74, 16)
        wait_for(lambda: not center() and not backdrop(), "the same indicator did not close both surfaces")
        click(20, 16)
        wait_for(center, "the menu could not reopen")
        click(width // 2, height - 4)
        wait_for(lambda: not center() and not backdrop(), "clicking away did not close Control Center")
        click(20, 16)
        wait_for(center, "the menu could not reopen for keyboard dismissal")
        subprocess.run([build / "plainroot-panel-virtual-keyboard", "escape"], check=True)
        wait_for(lambda: not center() and not backdrop(), "Escape did not close Control Center")
        assert panel.poll() is None
        print(f"{locale} {width}×{height}: indicator routing, click-away and Escape passed")
    finally:
        panel.terminate()
        panel.wait(timeout=5)


if __name__ == "__main__":
    main()
