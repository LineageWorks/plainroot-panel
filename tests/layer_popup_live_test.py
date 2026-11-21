"""Verify the compact workspace menu in an isolated nested Wayland session."""

import json
import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import time

sys.dont_write_bytecode = True
from status_notifier_host_test import next_line
from hyprland_live_test import (
    active_window, active_workspace, hypr, screenshot, select_workspace, wait_for,
)


def main():
    if len(sys.argv) != 4:
        raise SystemExit("Usage: layer_popup_live_test.py PANEL_BUILD POINTER_CLIENT LOCALE")
    if not os.environ.get("XDG_RUNTIME_DIR") or (
        os.environ["XDG_RUNTIME_DIR"] != os.environ.get("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR")
    ):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")

    build, pointer, locale = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), sys.argv[3]
    source = Path(__file__).resolve().parents[1]
    keyboard = build / "plainroot-panel-virtual-keyboard"
    monitor = json.loads(hypr("-j", "monitors"))[0]
    output = monitor["name"]
    rtl = locale in ("ar", "he")
    pointer_path = Path(os.environ["XDG_RUNTIME_DIR"]) / "panel-pointer.sock"
    children = [subprocess.Popen([pointer, "--serve", pointer_path])]
    wait_for(pointer_path.is_socket, "virtual pointer server did not start")

    def click(x, y):
        with socket.socket(socket.AF_UNIX) as client:
            client.settimeout(3)
            client.connect(str(pointer_path))
            client.sendall(f'{x} {y} {monitor["width"]} {monitor["height"]}\n'.encode())
            assert client.recv(64).startswith(b"ok")

    def mapped_window():
        fixture = subprocess.Popen([build / "plainroot-panel-title-window", "--report-keys"],
                                   stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
        children.append(fixture)
        mapped = wait_for(lambda: next((client for client in json.loads(hypr("-j", "clients"))
                                      if client["pid"] == fixture.pid and client["mapped"]), None),
                         "test window did not map")
        return fixture, mapped

    def menu_pixels():
        image = screenshot(output)
        left = max(0, image.width - 250) if rtl else 0
        return image.crop((left, 38, left + 250, 150)).tobytes()

    try:
        first_workspace = active_workspace()
        _, first_window = mapped_window()
        select_workspace(first_workspace + 1)
        second_process, second_window = mapped_window()

        trace_path = Path(os.environ["XDG_STATE_HOME"]) / "panel-wayland.log"
        env = os.environ.copy()
        test_scale = os.getenv("PLAINROOT_POPUP_TEST_SCALE")
        if test_scale or os.getenv("PLAINROOT_POPUP_TRACE"):
            env["WAYLAND_DEBUG"] = "client"
        with trace_path.open("w") as stderr:
            panel = subprocess.Popen(
                [source.parent / "scripts/run-localized.sh", locale, build / "po",
                 build / "plainroot-panel", "--config", source / "examples/config.lua"],
                stderr=stderr, env=env)
        children.append(panel)
        wait_for(lambda: any(layer.get("pid") == panel.pid for layer in
                             json.loads(hypr("-j", "layers"))[output]["levels"]["2"]),
                 "status bar did not map")
        width = monitor["width"]
        anchor_x = width - 32 if rtl else 32
        hypr("dismissnotify")
        time.sleep(0.3)
        baseline = menu_pixels()

        click(anchor_x, 18)
        wait_for(lambda: menu_pixels() != baseline, "workspace popup did not render below bar")
        click(50 if rtl else width - 50, 240)
        wait_for(lambda: menu_pixels() == baseline, "outside click did not dismiss popup")
        assert active_window().get("address") == second_window["address"]
        subprocess.run([keyboard, "tab"], check=True)
        key = next_line(second_process)
        assert key == "key 15", key

        assert panel.poll() is None
        click(anchor_x, 18)
        wait_for(lambda: menu_pixels() != baseline, "workspace popup did not reopen")
        if test_scale:
            scale = float(test_scale)
            repositioned = re.compile(r"xdg_popup[@#]\d+\.repositioned\(")

            def apply_scale(value):
                count = len(repositioned.findall(trace_path.read_text()))
                assert hypr("eval", f"hl.monitor({{output={json.dumps(output)}, "
                            f'mode="preferred", position="auto", scale={value}}})') == "ok"
                wait_for(lambda: len(repositioned.findall(trace_path.read_text())) > count,
                         f"the open menu was not repositioned after scale {value}")
                assert panel.poll() is None

            apply_scale(scale)
            apply_scale(monitor["scale"])
            print("The open workspace menu survived both output scale changes.")
        subprocess.run([keyboard, "escape"], check=True)
        wait_for(lambda: menu_pixels() == baseline, "Escape did not dismiss popup")
        assert active_window().get("address") == second_window["address"]
        subprocess.run([keyboard, "tab"], check=True)
        key = next_line(second_process)
        assert key == "key 15", key

        click(anchor_x, 18)
        wait_for(lambda: menu_pixels() != baseline, "workspace popup did not open for keyboard")
        subprocess.run([keyboard, "down", "up", "enter"], check=True)
        wait_for(lambda: active_workspace() == first_workspace,
                 "keyboard menu selection did not activate its first item")
        wait_for(lambda: active_window().get("address") == first_window["address"],
                 "focus did not transfer to the selected workspace window")
        assert panel.poll() is None, trace_path.read_text()[-4000:]
        print(f"{locale}: workspace menu grab, click-away, Escape, and keyboard selection passed.")
    except Exception:
        screenshot(output).save(Path(os.environ["XDG_STATE_HOME"]) / "layer-popup-failure.png")
        raise
    finally:
        for child in reversed(children):
            if child.poll() is None:
                child.terminate()
                try:
                    child.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    child.kill()
                    child.wait(timeout=5)


if __name__ == "__main__":
    main()
