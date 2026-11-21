"""Exercise the production UPower client over an isolated D-Bus."""

import os
from queue import Empty, Queue
import subprocess
import sys
import threading


def expect(messages, expected):
    try:
        line = messages.get(timeout=4)
    except Empty as error:
        raise AssertionError(f"no update received while waiting for {expected!r}") from error
    assert line == expected, (line, expected)


def fixture(executable):
    process = subprocess.Popen(
        [executable], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
    )
    assert process.stdout.readline().strip() == "ready"
    return process


def main():
    assert "DBUS_SESSION_BUS_ADDRESS" in os.environ
    env = {**os.environ, "DBUS_SYSTEM_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"]}
    client = subprocess.Popen([sys.argv[1]], stdout=subprocess.PIPE, text=True, env=env)
    messages = Queue()

    def collect():
        for line in client.stdout:
            messages.put(line.rstrip("\n"))

    reader = threading.Thread(target=collect, daemon=True)
    reader.start()
    source = None
    try:
        source = fixture(sys.argv[2])
        expect(messages, "discharging 72 battery")
        for action, expected in [
            ("charge", "charging 81 AC"),
            ("unknown", "battery -1 AC"),
            ("paused", "paused 80 AC"),
            ("empty", "empty 0 battery"),
            ("remove", "mains -1 AC"),
        ]:
            source.stdin.write(action + "\n")
            source.stdin.flush()
            expect(messages, expected)

        source.stdin.close()
        assert source.wait(timeout=4) == 0
        source = None
        expect(messages, "unavailable -1 unknown")
        source = fixture(sys.argv[2])
        expect(messages, "discharging 72 battery")
    finally:
        client.terminate()
        client.wait(timeout=4)
        reader.join(timeout=1)
        if source is not None:
            source.stdin.close()
            source.wait(timeout=4)

    print("UPower state changes, device removal, and daemon restart passed.")


if __name__ == "__main__":
    main()
