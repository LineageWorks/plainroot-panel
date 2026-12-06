"""Verify that apps hidden by the tray width remain reachable in a popup."""

import json
import os
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True
from hyprland_live_test import network_span, hypr, screenshot, wait_for
from status_notifier_host_test import next_line
from status_notifier_watcher_test import KDE, property_value


def main():
    if len(sys.argv) not in (4, 5) or (len(sys.argv) == 5 and sys.argv[4] != "--keyboard"):
        raise SystemExit("Usage: tray_overflow_live_test.py PANEL_BUILD POINTER_CLIENT LOCALE [--keyboard]")
    keyboard_only = len(sys.argv) == 5
    if not os.environ.get("XDG_RUNTIME_DIR") or (
        os.environ["XDG_RUNTIME_DIR"] != os.environ.get("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR")
    ):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")

    build, pointer, locale = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), sys.argv[3]
    source = Path(__file__).resolve().parents[1]
    monitor = json.loads(hypr("-j", "monitors"))[0]
    output, width, height = monitor["name"], monitor["width"], monitor["height"]
    rtl = locale in ("ar", "he")
    capacity = 1 if width < 420 else 2 if width < 600 else 3 if width < 1000 else 6
    run_panel = [source.parent / "scripts/run-localized.sh", locale, build / "po",
                 build / "plainroot-panel"]
    trace_path = Path(os.environ["XDG_STATE_HOME"]) / "panel-wayland.log"
    env = {**os.environ, "DBUS_SYSTEM_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"]}
    if os.getenv("PLAINROOT_POPUP_TRACE"):
        env["WAYLAND_DEBUG"] = "client"
    with trace_path.open("w") as stderr:
        panel = subprocess.Popen(
            [*run_panel, "--config", source / "examples/config.lua"],
            stderr=stderr, env=env)
    fixtures = []

    def rendered_icon_centers():
        image = screenshot(output)
        xs = []
        for x in range(width):
            r, g, b = image.getpixel((x, 18))
            if r > 185 and 25 < g < 65 and 55 < b < 100:
                xs.append(x)
        ranges = []
        for x in xs:
            if not ranges or x != ranges[-1][-1] + 1:
                ranges.append([])
            ranges[-1].append(x)
        return [round((line[0] + line[-1]) / 2) for line in ranges if len(line) > 6]

    def has_host():
        try:
            return property_value(KDE, "IsStatusNotifierHostRegistered") == "(<true>,)"
        except subprocess.CalledProcessError:
            return False

    def key(*names):
        subprocess.run([build / "plainroot-panel-virtual-keyboard", *names], check=True)

    try:
        wait_for(has_host, "the panel tray host did not register")
        for _ in range(capacity + 1):
            fixture = subprocess.Popen(
                [build / "plainroot-panel-tray-item-fixture", "kde"],
                stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
            fixtures.append(fixture)
            assert next_line(fixture) == "ready"
        wait_for(lambda: property_value(KDE, "RegisteredStatusNotifierItems").count("/FixtureItem") ==
                 capacity + 1, "the watcher did not enumerate all tray items")
        if capacity > 1:
            centers = wait_for(
                lambda: (xs := rendered_icon_centers()) and len(xs) == capacity - 1 and xs,
                "the tray did not reserve space for its overflow button")
            x = centers[0] - 48 if rtl else centers[-1] + 48
        else:
            def overflow_position():
                image = screenshot(output)
                start, end = network_span(image, rtl)
                x_range = range(end + 3, end + 51) if rtl else range(start - 51, start - 3)
                matching = [x for x in x_range if image.getpixel((x, 18)) != image.getpixel((0, 0))]
                if matching and not rendered_icon_centers():
                    return (matching[0] + matching[-1]) // 2

            x = wait_for(overflow_position, "the compact tray did not render its overflow button")

        def below_bar():
            image = screenshot(output)
            left = max(0, x - 240)
            right = min(image.width, x + 240)
            return image.crop((left, 38, right, 138)).tobytes()

        hypr("dismissnotify")
        baseline = below_bar()
        if keyboard_only:
            before_focus = screenshot(output).crop((0, 0, width, 36)).tobytes()
            subprocess.run([*run_panel, "--focus", output], check=True)
            wait_for(lambda: screenshot(output).crop((0, 0, width, 36)).tobytes() != before_focus,
                     "the bar did not show keyboard focus")
            key("shift-tab", "shift-tab", "shift-tab", "enter")
        else:
            subprocess.run([pointer, str(x), "18", str(width), str(height)], check=True)
        wait_for(lambda: below_bar() != baseline, "tray overflow did not map a popup")
        if keyboard_only:
            key("escape")
            wait_for(lambda: below_bar() == baseline, "Escape did not dismiss the tray popup")
            key("enter")
            wait_for(lambda: below_bar() != baseline,
                     "keyboard focus did not return to the More button")
        key("down", "enter")
        assert next_line(fixtures[-1]).startswith("Activate ")
        wait_for(lambda: below_bar() == baseline, "tray popup remained after selection")
        assert panel.poll() is None
        print(f"{locale}: crowded tray exposed and activated its last item by keyboard.")
    except Exception:
        screenshot(output).save(Path(os.environ["XDG_STATE_HOME"]) / "tray-overflow-failure.png")
        raise
    finally:
        for child in [*reversed(fixtures), panel]:
            if child.poll() is None:
                child.terminate()
                try:
                    child.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    child.kill()
                    child.wait(timeout=5)


if __name__ == "__main__":
    main()
