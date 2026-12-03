"""Verify keyboard-only panel entry, navigation, and focus restoration."""

import json
import os
from pathlib import Path
import shlex
import subprocess
import sys

sys.dont_write_bytecode = True
from hyprland_live_test import active_window, active_workspace, hypr, screenshot
from hyprland_live_test import select_workspace, wait_for
from status_notifier_host_test import next_line


def main():
    if len(sys.argv) != 3:
        raise SystemExit("Usage: keyboard_focus_live_test.py PANEL_BUILD LOCALE")
    runtime = os.getenv("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR")
    if not runtime or runtime != os.getenv("XDG_RUNTIME_DIR"):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")

    build, locale = Path(sys.argv[1]).resolve(), sys.argv[2]
    source = Path(__file__).resolve().parents[1]
    run_panel = [source.parent / "scripts/run-localized.sh", locale,
                 build / "po", build / "plainroot-panel"]
    monitor = json.loads(hypr("-j", "monitors"))[0]
    output = monitor["name"]
    width = round(screenshot(output).width / monitor["scale"])
    rtl = locale in ("ar", "he")
    processes = []

    def start(args):
        process = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
        processes.append(process)
        return process

    def key(*names):
        subprocess.run([build / "plainroot-panel-virtual-keyboard", *names], check=True)

    def zone(left, y0=0, y1=36, extent=160):
        image = screenshot(output)
        x = 0 if left else image.width - extent
        return image.crop((x, y0, x + extent, y1)).tobytes()

    def mapped_window():
        window = start([build / "plainroot-panel-title-window", "--report-keys"])
        view = wait_for(lambda: next((client for client in json.loads(hypr("-j", "clients"))
                                     if client["pid"] == window.pid and client["mapped"]), None),
                        "test window did not map")
        return window, view["address"]

    def previous_app_receives_tab(window, address):
        wait_for(lambda: active_window().get("address") == address,
                 "the previous app is no longer active")
        key("tab")
        assert next_line(window) == "key 15"

    try:
        first_workspace = active_workspace()
        first, first_address = mapped_window()
        select_workspace(first_workspace + 1)
        previous, previous_address = mapped_window()
        env = {**os.environ, "DBUS_SYSTEM_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"]}
        if os.getenv("PLAINROOT_PANEL_FOCUS_TRACE"):
            env["WAYLAND_DEBUG"] = "client"
        trace_path = Path(os.environ["XDG_STATE_HOME"]) / "panel-keyboard.log"
        with trace_path.open("w") as trace:
            panel = subprocess.Popen([*run_panel, "--config", source / "examples/config.lua"],
                                     env=env, stderr=trace)
        processes.append(panel)
        subprocess.run(["gdbus", "wait", "--session", "--timeout", "6",
                        "org.plainroot.Panel1"], check=True)
        wrong = subprocess.run([*run_panel, "--focus", "missing-output"], capture_output=True)
        assert wrong.returncode == 1 and wrong.stderr
        wait_for(lambda: any(layer.get("pid") == panel.pid for layer in
                             json.loads(hypr("-j", "layers"))[output]["levels"]["2"]),
                 "status bar did not map")
        tray = start([build / "plainroot-panel-tray-item-fixture", "kde"])
        assert next_line(tray) == "ready"

        def tray_rendered():
            image = screenshot(output)
            return any(r > 185 and 25 < g < 65 and 55 < b < 100
                       for r, g, b in image.crop((0, 8, image.width, 27)).getdata())

        wait_for(tray_rendered, "tray control did not render")
        previous_app_receives_tab(previous, previous_address)
        original = zone(not rtl)

        hotkey = shlex.join(map(str, [*run_panel, "--focus"]))
        assert hypr("eval", "hl.bind(\"F8\", hl.dsp.exec_cmd("
                    + json.dumps(hotkey) + "))") == "ok"
        key("f8")
        wait_for(lambda: zone(not rtl) != original,
                 "keyboard entry did not visibly focus the first workspace")
        key("escape")
        wait_for(lambda: zone(not rtl) == original, "the panel focus indicator did not clear")
        previous_app_receives_tab(previous, previous_address)

        subprocess.run([*run_panel, "--focus", output], check=True)
        wait_for(lambda: zone(not rtl) != original, "the named output did not take focus")
        key("shift-tab", "shift-tab", "shift-tab", "enter")
        assert next_line(tray).startswith("Activate ")
        previous_app_receives_tab(previous, previous_address)

        subprocess.run([*run_panel, "--focus"], check=True)
        wait_for(lambda: zone(not rtl) != original, "unable to re-enter the status bar")
        if width < 600:
            below = zone(not rtl, 38, 150)
            key("enter")
            wait_for(lambda: zone(not rtl, 38, 150) != below,
                     "the focused workspace control did not open its menu")
            key("escape")
            wait_for(lambda: zone(not rtl, 38, 150) == below,
                     "Escape did not dismiss the workspace menu")
            key("enter")
            wait_for(lambda: zone(not rtl, 38, 150) != below,
                     "the workspace control did not regain focus")
            key("home", "enter")
        else:
            key("enter")
        wait_for(lambda: active_workspace() == first_workspace,
                 "workspace selection did not take effect")
        previous_app_receives_tab(first, first_address)
        assert panel.poll() is None
        print(f"{locale}: keyboard shortcut, visible focus, traversal and app focus return passed.")
    except Exception:
        screenshot(output).save(Path(os.environ["XDG_STATE_HOME"]) / "panel-keyboard-failure.png")
        raise
    finally:
        for process in reversed(processes):
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=5)


if __name__ == "__main__":
    main()
