"""Verify tray pixels and activation in an isolated Hyprland session."""

import json
import os
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True
from hyprland_live_test import hypr, screenshot, wait_for
from status_notifier_host_test import command, next_line
from status_notifier_watcher_test import KDE, property_value


def main():
    if len(sys.argv) != 4:
        raise SystemExit("Usage: status_notifier_live_test.py PANEL_BUILD POINTER_CLIENT LOCALE")
    if not os.environ.get("XDG_RUNTIME_DIR") or (
        os.environ["XDG_RUNTIME_DIR"] != os.environ.get("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR")
    ):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")

    build, pointer, locale = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), sys.argv[3]
    source = Path(__file__).resolve().parents[1]
    output = json.loads(hypr("-j", "monitors"))[0]["name"]
    panel = subprocess.Popen(
        [source.parent / "scripts/run-localized.sh", locale, build / "po",
         build / "plainroot-panel", "--config", source / "examples/config.lua"])
    fixture = None

    def matching_pixels(predicate):
        image = screenshot(output)
        points = [(x, y) for y in range(36) for x in range(image.width)
                  if predicate(*image.getpixel((x, y)))]
        return image.size, points

    def red(r, g, b):
        return r > 185 and 25 < g < 65 and 55 < b < 100

    def blue(r, g, b):
        return b > 150 and b > r + 75 and b > g + 55

    try:
        def registered():
            try:
                return property_value(KDE, "IsStatusNotifierHostRegistered") == "(<true>,)"
            except subprocess.CalledProcessError:
                return False

        wait_for(registered, "the live panel did not register with the watcher")
        fixture = subprocess.Popen(
            [build / "plainroot-panel-tray-item-fixture", "kde"], stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, bufsize=0)
        assert next_line(fixture) == "ready"
        size, points = wait_for(
            lambda: (sample := matching_pixels(red))[1] and sample,
            "registered red icon did not render")
        x = round(sum(point[0] for point in points) / len(points))
        y = round(sum(point[1] for point in points) / len(points))
        assert (x < size[0] / 2) == (locale in ("ar", "he")), (x, size)
        subprocess.run([pointer, str(x), str(y), *map(str, size)], check=True)
        action, anchor_x, anchor_y = next_line(fixture).split()
        assert action == "Activate" and abs(int(anchor_x) - x) <= 1
        assert 24 <= int(anchor_y) <= 36

        command(fixture, "blue")
        wait_for(lambda: matching_pixels(blue)[1], "changed blue icon did not render")
        fixture.stdin.close()
        assert fixture.wait(timeout=4) == 0
        wait_for(lambda: not matching_pixels(blue)[1],
                 "disconnected item remained visible")
        assert panel.poll() is None
        print(f"{locale}: tray rendered, activated, changed color, and cleared on exit.")
    except Exception:
        image = screenshot(output)
        image.crop((0, 0, image.width, 36)).save(
            Path(os.environ["XDG_STATE_HOME"]) / "tray-failure.png")
        raise
    finally:
        if fixture is not None and fixture.poll() is None:
            fixture.terminate()
            fixture.wait(timeout=4)
        panel.terminate()
        panel.wait(timeout=5)


if __name__ == "__main__":
    main()
