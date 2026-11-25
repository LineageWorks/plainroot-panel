"""Verify that the panel opens a popup while an isolated Settingsd is busy."""

import json
import os
from pathlib import Path
import re
import signal
import subprocess
import sys
import time

from hyprland_live_test import hypr, screenshot, wait_for


def terminate(signum, _frame):
    raise SystemExit(128 + signum)


def main():
    if len(sys.argv) != 2:
        raise SystemExit("Usage: popup_latency_live_test.py PANEL_BUILD")
    runtime = os.environ.get("XDG_RUNTIME_DIR")
    if not runtime or runtime != os.environ.get("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR"):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")
    signal.signal(signal.SIGTERM, terminate)

    build = Path(sys.argv[1]).resolve()
    output = json.loads(hypr("-j", "monitors"))[0]["name"]
    settings_owner = subprocess.check_output([
        "gdbus", "call", "--session", "--dest", "org.freedesktop.DBus",
        "--object-path", "/org/freedesktop/DBus",
        "--method", "org.freedesktop.DBus.GetConnectionUnixProcessID",
        "org.plainroot.Settingsd",
    ], text=True, timeout=3)
    settings_pid = int(re.fullmatch(r"\(uint32 (\d+),\)\s*", settings_owner)[1])
    assert f"XDG_RUNTIME_DIR={runtime}".encode() in (
        Path(f"/proc/{settings_pid}/environ").read_bytes().split(b"\0")
    ), "refusing to pause a service outside the test session"
    env = {**os.environ, "DBUS_SYSTEM_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"],
           "PULSE_SERVER": f"unix:{runtime}/unavailable-pulse"}
    panel = build / "plainroot-panel"

    def menu_pixels():
        image = screenshot(output)
        return image.crop((0, 60, image.width, min(290, image.height))).tobytes()

    with subprocess.Popen([panel], env=env) as process:
        try:
            hypr("dismissnotify")
            wait_for(lambda: any(layer.get("pid") == process.pid for layer in
                                 json.loads(hypr("-j", "layers"))[output]["levels"]["2"]),
                     "the panel did not map")
            closed = menu_pixels()
            os.kill(settings_pid, signal.SIGSTOP)
            try:
                subprocess.run([panel, "--focus", output], env=env, timeout=2, check=True)
                start = time.monotonic()
                subprocess.run([build / "plainroot-panel-virtual-keyboard",
                                "shift-tab", "enter"], timeout=2, check=True)
                wait_for(lambda: menu_pixels() != closed, "the session menu did not render")
                elapsed = time.monotonic() - start
                assert elapsed < 1.8, f"opening the menu took {elapsed:.3f}s"
            finally:
                os.kill(settings_pid, signal.SIGCONT)
            print(f"Opened the session menu in {elapsed * 1000:.0f} ms while Settingsd was paused.")
        finally:
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    main()
