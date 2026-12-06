"""Exercise workspace and status updates in a private Plainroot Hyprland session."""

import io
import json
import os
from pathlib import Path
import subprocess
import sys
import time


def hypr(*arguments):
    return subprocess.check_output(["hyprctl", *arguments], text=True).strip()


def wait_for(query, message):
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        result = query()
        if result:
            return result
        time.sleep(0.08)
    raise AssertionError(message)


def active_workspace():
    return json.loads(hypr("-j", "activeworkspace")).get("id")


def active_window():
    return json.loads(hypr("-j", "activewindow"))


def select_workspace(workspace):
    response = hypr("dispatch", f"hl.dsp.focus({{workspace={workspace}}})")
    assert response.startswith("ok") or response == "true", response
    wait_for(lambda: active_workspace() == workspace,
             f"workspace {workspace} did not activate")


def screenshot(output):
    from PIL import Image

    png = subprocess.check_output(["grim", "-o", output, "-"])
    with Image.open(io.BytesIO(png)) as image:
        return image.convert("RGB")


def network_span(image, rtl=False):
    """Locate the network indicator before the trailing clock and menu."""
    width, height = image.size
    bar_height = 48 if width < 1000 or height < 540 or width >= 1800 else 32
    middle = bar_height // 2
    bg = image.getpixel((0, 0))
    search = range(62, min(320, width // 2)) if rtl else range(width - 63, max(width // 2, width - 320), -1)

    def matches(x, required, clear):
        def ink(dx, dy):
            return max(abs(a - b) for a, b in zip(image.getpixel((x + dx, middle + dy)), bg)) >= 70
        return all(ink(*point) for point in required) and not any(ink(*point) for point in clear)

    # The wired glyph has a single port above two ports. Wi-Fi has a dot
    # and a separate arc, while the disconnected glyph ends in an X.
    shapes = (
        (((0, -9), (-8, 5), (8, 5)), ((0, 5), (-8, -9), (8, -9))),
        (((0, 7), (0, 6), (0, 2)), ((0, 4), (-4, 7), (4, 7))),
        (((0, 6), (-3, 9), (3, 9)), ((0, -1), (-5, 9), (5, 9))),
    )
    for required, clear in shapes:
        for x in search:
            if matches(x, required, clear):
                half = 24 if bar_height == 48 else 18
                return x - half, x + half
    raise AssertionError("network indicator missing")

def region(image, left, right):
    return image.crop((int(image.width * left), 5, int(image.width * right), 31))


def foreground(image):
    baseline = image.getpixel((0, 0))
    return sum(max(abs(a - b) for a, b in zip(pixel, baseline)) > 55
               for pixel in image.getdata())


def main():
    if len(sys.argv) != 2:
        raise SystemExit("Usage: hyprland_live_test.py PANEL_BUILD_DIRECTORY")
    runtime_dir = os.environ.get("XDG_RUNTIME_DIR")
    if not runtime_dir or runtime_dir != os.environ.get("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR"):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")
    build = Path(sys.argv[1]).resolve()
    configuration = Path(__file__).resolve().parents[1] / "examples/config.lua"
    output = json.loads(hypr("-j", "monitors"))[0]["name"]
    start_workspace = active_workspace()
    processes = [subprocess.Popen([build / "plainroot-panel", "--config", configuration])]
    panel = processes[0]

    def center():
        return region(screenshot(output), 0.29, 0.71)

    def keyboard_area():
        image = screenshot(output)
        return image.crop((image.width - 145, 5, image.width - 78, 31))

    try:
        wait_for(lambda: any(layer.get("pid") == panel.pid for layer in
                             json.loads(hypr("-j", "layers"))[output]["levels"]["2"]),
                 "status bar did not map")
        wait_for(lambda: (image := screenshot(output)) and
                 foreground(region(image, 0.29, 0.71)) < 25 and
                 foreground(image.crop((image.width - 100, 5, image.width - 48, 31))) >= 20,
                 "initial bar did not settle")

        select_workspace(start_workspace + 1)
        window = subprocess.Popen([build / "plainroot-panel-title-window"],
                                  stdin=subprocess.PIPE, text=True)
        processes.append(window)
        mapped = wait_for(
            lambda: next((candidate for candidate in json.loads(hypr("-j", "clients"))
                          if candidate["class"] == "org.plainroot.Panel.TitleFixture"), None),
            "title fixture did not map")
        address = mapped["address"]
        hypr("dispatch", f'hl.dsp.focus({{window="address:{address}"}})')
        wait_for(lambda: (focused := active_window()).get("address") == address and
                 focused.get("title") == "Panel Alpha Title", "fixture did not receive focus")
        alpha = wait_for(lambda: (crop := center()) and foreground(crop) >= 25 and crop,
                         "initial window title did not reach the bar")
        window.stdin.write("Beta Window Title\n")
        window.stdin.flush()
        wait_for(lambda: (focused := active_window()).get("address") == address and
                 focused.get("title") == "Beta Window Title", "fixture did not update its title")
        wait_for(lambda: (crop := center()) and foreground(crop) >= 25 and
                 crop.tobytes() != alpha.tobytes(), "panel did not redraw the updated title")
        print("Updated the centered title without changing the focused window.", flush=True)

        response = hypr("eval", 'hl.config({input={kb_layout="us,ara"}})')
        assert response == "ok", response
        keyboard = wait_for(
            lambda: next((candidate for candidate in json.loads(hypr("-j", "devices"))["keyboards"]
                          if candidate["main"] and "," in candidate["layout"]), None),
            "nested compositor did not report a keyboard with two layouts")
        if keyboard["active_layout_index"] != 0:
            assert hypr("switchxkblayout", keyboard["name"], "0") == "ok"
        time.sleep(0.3)
        previous = keyboard_area().tobytes()
        assert hypr("switchxkblayout", keyboard["name"], "1") == "ok"
        wait_for(lambda: keyboard_area().tobytes() != previous,
                 "layout indicator did not redraw")
        print("Updated the active keyboard layout indicator.", flush=True)

        fixture_workspace = mapped["workspace"]["id"]
        select_workspace(fixture_workspace + 1)
        wait_for(lambda: foreground(center()) < 25,
                 "panel kept the title from an inactive workspace")
        instance = Path(runtime_dir) / "hypr" / os.environ["HYPRLAND_INSTANCE_SIGNATURE"]
        processes.append(subprocess.Popen(
            [build / "plainroot-panel-hyprland-provider-probe",
             instance, output, str(fixture_workspace)], stdout=subprocess.DEVNULL))
        wait_for(lambda: active_workspace() == fixture_workspace,
                 "provider did not activate the target workspace")
        wait_for(lambda: foreground(center()) >= 25, "panel did not restore the title")
        print("Activated the target workspace and restored its window title.")
    finally:
        for process in reversed(processes):
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    main()
