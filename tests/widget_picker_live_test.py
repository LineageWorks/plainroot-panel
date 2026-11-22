"""Place a clock through the panel and drag it using the real widget editor."""

import json
import os
from pathlib import Path
import socket
import subprocess
import sys

from hyprland_live_test import hypr, screenshot, wait_for


def main():
    if len(sys.argv) != 2:
        raise SystemExit("Usage: widget_picker_live_test.py PANEL_BUILD")
    runtime = os.environ.get("XDG_RUNTIME_DIR")
    if not runtime or runtime != os.environ.get("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR"):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")

    build = Path(sys.argv[1]).resolve()
    source = Path(__file__).resolve().parents[1]
    output = json.loads(hypr("-j", "monitors"))[0]["name"]
    width, height = screenshot(output).size
    pointer = build.parent / "plainroot-editor/plainroot-editor-virtual-pointer"
    configuration = Path(runtime) / "picker-test-layout.json"
    configuration.write_text('{"version":1,"widgets":[]}')
    env = {**os.environ, "DBUS_SYSTEM_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"],
           "PULSE_SERVER": f"unix:{runtime}/no-pulse"}

    def widgets():
        return json.loads(configuration.read_text())["widgets"]

    def widget_layers():
        levels = json.loads(hypr("-j", "layers"))[output]["levels"]
        return [item["namespace"] for item in levels["1"]]

    def call(method, *arguments, check=True):
        return subprocess.run(["gdbus", "call", "--session", "--dest", "org.plainroot.Plugins",
                               "--object-path", "/org/plainroot/Plugins", "--method",
                               f"org.plainroot.Plugins1.{method}", *arguments],
                              check=check, capture_output=True, text=True).stdout.strip()

    def click(x, y):
        subprocess.run([pointer, str(x), str(y), str(width), str(height)], check=True)

    def menu_pixels():
        return screenshot(output).crop((width - 350, 282, width - 24, 470)).tobytes()

    def drag_clock():
        path = Path(runtime) / "picker-test-pointer"
        center_x, center_y = width // 2, height // 2
        with subprocess.Popen([pointer, "--serve", path], stdin=subprocess.DEVNULL) as server:
            try:
                wait_for(path.exists, "virtual pointer server did not start")
                with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as connection:
                    connection.settimeout(5)
                    connection.connect(str(path))
                    connection.sendall(
                        f"drag {center_x} {center_y} {center_x + 48} {center_y + 12} {width} {height}\n"
                        .encode())
                    assert connection.recv(256).startswith(b"ok")
            finally:
                server.terminate()

    with subprocess.Popen([build.parent / "plainroot-plugins/plainroot-pluginsd",
                           "--run", "--config", configuration], env=env) as daemon, \
         subprocess.Popen([source.parent / "scripts/run-localized.sh", "en", build / "po",
                           build / "plainroot-panel", "--config", source / "examples/config.lua"],
                          env=env) as panel:
        try:
            hypr("dismissnotify")
            wait_for(lambda: call("GetWidgetTypes", check=False) == "(uint32 7,)",
                     "widget catalog did not become available")
            wait_for(lambda: any(item["namespace"] == "org.plainroot.Panel" for item in
                                 json.loads(hypr("-j", "layers"))[output]["levels"]["2"]),
                     "the panel did not map")
            call("SetWidgetsEnabled", "false")
            desktop = menu_pixels()
            click(width - 26, 18)
            wait_for(lambda: menu_pixels() != desktop, "the system menu did not appear")
            notifications = menu_pixels()
            click(width - 106, 257)
            wait_for(lambda: menu_pixels() != notifications, "the widget settings tab did not appear")
            click(width - 185, 444)
            wait_for(lambda: len(widgets()) == 1, "Clock was not placed from its preview")
            first = widgets()[0]
            assert first["output"] == output and first["id"] == "clock", first
            bounds = first["bounds_percent"]
            assert abs(bounds["x"] + bounds["width"] / 2 - 50) <= 100 / width, bounds
            assert abs(bounds["y"] + bounds["height"] / 2 - 50) <= 100 / height, bounds
            editor = "org.plainroot.Plugins.edit-mode"
            clock = "org.plainroot.Plugins.clock"

            def editor_above_clock():
                stacking = widget_layers()
                return clock in stacking and editor in stacking and stacking.index(clock) < stacking.index(editor)

            wait_for(editor_above_clock, "the widget editor did not map above the centered clock")
            assert call("GetEditMode") == "(true,)"
            drag_clock()
            wait_for(lambda: widgets()[0]["bounds_percent"]["x"] > bounds["x"],
                     "dragging the centered clock did not save its new position")
            before = configuration.read_bytes()
            assert call("AddWidget", "1", "missing-output", check=False) == ""
            assert configuration.read_bytes() == before
            assert call("GetEditMode") == "(true,)"
            call("AddWidget", "1", output)
            wait_for(lambda: "org.plainroot.Plugins.clock-2" in widget_layers(),
                     "the second clock did not appear")
            assert len(widgets()) == 2
            print(f"{width}×{height}: placed and dragged a centered clock with the real widget daemon.")
        finally:
            for process in (panel, daemon):
                if process.poll() is None:
                    process.terminate()


if __name__ == "__main__":
    main()
