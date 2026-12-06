"""Exercise panel volume controls with a private PulseAudio mixer."""

import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from hyprland_live_test import network_span, hypr, screenshot, wait_for
from status_notifier_host_test import next_line


def main():
    if len(sys.argv) != 3:
        raise SystemExit("Usage: volume_live_test.py PANEL_BUILD LOCALE")
    runtime = os.environ.get("XDG_RUNTIME_DIR")
    if not runtime or runtime != os.environ.get("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR"):
        raise SystemExit("Run this probe inside an isolated PlainrootDE debug session.")

    build, locale = Path(sys.argv[1]).resolve(), sys.argv[2]
    source = Path(__file__).resolve().parents[1]
    output = json.loads(hypr("-j", "monitors"))[0]["name"]
    run_panel = [source.parent / "scripts/run-localized.sh", locale, build / "po",
                 build / "plainroot-panel"]
    with tempfile.TemporaryDirectory(prefix="plainroot-volume-") as directory:
        root = Path(directory)
        socket = root / "native"
        config = root / "pulse.pa"
        config.write_text(f"""load-module module-native-protocol-unix socket={socket} auth-anonymous=1
load-module module-null-sink sink_name=panel_output_a
load-module module-null-sink sink_name=panel_output_b
load-module module-null-source source_name=panel_input_a
load-module module-null-source source_name=panel_input_b
set-default-sink panel_output_a
set-default-source panel_input_a
""")
        env = {
            **os.environ, "LC_ALL": "C", "PULSE_SERVER": f"unix:{socket}",
            "PULSE_RUNTIME_PATH": directory, "PULSE_STATE_PATH": directory,
        }
        # The panel's launcher sets LC_MESSAGES for the requested locale.
        panel_env = {**env, "DBUS_SYSTEM_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"]}
        panel = subprocess.Popen([*run_panel, "--config", source / "examples/config.lua"],
                                 env=panel_env)
        server = None
        power = None
        try:
            power = subprocess.Popen([build / "plainroot-panel-upower-fixture"],
                env=panel_env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
            assert next_line(power) == "ready"

            def pactl(*args):
                return subprocess.check_output(["pactl", *args], env=env, text=True)

            def level(kind, name):
                return int(re.search(r"(\d+)%", pactl(f"get-{kind}-volume", name))[1])

            def muted(kind, name):
                return pactl(f"get-{kind}-mute", name).strip() == "Mute: yes"

            def keyboard(*keys):
                subprocess.run([build / "plainroot-panel-virtual-keyboard", *keys], check=True)

            def volume_region():
                image = screenshot(output)
                # Volume occupies the slot immediately before the network indicator.
                rtl = locale in ("ar", "he")
                start, end = network_span(image, rtl)
                left, right = (end + 3, end + 43) if rtl else (start - 43, start - 3)
                return image.crop((left, 0, right, 36)).tobytes()

            def below_bar():
                image = screenshot(output)
                return image.crop((0, 37, image.width, image.height)).tobytes()

            def configure_levels():
                pactl("set-sink-volume", "panel_output_a", "40%")
                pactl("set-source-volume", "panel_input_a", "60%")
                pactl("set-sink-volume", "panel_output_b", "30%")
                pactl("set-source-volume", "panel_input_b", "0%")

            def activate_panel():
                subprocess.run([*run_panel, "--focus", output], env=panel_env, check=True)
                keyboard("shift-tab", "shift-tab", "shift-tab", "shift-tab")
                keyboard("+", "+")
                wait_for(lambda: level("sink", "panel_output_a") == 50,
                         "rapid increases on the focused volume icon did not accumulate")
                keyboard("-", "-")
                wait_for(lambda: level("sink", "panel_output_a") == 40, "volume decrease failed")
                keyboard("m")
                wait_for(lambda: muted("sink", "panel_output_a"), "focused mute failed")
                keyboard("m")
                wait_for(lambda: not muted("sink", "panel_output_a"), "focused unmute failed")
                keyboard("enter")

            def bar_exists():
                levels = json.loads(hypr("-j", "layers"))[output]["levels"]
                return any(layer["pid"] == panel.pid for layer in levels["2"])

            hypr("dismissnotify")
            wait_for(bar_exists, "the bar did not map")
            # Allow the first bar buffer to appear before saving its baseline.
            image = screenshot(output)
            background = image.getpixel((image.width // 2, 60))
            wait_for(lambda: screenshot(output).getpixel((image.width // 2, 5)) != background,
                     "the first bar frame did not render")
            def start_mixer():
                with (root / "pulse.log").open("a") as log:
                    return subprocess.Popen([
                        "pulseaudio", "-n", "--daemonize=no", "--use-pid-file=no",
                        "--exit-idle-time=-1", "--file", config,
                    ], env=env, stderr=log)

            unavailable = volume_region()
            server = start_mixer()
            wait_for(socket.is_socket, "the private mixer did not start")
            configure_levels()
            wait_for(lambda: volume_region() != unavailable, "the audio indicator did not appear")

            closed = below_bar()
            activate_panel()
            wait_for(lambda: below_bar() != closed, "the Audio tab did not render")
            keyboard("tab", "up")
            wait_for(lambda: level("sink", "panel_output_a") == 41,
                     "the output slider did not change the default sink")
            before_mute = below_bar()
            keyboard("shift-tab", "enter")
            wait_for(lambda: muted("sink", "panel_output_a"), "output mute did not apply")
            wait_for(lambda: below_bar() != before_mute, "output mute did not redraw")
            keyboard("tab", "up")  # The disabled output slider is skipped.
            assert level("sink", "panel_output_a") == 41
            assert level("source", "panel_input_a") == 60
            keyboard("tab", "up")
            wait_for(lambda: level("source", "panel_input_a") == 61,
                     "the input slider did not change the default source")
            before_mute = below_bar()
            keyboard("shift-tab", "enter")
            wait_for(lambda: muted("source", "panel_input_a"), "input mute did not apply")
            wait_for(lambda: below_bar() != before_mute, "input mute did not redraw")
            # Both sliders are disabled. Back-tab from input mute goes to output mute.
            before_unmute = below_bar()
            keyboard("shift-tab", "enter")
            wait_for(lambda: not muted("sink", "panel_output_a"), "output did not unmute")
            wait_for(lambda: below_bar() != before_unmute, "output unmute did not redraw")
            keyboard("tab", "up")
            wait_for(lambda: level("sink", "panel_output_a") == 42,
                     "unmuting did not restore the output slider at its previous level")

            previous_levels = below_bar()
            pactl("set-default-sink", "panel_output_b")
            pactl("set-default-source", "panel_input_b")
            # The visible controls should refresh while their popup stays open.
            wait_for(lambda: below_bar() != previous_levels, "default device changes did not render")
            keyboard("tab", "tab", "up")
            wait_for(lambda: level("source", "panel_input_b") == 1,
                     "input did not follow the new default or adjust from zero")
            keyboard("shift-tab", "shift-tab", "up")
            wait_for(lambda: level("sink", "panel_output_b") == 31,
                     "output did not follow the new default")
            assert level("source", "panel_input_a") == 61
            assert level("sink", "panel_output_a") == 42

            keyboard("escape")
            wait_for(lambda: below_bar() == closed, "Escape did not dismiss the popup")
            keyboard("escape")
            server.terminate()
            server.wait(timeout=5)
            wait_for(lambda: volume_region() == unavailable, "the icon remained without audio")
            server = start_mixer()
            wait_for(socket.is_socket, "the private mixer did not restart")
            wait_for(lambda: volume_region() != unavailable, "the audio indicator did not recover")
            assert panel.poll() is None
            print(f"{locale} {image.width}×{image.height}: output and input volume, independent "
                  "mute with disabled sliders, default-device changes, zero volume, "
                  "and mixer restart passed.")
        except Exception:
            print(f"Panel exit status {panel.poll()}", file=sys.stderr)
            log_path = root / "pulse.log"
            if log_path.exists():
                print(log_path.read_text()[-5000:], file=sys.stderr)
            screenshot(output).save(Path(os.environ["XDG_STATE_HOME"]) / "panel-volume-failure.png")
            raise
        finally:
            if panel.poll() is None:
                panel.terminate()
                panel.wait(timeout=5)
            for child in (server, power):
                if child is not None and child.poll() is None:
                    child.terminate()
                    child.wait(timeout=5)


if __name__ == "__main__":
    main()
