"""Verify live and unavailable compositor capabilities on an isolated Labwc."""

import io
import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import tempfile

from PIL import Image

sys.dont_write_bytecode = True
from hyprland_live_test import network_span, wait_for
from status_notifier_host_test import next_line
from status_notifier_watcher_test import KDE, property_value


def probe(build, labwc, state):
    source = Path(__file__).resolve().parents[1]
    workspace_support = state == "live title and workspace activation"
    title_support = state != "no compositor state"
    with tempfile.TemporaryDirectory(prefix="plainroot-labwc-panel-") as directory:
        root = Path(directory)
        for name in ("runtime", "config", "data", "cache", "state"):
            (root / name).mkdir(mode=0o700)
        (root / "config/labwc").mkdir()
        interfaces = """
            <allow>zwlr_layer_shell_v1</allow>
            <allow>zwlr_screencopy_manager_v1</allow>
        """
        if title_support:
            interfaces += """
                <allow>zwlr_foreign_toplevel_manager_v1</allow>
                <allow>zwp_virtual_keyboard_manager_v1</allow>
            """
        if workspace_support:
            interfaces += "<allow>ext_workspace_manager_v1</allow>"
        (root / "config/labwc/rc.xml").write_text(f"""<?xml version="1.0"?>
            <labwc_config>
                <desktops>
                    <popupTime>0</popupTime>
                    <names><name>One</name><name>Two</name></names>
                </desktops>
                <privilegedInterfaces>{interfaces}</privilegedInterfaces>
            </labwc_config>
        """)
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
                set(image.crop((image.width - 110, 3, image.width - 44, 33)).getdata())) > 4

        def center_pixmap(image):
            return image.crop((image.width // 3, 0, image.width * 2 // 3, 36))

        def center_is_clear():
            return len(set(center_pixmap(screenshot()).getdata())) == 1

        def keyboard(*keys):
            subprocess.run([build / "plainroot-panel-virtual-keyboard", *keys], check=True)

        def focus_bar(crop):
            def pixmap():
                return crop(screenshot()).tobytes()

            unfocused = pixmap()
            subprocess.run([*run_panel, "--focus"], check=True)
            wait_for(lambda: pixmap() != unfocused,
                     "the bar did not show a keyboard focus indicator")
            return unfocused

        def start_pixmap(image):
            return image.crop((0, 0, 200, 36))

        with (
            (root / "panel.log").open("w") as panel_log,
            (root / "labwc.log").open("w") as labwc_log,
            socket.socket(socket.AF_UNIX) as inherited_socket,
        ):
            compositor = subprocess.Popen([labwc, "--socket", display, "-d"],
                env={**os.environ, "WLR_BACKENDS": "headless", "WLR_HEADLESS_OUTPUTS": "1",
                     "WLR_RENDERER": "pixman"}, stderr=labwc_log)
            consumers.append(compositor)
            try:
                wait_for(lambda: (root / "runtime" / display).is_socket(),
                         "Labwc did not create its private socket")
                os.environ["WAYLAND_DISPLAY"] = display
                # A caller can inherit a valid Hyprland signature from a host
                # session. Its socket must belong to this display's server.
                inherited_instance = root / "runtime/hypr/inherited-host"
                inherited_instance.mkdir(parents=True)
                inherited_socket.bind(str(inherited_instance / ".socket2.sock"))
                inherited_socket.listen()
                os.environ["HYPRLAND_INSTANCE_SIGNATURE"] = "inherited-host"
                panel = subprocess.Popen([*run_panel, "--config", source / "examples/config.lua"],
                    env={**os.environ, "WAYLAND_DEBUG": "client"}, stderr=panel_log)
                consumers.append(panel)
                wait_for(bar_rendered, "the fallback bar and clock did not render")
                wait_for(host_registered, "the panel tray host did not register")
                if workspace_support:
                    wait_for(lambda: len(set(start_pixmap(screenshot()).getdata())) > 4,
                             "workspace chips did not render")
                if title_support:
                    keyboard("escape")  # Register a keyboard on the headless seat.
                assert center_is_clear()
                title_only = title_support and not workspace_support
                window_args = [build / "plainroot-panel-title-window"]
                if title_only:
                    window_args.append("--report-keys")
                window = subprocess.Popen(window_args, stdin=subprocess.PIPE,
                                          stdout=subprocess.PIPE if title_only else None,
                                          bufsize=0)
                consumers.append(window)
                wait_for(lambda: (40, 52, 80) in screenshot().getdata(),
                         "the ordinary titled app did not render")
                image = screenshot()
                assert image.height > 36 and image.getpixel((0, 35)) == image.getpixel((0, 0))
                assert (root / "panel.log").read_text().count("set_exclusive_zone(36)") == 1
                if title_support:
                    wait_for(lambda: not center_is_clear(), "the active title did not render")
                if workspace_support:
                    original = center_pixmap(screenshot()).tobytes()
                    window.stdin.write(b"Panel Beta Updated Window\n")
                    window.stdin.flush()
                    wait_for(lambda: not center_is_clear() and
                             center_pixmap(screenshot()).tobytes() != original,
                             "an in-place title update did not redraw")
                    focus_bar(start_pixmap)
                    keyboard("tab", "enter")
                    wait_for(center_is_clear, "switching to the empty workspace left a stale title")
                    assert (40, 52, 80) not in screenshot().getdata()
                    focus_bar(start_pixmap)
                    keyboard("enter")
                    wait_for(lambda: not center_is_clear(),
                             "returning to the first workspace did not restore the title")
                    assert (40, 52, 80) in screenshot().getdata()
                    window.stdin.close()
                    assert window.wait(timeout=4) == 0
                    wait_for(center_is_clear, "closing the window left a stale title")
                    bar = screenshot()
                    start, _ = network_span(bar)
                    assert len(set(bar.crop((start - 106, 0, start - 6, 36)).getdata())) == 1, (
                        "an unavailable keyboard layout or power indicator was rendered")
                elif title_support:
                    assert subprocess.run([*run_panel, "--focus"],
                                          capture_output=True).returncode == 0
                    keyboard("escape")
                    original = center_pixmap(screenshot()).tobytes()
                    window.stdin.write(b"Panel overflow title " * 16 + b"\n")
                    window.stdin.flush()
                    wait_for(lambda: center_pixmap(screenshot()).tobytes() != original,
                             "the long title did not render")

                    def tooltip_pixels():
                        return screenshot().crop(
                            (image.width // 3, 36, image.width * 2 // 3, 90)).tobytes()

                    closed = tooltip_pixels()
                    baseline = focus_bar(center_pixmap)
                    wait_for(lambda: tooltip_pixels() != closed,
                             "keyboard focus did not open the tooltip for the title-only bar")
                    keyboard("escape")
                    wait_for(lambda: tooltip_pixels() == closed,
                             "the first Escape did not dismiss the tooltip")
                    assert center_pixmap(screenshot()).tobytes() != baseline
                    keyboard("escape")
                    wait_for(lambda: center_pixmap(screenshot()).tobytes() == baseline,
                             "the bar did not release focus after Escape")
                    keyboard("tab")
                    assert next_line(window) == "key 15"
                else:
                    assert len(set(image.crop((0, 0, network_span(image)[0] - 6, 36)).getdata())) == 1, (
                        "an unavailable workspace, title, keyboard, or power indicator was rendered"
                    )
                    assert subprocess.run([*run_panel, "--focus"],
                                          capture_output=True).returncode == 0
                wire = (root / "panel.log").read_text()
                assert ('"ext_workspace_manager_v1"' in wire) == workspace_support
                assert ('"zwlr_foreign_toplevel_manager_v1"' in wire) == title_support
                if workspace_support:
                    assert len(re.findall(r"-> ext_workspace_manager_v1#\d+\.commit\(\)", wire)) == 2
                    assert wire.count(".activate()") == 2, wire[-5000:]

                tray = subprocess.Popen([build / "plainroot-panel-tray-item-fixture", "kde"],
                    stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
                consumers.append(tray)
                assert next_line(tray) == "ready"
                wait_for(lambda: (241, 36, 67) in screenshot().crop(
                    (image.width - 320, 0, image.width, 36)).getdata(), "the tray icon did not render")
                tray.stdin.close()
                assert tray.wait(timeout=4) == 0
                wait_for(lambda: (241, 36, 67) not in screenshot().crop(
                    (image.width - 320, 0, image.width, 36)).getdata(),
                    "the tray icon remained after its app stopped")
                assert panel.poll() is None
                print(f"Labwc {image.width}x{image.height}: {state}. "
                      "The 36-unit bar, clock, and tray work without keyboard layout or UPower.")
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
    original_environment = os.environ.copy()
    for state in ("no compositor state", "live title and workspace activation",
                  "keyboard access to a title without workspace controls"):
        os.environ.clear()
        os.environ.update(original_environment)
        probe(Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve(), state)
