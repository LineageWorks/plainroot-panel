"""Exercise the panel from inside an isolated PlainrootDE debug session."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time


def hypr(*arguments):
    return subprocess.check_output(["hyprctl", *arguments], text=True)


def monitors():
    return {item["name"]: item for item in json.loads(hypr("-j", "monitors"))}


def wait_for(predicate, message):
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        result = predicate()
        if result:
            return result
        time.sleep(0.05)
    raise AssertionError(message)


def check_bar(process, output):
    assert process.poll() is None, "panel stopped before mapping a bar"
    monitor = monitors().get(output)
    if not monitor:
        return None
    width, height = monitor["width"], monitor["height"]
    if monitor["transform"] % 2 == 1:
        width, height = height, width
    width, height = width / monitor["scale"], height / monitor["scale"]
    expected = 48 if width < 1000 or height < 540 or width >= 1800 else 32
    if monitor["reserved"] != [0, expected, 0, 0]:
        return None
    by_output = json.loads(hypr("-j", "layers"))
    layers = by_output.get(output, {}).get("levels", {}).get("2", [])
    bars = [layer for layer in layers if layer.get("namespace") == "org.plainroot.Panel"]
    assert len(bars) <= 1, f"duplicate bar on {output}"
    if bars:
        assert bars[0]["y"] == monitor["y"] and bars[0]["h"] == expected
        return bars[0]
    return None


def main():
    if len(sys.argv) != 2:
        raise SystemExit("Usage: output_lifecycle.py PANEL_BINARY")
    runtime_dir = os.environ.get("XDG_RUNTIME_DIR")
    if not runtime_dir or runtime_dir != os.environ.get("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR"):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")
    executable = Path(sys.argv[1]).resolve()
    initial_outputs = wait_for(monitors, "nested session has no initial output")
    output = "plainroot-panel-test"
    if output in initial_outputs:
        raise SystemExit(f"Nested session already has an output named {output}.")

    with tempfile.TemporaryDirectory() as directory:
        configuration = Path(directory) / "panel.lua"
        configuration.write_text(
            f'return {{ panels = {{ {{ id = "one", monitors = "{output}" }}, '
            f'{{ id = "two", monitors = "{output}", anchor = "bottom" }} }} }}\n',
            encoding="utf-8",
        )
        process = subprocess.Popen([executable, "--config", configuration])
        try:
            time.sleep(0.3)
            assert process.poll() is None, "panel stopped with no eligible output"
            for _ in range(2):
                assert hypr("output", "create", "headless", output).strip() == "ok"
                bar = wait_for(lambda: check_bar(process, output),
                               "one correctly sized bar must map on the new output")
                assert bar["pid"] == process.pid
                assert all(monitors()[name]["reserved"] == item["reserved"]
                           for name, item in initial_outputs.items())
                assert hypr("output", "remove", output).strip() == "ok"
                wait_for(lambda: output not in monitors(), "virtual output was not removed")
                time.sleep(0.2)
                assert process.poll() is None, "panel stopped after output removal"
        finally:
            process.terminate()
            process.wait(timeout=5)
            if output in monitors():
                hypr("output", "remove", output)

        configuration.write_text('return { monitors = "all" }\n', encoding="utf-8")
        assert hypr("output", "create", "headless", output).strip() == "ok"
        assert hypr("eval",
                    f'hl.monitor({{output="{output}", mode="1800x1080@60", position="auto", scale=1}})').strip() == "ok"
        wait_for(lambda: (monitor := monitors().get(output, {})).get("width") == 1800
                 and monitor["height"] == 1080 and monitor["scale"] == 1,
                 "virtual output did not apply the reference mode")
        process = subprocess.Popen([executable, "--config", configuration])
        try:
            for name in (*initial_outputs, output):
                bar = wait_for(lambda: check_bar(process, name),
                               f"all-output configuration must map one bar on {name}")
                assert bar["pid"] == process.pid
            assert check_bar(process, output)["h"] == 48
            result = hypr("eval",
                          f'hl.monitor({{output="{output}", mode="1800x1080@60", position="auto", scale=1.5}})')
            if result.strip() != "ok":
                result = hypr("keyword", "monitor", f"{output},1800x1080@60,auto,1.5")
            assert result.strip() == "ok", result
            wait_for(lambda: monitors().get(output, {}).get("scale") == 1.5,
                     "virtual output did not apply fractional scale")
            fractional = wait_for(lambda: check_bar(process, output),
                                  "fractional scaling did not apply the logical work-area reservation")
            assert fractional["h"] == 32

            assert hypr("output", "remove", output).strip() == "ok"
            wait_for(lambda: output not in monitors(), "second output was not removed")
            for name in initial_outputs:
                wait_for(lambda: check_bar(process, name),
                         f"bar disappeared from {name} after the second output was removed")
        finally:
            process.terminate()
            process.wait(timeout=5)
            if output in monitors():
                hypr("output", "remove", output)

    print("Panel output lifecycle passed.")


if __name__ == "__main__":
    main()
