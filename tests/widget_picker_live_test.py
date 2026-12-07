"""Place, move, and remove widgets through the panel and real widget editor."""

import json
import os
from pathlib import Path
import socket
import subprocess
import sys

from gi.repository import Gio, GLib

from hyprland_live_test import hypr, screenshot, select_workspace, wait_for


class AccessiblePicker:
    def __init__(self):
        bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
        args = GLib.Variant("(ssv)", ("org.a11y.Status", "IsEnabled",
                                     GLib.Variant("b", True)))
        bus.call_sync("org.a11y.Bus", "/org/a11y/bus",
                      "org.freedesktop.DBus.Properties", "Set", args, None,
                      Gio.DBusCallFlags.NONE, 3000, None)
        address, = bus.call_sync("org.a11y.Bus", "/org/a11y/bus", "org.a11y.Bus",
                                 "GetAddress", None, None,
                                 Gio.DBusCallFlags.NONE, 3000, None).unpack()
        flags = (Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT |
                 Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION)
        self.connection = Gio.DBusConnection.new_for_address_sync(
            address, flags, None, None)

    def _call(self, node, interface, method, parameters=None):
        return self.connection.call_sync(
            *node, interface, method, parameters, None,
            Gio.DBusCallFlags.NONE, 500, None).unpack()[0]

    def _find(self, node, label, roles):
        interface = "org.a11y.atspi.Accessible"
        try:
            role = self._call(node, interface, "GetRoleName")
            if role in roles and self._call(
                    node, "org.freedesktop.DBus.Properties", "Get",
                    GLib.Variant("(ss)", (interface, "Name"))) == label:
                return node
            children = self._call(node, interface, "GetChildren")
        except GLib.Error:
            return None
        for child in children:
            result = self._find(child, label, roles)
            if result:
                return result
        return None

    def activate(self, label, roles):
        registry = ("org.a11y.atspi.Registry", "/org/a11y/atspi/accessible/root")

        def find():
            for app in self._call(registry, "org.a11y.atspi.Accessible", "GetChildren"):
                node = self._find(app, label, roles)
                if node:
                    return node
            return None

        node = wait_for(find,
                        f"{label} did not appear in the accessibility tree")
        assert self._call(node, "org.a11y.atspi.Action", "DoAction",
                          GLib.Variant("(i)", (0,))), f"{label} could not be activated"


