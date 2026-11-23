"""Exercise the panel palette override and contained option menus on Hyprland."""

from copy import deepcopy
import json
import os
from pathlib import Path
import subprocess
import sys

from hyprland_live_test import hypr, screenshot, wait_for
from theme_live_test import SURFACE_ROLE, select


def main():
    if len(sys.argv) != 4:
        raise SystemExit("Usage: panel_settings_live_test.py PANEL_BUILD LOCALE GENERATED_THEME_JSON")
    runtime = os.environ.get("XDG_RUNTIME_DIR")
    if not runtime or runtime != os.environ.get("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR"):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")

    build, locale = Path(sys.argv[1]).resolve(), sys.argv[2]
    source = Path(__file__).resolve().parents[1]
    output = json.loads(hypr("-j", "monitors"))[0]["name"]
    template = json.loads(Path(sys.argv[3]).read_text())
    themes = Path(os.environ["XDG_DATA_HOME"]) / "plainroot/appearance/themes"
    themes.mkdir(parents=True, exist_ok=True)
    preferences = Path(os.environ["XDG_CONFIG_HOME"]) / "plainroot/panel.ini"
    env = {**os.environ, "DBUS_SYSTEM_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"],
           "PULSE_SERVER": f"unix:{runtime}/unavailable-pulse"}
    run_panel = [source.parent / "scripts/run-localized.sh", locale, build / "po",
                 build / "plainroot-panel"]

    def theme(name, label, light, dark):
        bundle = deepcopy(template)
        bundle.update(id=name, label=f"{label} · Light", variant="light")
        for key, surface in (("ui_theme", light), ("ui_theme_light", light), ("ui_theme_dark", dark)):
            bundle[key]["colors"][SURFACE_ROLE] = [*(component / 255 for component in surface), 1]
        (themes / f"{name}.json").write_text(json.dumps(bundle), encoding="utf-8")

    desktop = "generated:test-desktop"
    alternative = "generated:test-alternative"
    panel_id = "generated:test-panel"
    desktop_light = (236, 232, 221)
    alternative_light = (240, 212, 217)
    panel_light = (206, 231, 243)
    panel_dark = (27, 44, 57)
    theme(desktop, "Desktop palette", desktop_light, (48, 38, 34))
    theme(alternative, "Other desktop palette", alternative_light, (56, 31, 42))
    for index in range(18):
        theme(f"generated:test-sample-{index:02}", f"Sample {index:02}", panel_light, panel_dark)
    theme(panel_id, "Z Panel palette", panel_light, panel_dark)
    select("ColorScheme", "prefer-light")
    select("ActiveTheme", desktop)

    def key(*keys):
        subprocess.run([build / "plainroot-panel-virtual-keyboard", *keys], check=True)

    def wait_for_color(expected):
        def matches():
            image = screenshot(output)
            return max(abs(a - b) for a, b in zip(image.getpixel((image.width // 2, 0)), expected)) <= 3
        wait_for(matches, f"the panel did not render surface color {expected}")

    def start_panel():
        return subprocess.Popen([*run_panel, "--config", source / "examples/config.lua"], env=env)

    def open_settings():
        def menu_pixels():
            image = screenshot(output)
            return image.crop((0, 42, image.width, min(image.height, 310))).tobytes()

        closed = menu_pixels()
        subprocess.run([*run_panel, "--focus", output], env=env, check=True)
        key("shift-tab", "enter")
        opened = wait_for(lambda: (pixels := menu_pixels()) != closed and pixels,
                          "the system menu did not open")
        direction = "left" if locale in ("ar", "he") else "right"
        key(*(["tab"] * 7), direction, direction)
        wait_for(lambda: menu_pixels() != opened, "the settings tab did not open")

    def saved(text):
        return preferences.is_file() and text in preferences.read_text()

    panel = start_panel()
    try:
        hypr("dismissnotify")
        wait_for_color(desktop_light)
        open_settings()
        # End scrolls the long palette list to the final option inside the popup.
        key("tab", "tab", "tab", "enter", "end", "enter")
        wait_for(lambda: saved(f"ThemeId={panel_id}"), "the panel palette did not persist")
        wait_for_color(panel_light)

        key("tab", "enter", "end", "enter")
        wait_for(lambda: saved("Theme=2"), "dark mode did not persist")
        wait_for_color(panel_dark)
        select("ActiveTheme", alternative)
        key("tab", "enter", "end", "enter")
        wait_for(lambda: saved("WorkspaceDisplay=2"), "the bottom workspace menu did not select")
        wait_for_color(panel_dark)

        key("shift-tab", "enter", "down", "enter")
        wait_for(lambda: saved("Theme=1"), "light mode did not persist")
        wait_for_color(panel_light)

        panel.terminate()
        panel.wait(timeout=5)
        panel = start_panel()
        wait_for_color(panel_light)
        open_settings()
        key("tab", "tab", "tab", "enter", "enter")
        wait_for(lambda: saved("ThemeId=\n"), "the panel did not return to the desktop palette")
        wait_for_color(alternative_light)
        print(f"{locale}: long option menu, panel-only palette, color mode, and restart passed.")
    except Exception:
        screenshot(output).save(Path(os.environ["XDG_STATE_HOME"]) / "panel-settings-failure.png")
        raise
    finally:
        if panel.poll() is None:
            panel.terminate()
        panel.wait(timeout=5)


if __name__ == "__main__":
    main()
