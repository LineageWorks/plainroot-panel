"""Exercise the system menu with an isolated compositor and mock session actions."""

from copy import deepcopy
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from hyprland_live_test import hypr, screenshot, wait_for


def main():
    if len(sys.argv) not in (3, 4):
        raise SystemExit("Usage: session_menu_live_test.py PANEL_BUILD LOCALE [THEME_JSON]")
    runtime = os.environ.get("XDG_RUNTIME_DIR")
    if not runtime or runtime != os.environ.get("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR"):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")

    build, locale = Path(sys.argv[1]).resolve(), sys.argv[2]
    source = Path(__file__).resolve().parents[1]
    monitor = json.loads(hypr("-j", "monitors"))[0]
    output = monitor["name"]
    rtl = locale in ("ar", "he")
    run_panel = [source.parent / "scripts/run-localized.sh", locale, build / "po",
                 build / "plainroot-panel"]
    themes = {}
    if len(sys.argv) == 4:
        from theme_live_test import SURFACE_ROLE, select
        template = json.loads(Path(sys.argv[3]).read_text())
        directory = Path(os.environ["XDG_DATA_HOME"]) / "plainroot/appearance/themes"
        directory.mkdir(parents=True, exist_ok=True)
        for profile, spacing, surface in (("compact", 6, (40, 52, 80)),
                                          ("balanced", 10, (68, 52, 40))):
            bundle = deepcopy(template)
            bundle["id"] = f"generated:panel-session-menu-{profile}"
            for key in ("ui_theme", "ui_theme_light", "ui_theme_dark"):
                bundle[key]["spacing"] = spacing
                bundle[key]["spacing_scale"] = [spacing * scale for scale in (0, .5, 1, 1.5, 2, 3, 4, 6)]
                bundle[key]["colors"][SURFACE_ROLE] = [*(value / 255 for value in surface), 1]
            (directory / f"{bundle['id']}.json").write_text(json.dumps(bundle))
            themes[profile] = bundle["id"], surface
        select("ActiveTheme", themes["compact"][0])

    with tempfile.TemporaryDirectory(prefix="plainroot-session-menu-") as directory:
        root = Path(directory)
        actions = root / "actions"
        actions.touch()
        shortcuts = ("plainroot-appearance", "plainroot-system-monitor", "plainroot-about")
        for command in ("hyprctl", "hyprlock", *shortcuts):
            stub = root / command
            stub.write_text(f'#!/bin/sh\nprintf "%s\\n" "{command} $*" >> "$ACTION_LOG"\n')
            stub.chmod(0o700)
        env = {**os.environ, "DBUS_SYSTEM_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"],
               "PATH": f"{root}:{os.environ['PATH']}", "ACTION_LOG": str(actions),
               "PULSE_SERVER": f"unix:{root / 'unavailable-pulse'}"}

        with (root / "power").open("w+") as power_log, (root / "panel").open("w+") as panel_log:
            service = subprocess.Popen([build / "plainroot-panel-session-action-fixture"],
                                       stdout=power_log, env=env)
            panel = None
            try:
                def power_actions():
                    return [line for line in (root / "power").read_text().splitlines()[1:]
                            if not line.startswith("widgets ")]

                def app_actions():
                    return actions.read_text().splitlines()

                wait_for(lambda: (root / "power").read_text() == "ready\n",
                         "the private logind service did not register")
                panel = subprocess.Popen([*run_panel, "--config", source / "examples/config.lua"],
                                         env=env, stderr=panel_log)
                hypr("dismissnotify")

                def key(*keys):
                    subprocess.run([build / "plainroot-panel-virtual-keyboard", *keys], check=True)

                def pixels(y1=37, y2=300):
                    image = screenshot(output)
                    return image.crop((0, y1, image.width, y2)).tobytes()

                wait_for(lambda: any(layer.get("pid") == panel.pid for layer in
                         json.loads(hypr("-j", "layers"))[output]["levels"]["2"]),
                         "the status bar did not map")
                closed = pixels()

                def open_menu():
                    subprocess.run([*run_panel, "--focus", output], env=env, check=True)
                    key("shift-tab", "enter")
                    wait_for(lambda: pixels() != closed, "the system menu did not render")
                    return pixels(175, 270)

                def select_action(index, card):
                    key(*(["tab"] * index), "enter")
                    wait_for(lambda: pixels(175, 270) != card,
                             f"confirmation {index} did not render")

                if themes:
                    def bar_uses_color(color):
                        image = screenshot(output)
                        pixel = image.getpixel((image.width // 2, 0))
                        return max(abs(a - b) for a, b in zip(pixel, color)) <= 3

                    wait_for(lambda: bar_uses_color(themes["compact"][1]),
                             "the Compact theme did not render")
                    open_menu()
                    balanced_id, balanced_color = themes["balanced"]
                    select("ActiveTheme", balanced_id)
                    wait_for(lambda: bar_uses_color(balanced_color),
                             "switching to Balanced crashed the panel or left the old theme")
                    assert panel.poll() is None and pixels() != closed
                    key("escape")
                    wait_for(lambda: pixels() == closed, "Escape did not close the themed menu")
                    key("escape")

                # Each confirmation defaults to Cancel. Escape also closes
                # the popup without invoking a session action.
                for index in range(4):
                    card = open_menu()
                    select_action(index, card)
                    assert not power_actions() and not app_actions()
                    key("enter")
                    wait_for(lambda: pixels(175, 270) == card and pixels() != closed,
                             f"Cancel did not restore the system menu for action {index}")
                    key("escape")
                    wait_for(lambda: pixels() == closed, "Escape did not close the system menu")
                    key("escape")
                assert not power_actions() and not app_actions()

                select_action(3, open_menu())
                key("escape")
                wait_for(lambda: pixels() == closed, "Escape did not dismiss the confirmation")
                key("escape")
                assert not power_actions() and not app_actions()

                # Pointer activation starts the same keyboard-navigable popup.
                image = screenshot(output)
                width, height = image.size
                consumers_build = Path(os.environ["PLAINROOT_CONSUMERS_BUILD_ROOT"])
                pointer = consumers_build / "plainroot-editor/plainroot-editor-virtual-pointer"
                def click(x, y):
                    subprocess.run([pointer, str(x), str(y), str(width), str(height)],
                                   check=True)

                if pointer.is_file():
                    click(26 if rtl else width - 26, 18)
                    wait_for(lambda: pixels() != closed, "pointer did not open the system menu")
                    click(width // 2, height - 4)
                    wait_for(lambda: pixels() == closed, "click-away did not dismiss the menu")

                def confirm(index):
                    select_action(index, open_menu())
                    key("tab", "enter")
                    wait_for(lambda: pixels() == closed, "confirmed action left its popup open")

                confirm(0)
                wait_for(lambda: power_actions() == ["Reboot"], "Restart did not request Reboot")
                confirm(1)
                wait_for(lambda: power_actions() == ["Reboot", "PowerOff"],
                         "Shut down did not request PowerOff")
                confirm(2)
                signature = os.environ["HYPRLAND_INSTANCE_SIGNATURE"]
                logout = f"hyprctl --instance {signature} eval hl.dispatch(hl.dsp.exit())"
                wait_for(lambda: app_actions() == [logout], "Log out did not target this compositor")
                confirm(3)
                wait_for(lambda: app_actions() == [logout, "hyprlock "], "Lock did not launch Hyprlock")
                expected = [logout, "hyprlock "]
                for index, shortcut in enumerate(shortcuts, start=4):
                    open_menu()
                    key(*(["tab"] * index), "enter")
                    expected.append(f"{shortcut} ")
                    wait_for(lambda: app_actions() == expected, f"{shortcut} did not launch directly")
                    wait_for(lambda: pixels() == closed, f"{shortcut} left the system menu open")

                if pointer.is_file() and width >= 390:
                    # Each shortcut has its own column and one hit target for icon and label.
                    menu_width = min(440, width - 22)
                    positions = [8 + round(menu_width * fraction) for fraction in (0.804, 0.5, 0.196)]
                    for shortcut, position, y in zip(shortcuts, positions, (136, 164, 136)):
                        open_menu()
                        click(position if rtl else width - position, y)
                        expected.append(f"{shortcut} ")
                        wait_for(lambda: app_actions() == expected, f"pointer missed {shortcut} tile")
                        wait_for(lambda: pixels() == closed, f"{shortcut} left the system menu open")

                def widgets_call(method, *parameters):
                    return subprocess.check_output([
                        "gdbus", "call", "--session", "--dest", "org.plainroot.Plugins",
                        "--object-path", "/org/plainroot/Plugins", "--method",
                        f"org.plainroot.Plugins1.{method}", *parameters,
                    ], text=True).strip()

                def widget_state(method, expected):
                    return widgets_call(method) == f"({str(expected).lower()},)"

                def open_widget_tab():
                    open_menu()
                    notifications = pixels(235, min(height, 420))
                    key(*(["tab"] * 7), "left" if rtl else "right")
                    wait_for(lambda: pixels(235, min(height, 420)) != notifications,
                             "Widget settings tab did not open")

                def close_widget_tab():
                    key("escape")
                    wait_for(lambda: pixels() == closed, "widget settings did not close")
                    key("escape")

                open_widget_tab()
                key("tab", "enter")
                wait_for(lambda: widget_state("GetWidgetsEnabled", False),
                         "the panel did not hide desktop widgets")
                assert widget_state("GetEditMode", False)
                close_widget_tab()

                open_widget_tab()
                key("tab", "enter")
                wait_for(lambda: widget_state("GetWidgetsEnabled", True),
                         "the panel did not show desktop widgets")
                close_widget_tab()

                open_widget_tab()
                key("tab", "tab", "enter")
                wait_for(lambda: widget_state("GetEditMode", True), "the editor did not start")
                wait_for(lambda: pixels() == closed, "the menu did not release input to the editor")

                open_widget_tab()
                key("tab", "tab", "enter")
                wait_for(lambda: widget_state("GetEditMode", False), "the editor did not stop")
                close_widget_tab()
                open_widget_tab()
                live_widgets = pixels(285, min(height, 420))
                widgets_call("SetWidgetsEnabled", "false")
                wait_for(lambda: pixels(285, min(height, 420)) != live_widgets,
                         "an external widget change did not refresh the switches")
                # Even while widgets are hidden, the previews can place one and
                # re-enable the desktop editor on this output.
                key("tab", "tab", "enter")
                wait_for(lambda: widget_state("GetWidgetsEnabled", True) and
                         widget_state("GetEditMode", True), "the clock preview did not start editing")
                wait_for(lambda: pixels() == closed, "the placement did not dismiss the panel popup")
                requests = [line for line in (root / "power").read_text().splitlines()
                            if line.startswith("widgets ")]
                assert requests == ["widgets SetWidgetsEnabled 0", "widgets SetWidgetsEnabled 1",
                                    "widgets SetEditMode 1", "widgets SetEditMode 0",
                                    "widgets SetWidgetsEnabled 0", f"widgets AddWidget 1 {output}"], requests
                assert power_actions() == ["Reboot", "PowerOff"] and panel.poll() is None
                print(f"{locale} {width}×{height}: confirmations, shortcuts, and widget settings passed.")
            except Exception:
                screenshot(output).save(Path(os.environ["XDG_STATE_HOME"]) / "panel-session-menu-failure.png")
                raise
            finally:
                for process in (panel, service):
                    if process is not None and process.poll() is None:
                        process.terminate()
                        process.wait(timeout=5)
                sys.stderr.write((root / "panel").read_text())


if __name__ == "__main__":
    main()
