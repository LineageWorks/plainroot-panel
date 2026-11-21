"""Verify the status bar without Hyprland or a system power service."""

import io
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from PIL import Image

sys.dont_write_bytecode = True
from hyprland_live_test import wait_for
from status_notifier_host_test import next_line
from status_notifier_watcher_test import KDE, property_value


def probe(build, labwc):
    source = Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory(prefix="plainroot-labwc-panel-") as directory:
        root = Path(directory)
        for name in ("runtime", "config", "data", "cache", "state"):
            (root / name).mkdir(mode=0o700)
        for key in ("HYPRLAND_INSTANCE_SIGNATURE", "WAYLAND_SOCKET", "WAYLAND_DISPLAY", "DISPLAY"):
            os.environ.pop(key, None)
        os.environ.update(
            XDG_RUNTIME_DIR=str(root / "runtime"), XDG_CONFIG_HOME=str(root / "config"),
            XDG_DATA_HOME=str(root / "data"), XDG_CACHE_HOME=str(root / "cache"),
            XDG_STATE_HOME=str(root / "state"), PLAINROOT_DEBUG_SESSION_RUNTIME_DIR=str(root / "runtime"),
            DBUS_SYSTEM_BUS_ADDRESS=os.environ["DBUS_SESSION_BUS_ADDRESS"],
        )
        display = "plainroot-labwc"
        run_panel = [source.parent / "scripts/run-localized.sh", "en", build / "po",
                     build / "plainroot-panel"]
        consumers = []

        def screenshot():
            capture = subprocess.check_output(["grim", "-"])
            with Image.open(io.BytesIO(capture)) as image:
                return image.convert("RGB")

        def host_registered():
            try:
                return property_value(KDE, "IsStatusNotifierHostRegistered") == "(<true>,)"
            except subprocess.CalledProcessError:
                return False

        def bar_rendered():
            image = screenshot()
            surface = image.getpixel((0, 0))
            return image.getpixel((0, 36)) != surface and len(
                set(image.crop((image.width - 70, 3, image.width, 33)).getdata())) > 4

        with (root / "panel.log").open("w") as panel_log, (root / "labwc.log").open("w") as labwc_log:
            compositor = subprocess.Popen([labwc, "--socket", display, "-d"],
                env={**os.environ, "WLR_BACKENDS": "headless", "WLR_HEADLESS_OUTPUTS": "1",
                     "WLR_RENDERER": "pixman"}, stderr=labwc_log)
            consumers.append(compositor)
            try:
                wait_for(lambda: (root / "runtime" / display).is_socket(),
                         "Labwc did not create its private socket")
                os.environ["WAYLAND_DISPLAY"] = display
                panel = subprocess.Popen([*run_panel, "--config", source / "examples/config.lua"],
                    env={**os.environ, "WAYLAND_DEBUG": "client"}, stderr=panel_log)
                consumers.append(panel)
                wait_for(bar_rendered, "the fallback bar and clock did not render")
                wait_for(host_registered, "the panel tray host did not register")
                window = subprocess.Popen([build / "plainroot-panel-title-window"],
                                          stdin=subprocess.PIPE)
                consumers.append(window)
                wait_for(lambda: (40, 52, 80) in screenshot().getdata(),
                         "the ordinary titled app did not render")
                image = screenshot()
                assert image.height > 36 and image.getpixel((0, 35)) == image.getpixel((0, 0))
                assert len(set(image.crop((0, 0, image.width - 70, 36)).getdata())) == 1, (
                    "an unavailable workspace, title, keyboard, or power indicator was rendered"
                )
                assert (root / "panel.log").read_text().count("set_exclusive_zone(36)") == 1
                assert subprocess.run([*run_panel, "--focus"], capture_output=True).returncode == 1

                tray = subprocess.Popen([build / "plainroot-panel-tray-item-fixture", "kde"],
                    stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
                consumers.append(tray)
                assert next_line(tray) == "ready"
                wait_for(lambda: (241, 36, 67) in screenshot().crop(
                    (image.width - 180, 0, image.width, 36)).getdata(), "the tray icon did not render")
                tray.stdin.close()
                assert tray.wait(timeout=4) == 0
                wait_for(lambda: len(set(screenshot().crop(
                    (0, 0, image.width - 70, 36)).getdata())) == 1,
                    "the tray icon remained after its app stopped")
                assert panel.poll() is None
                print(f"Labwc {image.width}x{image.height}: 36-unit bar, clock, and tray work "
                      "without compositor state or UPower.")
            except Exception:
                print((root / "panel.log").read_text()[-5000:], file=sys.stderr)
                print((root / "labwc.log").read_text()[-3000:], file=sys.stderr)
                raise
            finally:
                for child in reversed(consumers):
                    if child.poll() is None:
                        child.terminate()
                        try:
                            child.wait(timeout=4)
                        except subprocess.TimeoutExpired:
                            child.kill()
                            child.wait(timeout=4)


if __name__ == "__main__":
    if len(sys.argv) == 3:
        raise SystemExit(subprocess.call(
            ["dbus-run-session", "--", sys.executable, __file__, "--private", *sys.argv[1:]]))
    if len(sys.argv) != 4 or sys.argv[1] != "--private":
        raise SystemExit("Usage: compositor_fallback_live_test.py PANEL_BUILD LABWC")
    probe(Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve())