def main():
    if len(sys.argv) not in (2, 3):
        raise SystemExit("Usage: widget_picker_live_test.py PANEL_BUILD [WIDGET_LOCALE]")
    runtime = os.environ.get("XDG_RUNTIME_DIR")
    if not runtime or runtime != os.environ.get("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR"):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")

    picker = AccessiblePicker()
    build = Path(sys.argv[1]).resolve()
    source = Path(__file__).resolve().parents[1]
    locale = sys.argv[2] if len(sys.argv) == 3 else "en"
    rtl = locale in ("ar", "he")
    plugins = build.parent / "plainroot-plugins"
    run_daemon = [source.parent / "scripts/run-localized.sh", locale, plugins / "po",
                  plugins / "plainroot-pluginsd", "--run", "--config"]
    output = json.loads(hypr("-j", "monitors"))[0]["name"]
    width, height = screenshot(output).size
    consumers_build = Path(os.environ["PLAINROOT_CONSUMERS_BUILD_ROOT"])
    pointer = consumers_build / "plainroot-editor/plainroot-editor-virtual-pointer"
    configuration = Path(runtime) / "picker-test-layout.json"
    configuration.write_text('{"version":1,"widgets":[]}')
    env = {**os.environ, "DBUS_SYSTEM_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"],
           "PULSE_SERVER": f"unix:{runtime}/no-pulse"}

    def widgets():
        return json.loads(configuration.read_text())["widgets"]

    def widget_layers():
        levels = json.loads(hypr("-j", "layers"))[output]["levels"]
        return {item["namespace"]: item for item in levels["1"]}

    def call(method, *arguments, check=True):
        return subprocess.run(["gdbus", "call", "--session", "--dest", "org.plainroot.Plugins",
                               "--object-path", "/org/plainroot/Plugins", "--method",
                               f"org.plainroot.Plugins1.{method}", *arguments],
                              check=check, capture_output=True, text=True).stdout.strip()

    def monitor():
        return next(item for item in json.loads(hypr("-j", "monitors")) if item["name"] == output)

    def edit_workspace():
        special = monitor().get("specialWorkspace", {}).get("name", "")
        return special if special.startswith("special:plainroot-widget-edit-") else None

    def workspace_selector():
        return monitor()["activeWorkspace"]["name"]

    def workspace_pixels():
        return screenshot(output).crop((8, 0, 138, 36)).tobytes()

    def click(x, y):
        subprocess.run([pointer, str(x), str(y), str(width), str(height)], check=True)

    def drag(x, y, to_x, to_y):
        path = Path(runtime) / "picker-test-pointer"
        path.unlink(missing_ok=True)
        with subprocess.Popen([pointer, "--serve", path], stdin=subprocess.DEVNULL) as server:
            try:
                wait_for(path.exists, "virtual pointer server did not start")
                with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as connection:
                    connection.settimeout(5)
                    connection.connect(str(path))
                    connection.sendall(
                        f"drag {x} {y} {to_x} {to_y} {width} {height}\n"
                        .encode())
                    assert connection.recv(256).startswith(b"ok")
            finally:
                server.terminate()

    with subprocess.Popen([*run_daemon, configuration], env=env) as daemon, \
         subprocess.Popen([source.parent / "scripts/run-localized.sh", "en", build / "po",
                           build / "plainroot-panel", "--config", source / "examples/config.lua"],
                          env=env) as panel:
        try:
            hypr("dismissnotify")
            wait_for(lambda: call("GetWidgetTypes", check=False) == "(uint32 15,)",
                     "widget catalog did not become available")
            wait_for(lambda: any(item["namespace"] == "org.plainroot.Panel" for item in
                                 json.loads(hypr("-j", "layers"))[output]["levels"]["2"]),
                     "the panel did not map")
            select_workspace(4)
            previous_submap = json.loads(hypr("-j", "submap"))
            normal_workspace_strip = workspace_pixels()
            call("SetWidgetsEnabled", "false")
            picker.activate("System menu", {"button", "push button"})
            picker.activate("Widget settings", {"page tab", "button", "push button"})
            picker.activate("Clock", {"button", "push button"})
            wait_for(lambda: len(widgets()) == 1, "Clock was not placed from its preview")
            first = widgets()[0]
            assert first["output"] == output and first["id"] == "clock", first
            bounds = first["bounds_percent"]
            assert abs(bounds["x"] + bounds["width"] / 2 - 50) <= 100 / width, bounds
            assert abs(bounds["y"] + bounds["height"] / 2 - 50) <= 100 / height, bounds
            editor = "org.plainroot.Plugins.edit-mode"
            clock = "org.plainroot.Plugins.clock"

            def editor_above(widget):
                stacking = list(widget_layers())
                return widget in stacking and editor in stacking and stacking.index(widget) < stacking.index(editor)

            wait_for(lambda: editor_above(clock), "the widget editor did not map above the centered clock")
            assert call("GetEditMode") == "(true,)"
            special = wait_for(edit_workspace, "adding a widget did not open its special workspace")
            base_workspace = workspace_selector()
            assert base_workspace == special.removeprefix("special:") + "-base"
            assert json.loads(hypr("-j", "submap")) == special.removeprefix("special:")
            assert hypr("dispatch", "hl.dsp.focus({workspace=5})") == "ok"
            wait_for(lambda: edit_workspace() == special and workspace_selector() == base_workspace,
                     "a workspace switch escaped widget editing")
            drag(width // 2, height // 2, width // 2 + 48, height // 2 + 12)
            wait_for(lambda: widgets()[0]["bounds_percent"]["x"] > bounds["x"],
                     "dragging the centered clock did not save its new position")
            before = configuration.read_bytes()
            assert call("AddWidget", "1", "missing-output", check=False) == ""
            assert configuration.read_bytes() == before
            assert call("GetEditMode") == "(true,)"
            call("AddWidget", "1", output)
            second = "org.plainroot.Plugins.clock-2"

            wait_for(lambda: editor_above(second), "the editor did not appear above the second clock")
            original, other = widgets()
            box = widget_layers()[second]
            x = box["x"] + (24 if rtl else box["w"] - 24)
            y = box["y"] + 24
            center_x, center_y = box["x"] + box["w"] // 2, box["y"] + box["h"] // 2
            drag(x, y, center_x, center_y)
            assert widgets() == [original, other], "releasing outside the button should cancel removal"
            click(x, y)
            wait_for(lambda: second not in widget_layers() and widgets() == [original],
                     "the remove icon did not stop and remove the second clock")
            assert call("GetEditMode") == "(true,)"
            box = widget_layers()[clock]
            click(box["x"] + box["w"] // 2, box["y"] + box["h"] // 2)
            subprocess.run([build / "plainroot-panel-virtual-keyboard", "delete"], check=True)
            wait_for(lambda: not widgets() and clock not in widget_layers() and editor not in widget_layers(),
                     "Delete did not remove the final widget and close edit mode")
            assert call("GetEditMode") == "(false,)"
            wait_for(lambda: workspace_selector() == "4" and not edit_workspace(),
                     "removing the last widget did not return to the previous workspace")

            daemon.terminate()
            assert daemon.wait(timeout=8) == 0
            with subprocess.Popen([*run_daemon, configuration], env=env) as restarted:
                try:
                    wait_for(lambda: call("GetWidgetTypes", check=False) == "(uint32 15,)",
                             "the empty layout did not load after restart")
                    assert clock not in widget_layers()
                    call("AddWidget", "1", output)
                    wait_for(lambda: clock in widget_layers() and len(widgets()) == 1,
                             "the picker could not add a removed widget again")
                    wait_for(edit_workspace, "reentering edit mode did not open a workspace")
                    wait_for(lambda: workspace_pixels() != normal_workspace_strip,
                             "the status bar did not replace the workspace buttons")
                    click(32 if width < 600 else 65, 18)
                    wait_for(lambda: call("GetEditMode") == "(false,)" and not edit_workspace(),
                             "the status bar Exit button did not leave edit mode")
                    assert workspace_selector() == "4"
                    assert json.loads(hypr("-j", "submap")) == previous_submap

                    original_special = "special:picker-existing"
                    assert hypr("dispatch", f'hl.dsp.focus({{workspace="{original_special}"}})') == "ok"
                    wait_for(lambda: monitor()["specialWorkspace"]["name"] == original_special,
                             "the existing special workspace did not open")
                    call("SetEditMode", "true")
                    wait_for(edit_workspace, "edit mode did not open before daemon termination")
                    restarted.kill()
                    restarted.wait(timeout=8)
                    wait_for(lambda: monitor()["specialWorkspace"]["name"] == original_special,
                             "the compositor did not restore the previous special workspace")
                    assert workspace_selector() == "4"
                    assert json.loads(hypr("-j", "submap")) == previous_submap
                finally:
                    restarted.terminate()
            print(f"{locale} {width}×{height}: placed, dragged, and removed widgets with the real daemon.")
        finally:
            for process in (panel, daemon):
                if process.poll() is None:
                    process.terminate()


if __name__ == "__main__":
    main()
