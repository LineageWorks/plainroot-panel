"""Verify Settingsd theme selection and enlarged text in the rendered panel."""

import copy
import json
import os
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True
from hyprland_live_test import hypr, screenshot, wait_for

SURFACE_ROLE = 25  # PLAINROOT_UI_COLOR_SURFACE_V3 in the theme bundle palette.


def select(property_name, value):
    subprocess.run([
        "gdbus", "call", "--session", "--dest", "org.plainroot.Settingsd",
        "--object-path", "/org/plainroot/Settingsd", "--method",
        "org.freedesktop.DBus.Properties.Set", "org.plainroot.Settingsd",
        property_name, f"<'{value}'>",
    ], check=True, capture_output=True)


def main():
    if len(sys.argv) != 4:
        raise SystemExit("Usage: theme_live_test.py PANEL_BUILD LOCALE GENERATED_THEME_JSON")
    runtime = os.getenv("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR")
    if not runtime or runtime != os.getenv("XDG_RUNTIME_DIR"):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")

    build, locale = Path(sys.argv[1]).resolve(), sys.argv[2]
    template = json.loads(Path(sys.argv[3]).read_text())
    source = Path(__file__).resolve().parents[1]
    theme_dir = Path(os.environ["XDG_DATA_HOME"]) / "plainroot/appearance/themes"
    theme_dir.mkdir(parents=True, exist_ok=True)
    normal_surface = (241, 229, 205)
    large_light = (211, 234, 246)
    large_dark = (26, 40, 56)

    def write_theme(name, font_size, light, dark):
        bundle = copy.deepcopy(template)
        bundle["id"] = name
        for key, surface in (("ui_theme", light), ("ui_theme_light", light),
                             ("ui_theme_dark", dark)):
            bundle[key]["font_size"] = font_size
            bundle[key]["colors"][SURFACE_ROLE] = [*(component / 255 for component in surface), 1]
        (theme_dir / f"{name}.json").write_text(json.dumps(bundle), encoding="utf-8")

    normal = "generated:panel-live-theme-normal"
    enlarged = "generated:panel-live-theme-enlarged"
    write_theme(normal, 14, normal_surface, large_dark)
    write_theme(enlarged, 22, large_light, large_dark)
    select("ColorScheme", "prefer-light")
    select("ActiveTheme", normal)

    monitor = json.loads(hypr("-j", "monitors"))[0]
    output = monitor["name"]
    rtl = locale in ("ar", "he")
    env = {**os.environ, "DBUS_SYSTEM_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"]}
    panel = subprocess.Popen([
        source.parent / "scripts/run-localized.sh", locale, build / "po",
        build / "plainroot-panel", "--config", source / "examples/config.lua",
    ], env=env)

    def bar():
        levels = json.loads(hypr("-j", "layers"))[output]["levels"]
        return next((layer for layer in levels["2"] if layer["pid"] == panel.pid and
                     layer["namespace"] == "org.plainroot.Panel"), None)

    def clock_bounds(surface):
        image = screenshot(output)
        background = image.getpixel((image.width // 2, 0))
        if max(abs(a - b) for a, b in zip(background, surface)) > 3:
            return None
        left = 52 if rtl else image.width - 92
        rows = [y for y in range(36) if any(
            max(abs(a - b) for a, b in zip(image.getpixel((x, y)), background)) > 48
            for x in range(left, left + 40))]
        return (min(rows), max(rows)) if rows else None

    try:
        hypr("dismissnotify")
        initial = wait_for(bar, "the status bar did not map")
        normal_top, normal_bottom = wait_for(lambda: clock_bounds(normal_surface),
                                             "the selected startup theme was not rendered")
        select("ActiveTheme", enlarged)
        large_top, large_bottom = wait_for(lambda: clock_bounds(large_light),
                                           "the running bar did not pick up the enlarged theme")
        assert large_bottom > large_top and large_bottom - large_top > normal_bottom - normal_top, (
            f"clock glyph bounds stayed at {normal_top}:{normal_bottom} "
            f"after selecting enlarged text ({large_top}:{large_bottom})"
        )
        assert 0 < large_top < large_bottom < 35, "enlarged clock is clipped"
        select("ColorScheme", "prefer-dark")
        dark_top, dark_bottom = wait_for(lambda: clock_bounds(large_dark),
                                         "the running bar did not select the theme's dark palette")
        assert abs((dark_bottom - dark_top) - (large_bottom - large_top)) <= 2
        assert bar()["address"] == initial["address"]
        assert json.loads(hypr("-j", "monitors"))[0]["reserved"] == [0, 36, 0, 0]
        assert panel.poll() is None
        print(f"{locale}: loaded the selected theme, applied a larger clock "
              f"({normal_bottom - normal_top + 1}px to {large_bottom - large_top + 1}px), "
              "and switched to its dark palette while the bar stayed mapped.")
    except Exception:
        screenshot(output).save(Path(os.environ["XDG_STATE_HOME"]) / "panel-theme-failure.png")
        raise
    finally:
        if panel.poll() is None:
            panel.terminate()
            panel.wait(timeout=5)

    # The title interaction probe starts a fresh panel with the enlarged theme
    # still selected in Settingsd.
    subprocess.run([sys.executable, source / "tests/title_tooltip_live_test.py", build, locale],
                   check=True, env=env)


if __name__ == "__main__":
    main()
