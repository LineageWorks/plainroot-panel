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
    if not monitor or monitor["reserved"] != [0, 36, 0, 0]:
        return None
    by_output = json.loads(hypr("-j", "layers"))
    layers = by_output.get(output, {}).get("levels", {}).get("2", [])
    bars = [layer for layer in layers if layer.get("namespace") == "org.plainroot.Panel"]
    assert len(bars) <= 1, f"duplicate bar on {output}"
    if bars:
        assert bars[0]["y"] == monitor["y"] and bars[0]["h"] == 36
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
                               "one 36px bar must map on the new output")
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
        process = subprocess.Popen([executable, "--config", configuration])
        try:
            for name in (*initial_outputs, output):
                bar = wait_for(lambda: check_bar(process, name),
                               f"all-output configuration must map one bar on {name}")
                assert bar["pid"] == process.pid
            result = hypr("eval",
                          f'hl.monitor({{output="{output}", mode="preferred", position="auto", scale=1.5}})')
            if result.strip() != "ok":
                result = hypr("keyword", "monitor", f"{output},preferred,auto,1.5")
            assert result.strip() == "ok", result
            wait_for(lambda: monitors().get(output, {}).get("scale") == 1.5,
                     "virtual output did not apply fractional scale")
            wait_for(lambda: check_bar(process, output),
                     "fractional scaling changed the 36px reservation")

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
