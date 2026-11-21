"""Verify overflow-only title tooltips in an isolated Hyprland session."""

import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

sys.dont_write_bytecode = True
from hyprland_live_test import active_window, foreground, hypr, screenshot, wait_for
from status_notifier_host_test import next_line


def main():
    if len(sys.argv) != 3:
        raise SystemExit("Usage: title_tooltip_live_test.py PANEL_BUILD LOCALE")
    runtime = os.getenv("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR")
    signature = os.getenv("HYPRLAND_INSTANCE_SIGNATURE", "")
    if (not runtime or runtime != os.getenv("XDG_RUNTIME_DIR") or
            not re.fullmatch(r"[a-zA-Z0-9_]+", signature) or
            not (Path(runtime) / "hypr" / signature / ".socket.sock").is_socket()):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")

    build, locale = Path(sys.argv[1]).resolve(), sys.argv[2]
    source = Path(__file__).resolve().parents[1]
    monitor = json.loads(hypr("-j", "monitors"))[0]
    output = monitor["name"]
    width, height = screenshot(output).size
    run_panel = [source.parent / "scripts/run-localized.sh", locale,
                 build / "po", build / "plainroot-panel"]
    fixture = subprocess.Popen([build / "plainroot-panel-title-window", "--report-keys"],
                               stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
    children = [fixture]
    muted_pointers = []

    def layer(namespace):
        return next((item for item in json.loads(hypr("-j", "layers"))[output]["levels"]["2"]
                     if item["namespace"] == namespace), None)

    def tooltip():
        return layer("org.plainroot.Panel.Tooltip")

    def move(x, y):
        assert hypr("dispatch", f"hl.dsp.cursor.move({{x={x + monitor['x']}, y={y + monitor['y']}}})") == "ok"

    def key(*names):
        subprocess.run([build / "plainroot-panel-virtual-keyboard", *names], check=True)

    def fixture_receives_tab(message):
        key("tab")
        seen = []
        for _ in range(6):
            value = next_line(fixture)
            if value == "key 15":
                return
            seen.append(value)
        raise AssertionError((message, seen))

    def bar_pixels():
        # Workspace and title focus are on the logical start side. Exclude
        # the updating clock and power indicators from the comparison.
        left, right = (width // 2, width) if locale in ("ar", "he") else (0, width // 2)
        return screenshot(output).crop((left, 0, right, 36)).tobytes()

    def set_title(text):
        fixture.stdin.write((text + "\n").encode())
        wait_for(lambda: active_window().get("title") == text, "the title fixture did not update")

    def tooltip_has_text():
        popup = tooltip()
        if popup is None:
            return False
        image = screenshot(output)
        x, y = popup["x"] - monitor["x"], popup["y"] - monitor["y"]
        frame = image.crop((x + 8, y + 8, x + popup["w"] - 8, y + popup["h"] - 8))
        return popup["h"] >= 48 and foreground(frame) > 80

    try:
        # Ignore mouse motion forwarded into the nested Wayland window while
        # the probe moves its cursor through the compositor's own dispatcher.
        for device in json.loads(hypr("-j", "devices"))["mice"]:
            name = device["name"]
            if not re.fullmatch(r"wl_pointer(?:-[0-9]+)?", name):
                continue
            assert hypr("eval", f"hl.device({{name={json.dumps(name)}, enabled=false}})") == "ok"
            muted_pointers.append(name)

        wait_for(lambda: active_window().get("pid") == fixture.pid, "the title fixture is not focused")
        panel = subprocess.Popen([*run_panel, "--config", source / "examples/config.lua"])
        children.append(panel)
        wait_for(lambda: layer("org.plainroot.Panel"), "the status bar did not map")
        hypr("dismissnotify")
        short = "Notes · ملاحظات"
        set_title(short)
        move(width // 2, 18)
        time.sleep(0.75)
        assert tooltip() is None, "the short title unexpectedly opened a tooltip"

        long = ("Meeting notes — تقرير عربي عن المستند المفتوح — Run-2026-11-21 📄 · "
                "Quarterly results and a long filename with several revisions — ") * 3
        set_title(long)
        first = wait_for(tooltip, "hovering the truncated label did not reveal its tooltip")
        assert first["y"] - monitor["y"] >= 36 and first["x"] >= monitor["x"], first
        assert first["x"] + first["w"] <= monitor["x"] + width, first
        assert first["y"] + first["h"] <= monitor["y"] + height, first
        assert json.loads(hypr("-j", "monitors"))[0]["reserved"] == [0, 36, 0, 0]
        wait_for(tooltip_has_text, "the tooltip did not render its wrapped text")
        move(first["x"] - monitor["x"] + first["w"] // 2, first["y"] - monitor["y"] + 16)
        time.sleep(0.35)
        assert tooltip() is not None, "the tooltip closed while the pointer was over its text"
        fixture_receives_tab("a pointer tooltip took keyboard focus")
        move(width // 2, 18)
        time.sleep(0.22)
        assert tooltip() is not None, "the tooltip closed on return to its title"
        move(12, 240)
        wait_for(lambda: tooltip() is None, "leaving both surfaces did not close the tooltip")

        unfocused = bar_pixels()
        subprocess.run([*run_panel, "--focus"], check=True)
        wait_for(lambda: bar_pixels() != unfocused, "the status bar did not take keyboard focus")
        key("tab")
        wait_for(tooltip_has_text, "keyboard focus did not reveal the title")
        key("escape")
        wait_for(lambda: tooltip() is None, "Escape did not dismiss the keyboard tooltip")
        time.sleep(0.55)
        assert tooltip() is None, "the dismissed tooltip reopened while focus stayed on its label"
        key("escape")
        wait_for(lambda: bar_pixels() == unfocused, "the bar's focus indicator did not clear")
        fixture_receives_tab("keyboard focus did not return to the previous app")

        move(width // 2, 18)
        wait_for(tooltip_has_text, "re-entering the title did not reveal the tooltip again")
        set_title(short)
        wait_for(lambda: tooltip() is None, "replacing the title with a short one left a stale tooltip")
        assert panel.poll() is None
        print(f"{locale}: wrapped title tooltip passed overflow, pointer, keyboard, and update checks.")
    except Exception:
        screenshot(output).save(Path(os.environ["XDG_STATE_HOME"]) / "title-tooltip-failure.png")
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
        for name in muted_pointers:
            subprocess.run(
                ["hyprctl", "eval", f"hl.device({{name={json.dumps(name)}, enabled=true}})"],
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False,
            )


if __name__ == "__main__":
    main()
