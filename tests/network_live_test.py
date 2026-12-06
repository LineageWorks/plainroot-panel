"""Open the Network tab from both panel entry points in a private debug session."""

import ipaddress
import json
import os
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True
from hyprland_live_test import hypr, network_span, screenshot, wait_for


def main():
    check_clipboard = sys.argv[3:] == ["--check-clipboard"]
    if len(sys.argv) != 3 and not check_clipboard:
        raise SystemExit("Usage: network_live_test.py PANEL_BUILD LOCALE [--check-clipboard]")
    runtime = os.getenv("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR")
    if not runtime or runtime != os.getenv("XDG_RUNTIME_DIR"):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")

    build, locale = Path(sys.argv[1]).resolve(), sys.argv[2]
    source = Path(__file__).resolve().parents[1]
    monitor = json.loads(hypr("-j", "monitors"))[0]
    # A hidden nested host window can stop receiving frame callbacks. Capture an
    # independent headless output at the same dimensions inside the test session.
    output = "panel-network-test"
    hypr("output", "create", "headless", output)
    size = f"{monitor['width']}x{monitor['height']}"
    assert hypr("eval", f'hl.monitor({{output="{output}", mode="{size}@60", position="auto", scale=1}})') == "ok"
    def configured():
        return any(item["name"] == output and (item["width"], item["height"]) ==
                   (monitor["width"], monitor["height"]) for item in json.loads(hypr("-j", "monitors")))

    wait_for(configured, "headless output missing")
    for other in json.loads(hypr("-j", "monitors")):
        if other["name"] != output:
            hypr("eval", f'hl.monitor({{output="{other["name"]}", disabled=true}})')
    hypr("dispatch", f'hl.dsp.focus({{monitor="{output}"}})')
    run = [source.parent / "scripts/run-localized.sh", locale, build / "po", build / "plainroot-panel"]
    env = {**os.environ, "PULSE_SERVER": "unix:/nonexistent/panel-test",
           "DBUS_SYSTEM_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"]}

    def key(*keys):
        subprocess.run([build / "plainroot-panel-virtual-keyboard", *keys], check=True)

    def content(top=285, bottom=468):
        capture = subprocess.check_output(["grim", "-o", output, "-t", "ppm", "-"], timeout=5)
        magic, dimensions, maximum, pixels = capture.split(b"\n", 3)
        assert magic == b"P6" and maximum == b"255"
        width, height = map(int, dimensions.split())
        return pixels[top * width * 3:min(bottom, height) * width * 3]

    def focus():
        subprocess.run([*run, "--focus", output], env=env, check=True)

    panel = subprocess.Popen([*run, "--config", source / "examples/config.lua"], env=env)
    try:
        hypr("dismissnotify")
        wait_for(lambda: any(layer["pid"] == panel.pid for layer in
                             json.loads(hypr("-j", "layers"))[output]["levels"]["2"]),
                 "panel did not map")
        rtl = locale in ("ar", "he")
        image = screenshot(output)
        left, right = network_span(image, rtl)
        bar_height = 48 if image.width < 1000 or image.height < 540 or image.width >= 1800 else 32
        closed = content()

        def activate_indicator(left, right):
            def indicator_pixels():
                return screenshot(output).crop((left + 8, 0, right - 8, bar_height)).tobytes()

            initial = indicator_pixels()
            focus()
            for _ in range(12):
                key("shift-tab")
                if indicator_pixels() != initial:
                    key("enter")
                    return
            raise AssertionError("the panel indicator did not receive keyboard focus")

        activate_indicator(left, right)
        wait_for(lambda: content() != closed, "network indicator did not open its tab")
        direct = content(125)
        subprocess.run(["grim", "-o", output, Path(os.environ["XDG_STATE_HOME"]) / "panel-network.png"], check=True, timeout=5)
        if check_clipboard:
            key("enter")
        key("escape")
        wait_for(lambda: content() == closed, "network popup did not close")
        key("escape")

        menu_target = 48 if bar_height == 48 else 36
        margin = 2 if image.width < 420 else 8
        menu_left = margin if rtl else image.width - margin - menu_target
        pointer = (Path(os.environ["PLAINROOT_CONSUMERS_BUILD_ROOT"]) /
                   "plainroot-editor/plainroot-editor-virtual-pointer")
        subprocess.run([pointer, str(menu_left + menu_target // 2), str(bar_height // 2),
                        str(image.width), str(image.height)], check=True)
        wait_for(lambda: content() != closed, "system menu did not open")
        history = content(125)
        assert history != direct, "network indicator opened Notifications"
        multi_pane = image.width >= 600 and not (
            image.height - bar_height >= 540 and 1000 <= image.width < 1800
        )
        key(*(["tab"] * (7 if multi_pane else 5)), *(["left" if rtl else "right"] * 4))
        wait_for(lambda: content() != closed and content(125) != history, "network tab did not open")
        if check_clipboard:
            key("escape")
            wait_for(lambda: content() == closed, "network tab did not close")
            key("escape")
            with subprocess.Popen([build / "plainroot-panel-title-window", "--read-clipboard"],
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as receiver:
                try:
                    address = wait_for(lambda: next((window["address"] for window in json.loads(hypr("-j", "clients"))
                                                     if window["pid"] == receiver.pid and window["mapped"]), None),
                                       "clipboard receiver did not map")
                    hypr("dispatch", f'hl.dsp.focus({{window="address:{address}"}})')
                    wait_for(lambda: json.loads(hypr("-j", "activewindow")).get("address") == address,
                             "clipboard receiver did not get focus")
                    text, _ = receiver.communicate("\n", timeout=4)
                    assert receiver.returncode == 0 and text and all(
                        ipaddress.ip_address(line) for line in text.splitlines()), "invalid copied IP list"
                finally:
                    if receiver.poll() is None:
                        receiver.terminate()
        print(f"{locale}: Network indicator, tab navigation and dismissal passed.")
    except Exception:
        subprocess.run(["grim", "-o", output, Path(os.environ["XDG_STATE_HOME"]) / "panel-network-failure.png"], timeout=5)
        raise
    finally:
        panel.terminate()
        panel.wait(timeout=5)
        hypr("output", "remove", output)


if __name__ == "__main__":
    main()
