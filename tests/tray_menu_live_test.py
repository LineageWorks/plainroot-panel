"""Exercise app-supplied tray menus with actual keyboard input."""

import json
import os
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True
from hyprland_live_test import hypr, screenshot, wait_for
from status_notifier_host_test import next_line
from status_notifier_watcher_test import KDE, property_value


def main():
    if len(sys.argv) not in (3, 4, 5) or (len(sys.argv) == 5 and sys.argv[3] != "--pointer"):
        raise SystemExit("Usage: tray_menu_live_test.py PANEL_BUILD LOCALE "
                         "[--overflow | --overflow-context | --pointer SECONDARY_CLICK_CLIENT]")
    runtime = os.environ.get("XDG_RUNTIME_DIR")
    if not runtime or runtime != os.environ.get("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR"):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")
    build, locale = Path(sys.argv[1]).resolve(), sys.argv[2]
    mode = sys.argv[3] if len(sys.argv) >= 4 else ""
    overflow = mode in ("--overflow", "--overflow-context")
    pointer = Path(sys.argv[4]).resolve() if mode == "--pointer" else None
    source = Path(__file__).resolve().parents[1]
    monitor = json.loads(hypr("-j", "monitors"))[0]
    output = monitor["name"]
    width, height = screenshot(output).size
    capacity = 1 if width < 420 else 2 if width < 600 else 3 if width < 1000 else 6
    run_panel = [source.parent / "scripts/run-localized.sh", locale, build / "po",
                 build / "plainroot-panel"]
    env = {**os.environ, "DBUS_SYSTEM_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"]}
    panel = subprocess.Popen([*run_panel, "--config", source / "examples/config.lua"], env=env)
    children = [panel]

    def fixture(mode):
        proc = subprocess.Popen([build / "plainroot-panel-tray-item-fixture", mode],
                                stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
        children.append(proc)
        assert next_line(proc) == "ready"
        return proc

    def key(*names):
        subprocess.run([build / "plainroot-panel-virtual-keyboard", *names], check=True)

    def menu_pixels(top=38, bottom=240):
        return screenshot(output).crop((0, top, width, bottom)).tobytes()

    def host_registered():
        try:
            return property_value(KDE, "IsStatusNotifierHostRegistered") == "(<true>,)"
        except subprocess.CalledProcessError:
            return False

    def tray_icon_x():
        image = screenshot(output)
        icon = [x for x in range(width) if image.getpixel((x, 18)) == (241, 36, 67)]
        return round(sum(icon) / len(icon)) if icon else None

    try:
        wait_for(host_registered, "the tray host never registered")
        if overflow:
            for _ in range(capacity):
                fixture("kde")
        item = fixture("native-menu-only" if mode == "--overflow" else "native-menu")
        icon_x = None
        if overflow and capacity == 1:
            wait_for(lambda: property_value(KDE, "RegisteredStatusNotifierItems").count("/FixtureItem")
                     == capacity + 1, "the compact tray did not receive its items")
        else:
            icon_x = wait_for(tray_icon_x, "the panel did not render a tray item")
        hypr("dismissnotify")
        baseline = menu_pixels()
        root_bottom = menu_pixels(171, 216)
        if pointer is None:
            wait_for(lambda: subprocess.run([*run_panel, "--focus", output],
                                            capture_output=True).returncode == 0,
                     "the bar was not ready for keyboard focus")
            key("shift-tab", "shift-tab", "shift-tab")
        if overflow:
            key("enter")
            wait_for(lambda: menu_pixels() != baseline, "More did not open")
            key("end", "enter" if mode == "--overflow" else "shift-f10")
        elif pointer is not None:
            subprocess.run([pointer, str(icon_x), "18", str(width), str(height)], check=True)
        else:
            key("shift-f10")
        assert next_line(item) == "opened 0"
        assert next_line(item) == "about 0"
        root_visual = wait_for(lambda: menu_pixels(171, 216) != root_bottom and menu_pixels(),
                 "the app menu rows did not replace the loading state")
        key("home", "down", "enter")
        assert next_line(item) == "closed 0"
        assert next_line(item) == "opened 4"
        assert next_line(item) == "about 4"
        wait_for(lambda: menu_pixels() != root_visual,
                 "the submenu did not replace the root menu")
        key("home", "down", "down", "enter")
        assert next_line(item) == "closed 4"
        assert next_line(item) == "clicked 6"
        wait_for(lambda: menu_pixels() == baseline, "the menu did not dismiss after the action")
        assert panel.poll() is None
        print(f"{locale} {width}x{height}: opened the {'overflow item' if overflow else 'tray icon'} menu, "
              "skipped a disabled row, and dispatched its submenu action.")
    except Exception:
        screenshot(output).save(Path(os.environ["XDG_STATE_HOME"]) / "tray-menu-failure.png")
        raise
    finally:
        for child in reversed(children):
            if child.poll() is None:
                child.terminate()
                try:
                    child.wait(timeout=4)
                except subprocess.TimeoutExpired:
                    child.kill()
                    child.wait(timeout=4)


if __name__ == "__main__":
    main()
