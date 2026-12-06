"""Verify that the live bar redraws when the private UPower fixture changes."""

import json
import os
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True
from hyprland_live_test import network_span, foreground, hypr, screenshot, wait_for


def main():
    if len(sys.argv) not in (2, 3):
        raise SystemExit("Usage: upower_live_test.py PANEL_BUILD_DIRECTORY [en|ar|he]")
    runtime_dir = os.environ.get("XDG_RUNTIME_DIR")
    if not runtime_dir or runtime_dir != os.environ.get("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR"):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")

    build = Path(sys.argv[1]).resolve()
    locale = sys.argv[2] if len(sys.argv) == 3 else "en"
    if locale not in ("en", "ar", "he"):
        raise SystemExit("Expected en, ar, or he.")
    rtl = locale in ("ar", "he")
    source = Path(__file__).resolve().parents[1]
    configuration = source / "examples/config.lua"
    output = json.loads(hypr("-j", "monitors"))[0]["name"]
    env = {**os.environ, "DBUS_SYSTEM_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"]}
    panel = subprocess.Popen(
        [source.parent / "scripts/run-localized.sh", locale, build / "po",
         build / "plainroot-panel", "--config", configuration], env=env)
    fixture = None

    def power_region():
        image = screenshot(output)
        start, end = network_span(image, rtl)
        left, right = (85, max(85, start - 3)) if rtl else (min(end + 3, image.width - 85), image.width - 85)
        return image.crop((left, 10, right, 26)).tobytes()

    def clock_ready():
        image = screenshot(output)
        left = 48 if rtl else image.width - 93
        return foreground(image.crop((left, 5, left + 45, 31))) >= 20

    def changed(previous, action):
        return wait_for(lambda: (current := power_region()) != previous and current,
                        f"power region did not redraw after {action}")

    try:
        wait_for(lambda: any(layer.get("pid") == panel.pid for layer in
                             json.loads(hypr("-j", "layers"))[output]["levels"]["2"]),
                 "status bar did not map")
        wait_for(clock_ready, "clock did not render")

        unavailable = power_region()
        fixture = subprocess.Popen([build / "plainroot-panel-upower-fixture"],
                                   stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        assert fixture.stdout.readline().strip() == "ready"
        previous = changed(unavailable, "battery discovery")
        for state in ("charge", "unknown", "paused", "empty"):
            fixture.stdin.write(state + "\n")
            fixture.stdin.flush()
            previous = changed(previous, state)

        fixture.stdin.write("remove\n")
        fixture.stdin.flush()
        wait_for(lambda: power_region() == unavailable,
                 "power icons stayed visible on a battery-free device")
        fixture.stdin.close()
        assert fixture.wait(timeout=4) == 0
        fixture = None
        wait_for(lambda: power_region() == unavailable,
                 "the power indicator stayed visible after its service stopped")
        assert panel.poll() is None
        print("Rendered the battery states and hid both power icons when the battery was removed.")
    finally:
        if fixture is not None:
            fixture.stdin.close()
            fixture.wait(timeout=4)
        panel.terminate()
        panel.wait(timeout=5)


if __name__ == "__main__":
    main()
