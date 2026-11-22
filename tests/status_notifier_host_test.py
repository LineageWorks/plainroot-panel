"""Exercise the panel's tray host against watcher and item processes."""

import os
from pathlib import Path
import selectors
import subprocess
import sys
import tempfile

from status_notifier_watcher_test import KDE, FREEDESKTOP, owner, property_value, wait_for


def next_line(process):
    with selectors.DefaultSelector() as selector:
        selector.register(process.stdout, selectors.EVENT_READ)
        assert selector.select(4), "timed out waiting for tray event"
        line = process.stdout.readline()
        assert line, process.poll()
        return line.strip().decode()


def command(process, value):
    process.stdin.write((value + "\n").encode())
    process.stdin.flush()
    assert next_line(process) == "updated"


def main():
    processes = []

    def start(binary, *args, **kwargs):
        process = subprocess.Popen([binary, *args], stdin=subprocess.PIPE,
                                   stdout=subprocess.PIPE, bufsize=0, **kwargs)
        processes.append(process)
        return process

    try:
        watcher = start(sys.argv[1])
        wait_for(lambda: owner(KDE) and owner(FREEDESKTOP), "watcher not ready")
        # Publish the item before the host so startup exercises enumeration.
        item = start(sys.argv[3], "freedesktop")
        assert next_line(item) == "ready"
        host = start(sys.argv[2])
        assert next_line(host) == "Fixture 32x16 241 36 67 255 normal"
        assert next_line(item) == "Activate 123 36"
        wait_for(lambda: property_value(KDE, "IsStatusNotifierHostRegistered") == "(<true>,)",
                 "host did not register with existing watcher")

        command(item, "blue")
        assert next_line(host) == "Fixture 32x16 27 81 227 192 normal"
        command(item, "large")
        assert next_line(host) == "Fixture 128x64 27 81 227 192 normal"
        command(item, "small")
        assert next_line(host) == "Fixture 32x16 27 81 227 192 normal"
        command(item, "passive")
        assert next_line(host) == "empty"
        command(item, "active")
        assert next_line(host) == "Fixture 32x16 27 81 227 192 normal"
        item.stdin.write(b"reads\n")
        full_reads = next_line(item)
        command(item, "menu")
        assert next_line(host) == "Fixture 32x16 27 81 227 192 menu"
        assert next_line(item) == "ContextMenu 345 -20"
        item.stdin.write(b"reads\n")
        assert next_line(item) == full_reads, "a property delta must not fetch the entire item"

        watcher.terminate()
        watcher.wait(timeout=3)
        assert next_line(host) == "empty"
        start(sys.argv[1])
        wait_for(lambda: owner(KDE) and owner(FREEDESKTOP), "watcher did not restart")
        wait_for(lambda: property_value(KDE, "IsStatusNotifierHostRegistered") == "(<true>,)",
                 "host did not register again")
        command(item, "register")
        assert next_line(host) == "Fixture 32x16 27 81 227 192 menu"
        item.stdin.close()
        assert item.wait(timeout=3) == 0
        assert next_line(host) == "empty"

        with tempfile.TemporaryDirectory() as data:
            theme = Path(data) / "icons/hicolor"
            (theme / "scalable/apps").mkdir(parents=True)
            (theme / "index.theme").write_text(
                "[Icon Theme]\nName=Hicolor\nDirectories=scalable/apps\n"
                "[scalable/apps]\nSize=32\nType=Scalable\nMinSize=16\nMaxSize=64\n")
            (theme / "scalable/apps/tray-fixture.svg").write_text(
                '<svg xmlns="http://www.w3.org/2000/svg" width="32" height="32">'
                '<rect width="32" height="32" fill="#279966"/></svg>')
            host.terminate()
            host.wait(timeout=3)
            host = start(sys.argv[2], env={**os.environ, "XDG_DATA_HOME": data})
            item = start(sys.argv[3], "kde", "tray-fixture")
            assert next_line(item) == "ready"
            assert next_line(host) == "Fixture 32x32 39 153 102 255 normal"
            assert next_line(item) == "Activate 123 36"

        item.stdin.close()
        assert item.wait(timeout=3) == 0
        host.terminate()
        host.wait(timeout=3)
        item = start(sys.argv[3], "native-menu")
        assert next_line(item) == "ready"
        host = start(sys.argv[2], "native-menu")
        assert next_line(item) == "opened 0"
        assert next_line(item) == "about 0"
        assert next_line(host) == "1 1 0 0 0 1 Open _file"
        assert next_line(host) == "2 0 0 0 0 1 Disabled"
        assert next_line(host) == "3 1 1 0 0 1"
        assert next_line(host) == "4 1 0 1 0 1 Options خيارات"
        command(item, "change-menu")
        assert next_line(host) == "1 1 0 0 0 1 Open updated"
        for _ in range(3):
            next_line(host)
        assert next_line(item) == "closed 0"
        assert next_line(item) == "opened 4"
        assert next_line(item) == "about 4"
        assert next_line(host) == "5 1 0 0 1 1 Enabled"
        assert next_line(host) == "6 1 0 0 2 1 Mode"
        assert next_line(item) == "clicked 5"
        assert next_line(item) == "closed 4"
        item.stdin.close()
        assert item.wait(timeout=3) == 0
        assert next_line(host) == "empty"
        print("Tray registration, icon decoding, activation, and watcher recovery passed.")
    finally:
        for process in reversed(processes):
            if process.poll() is None:
                process.terminate()
                process.wait(timeout=3)


if __name__ == "__main__":
    sys.dont_write_bytecode = True
    main()
