"""Exercise the live provider with a private pair of Hyprland-like sockets."""

import json
from pathlib import Path
from queue import Empty, Queue
import select
import socket
import subprocess
import sys
import tempfile
import threading


class Compositor:
    def __init__(self, directory):
        self.directory = directory
        self.control = self.listen(".socket.sock")
        self.events = self.listen(".socket2.sock")
        self.workspace = 1
        self.default_names = {1: "Web", 2: "Work"}
        self.title = "Initial title"
        self.title_workspace = 1
        self.pause_title = threading.Event()
        self.title_requested = threading.Event()
        self.release_title = threading.Event()
        self.layout = "English (US)"
        self.layout_index = 0
        self.stopping = threading.Event()
        self.ready = threading.Event()
        self.activated = Queue()
        self.snapshots = Queue()
        self.client = None
        self.worker = threading.Thread(target=self.serve, daemon=True)
        self.worker.start()

    def listen(self, name):
        listener = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        listener.bind(str(self.directory / name))
        listener.listen()
        return listener

    def send(self, *messages):
        assert self.ready.wait(3)
        for text in messages:
            self.client.sendall(text.encode())

    def reply(self, request):
        if request.startswith("j/"):
            self.snapshots.put(request)
        if request == "j/monitors":
            return [{"id": 1, "name": "test-output", "focused": True,
                     "activeWorkspace": {"id": self.workspace, "name": str(self.workspace)}}]
        if request == "j/workspaces":
            return [{"id": item, "name": str(item), "monitor": "test-output"}
                    for item in (1, 2)] + [{"address": "special:plainroot-debug-test-7", "monitor": "test-output"}]
        if request == "j/workspacerules":
            return [{"workspaceString": str(item), "defaultName": name}
                    for item, name in self.default_names.items()]
        if request == "j/activewindow":
            if self.pause_title.is_set():
                self.title_requested.set()
                self.release_title.wait(2)
                return "null"
            return {"monitor": 1, "title": self.title, "workspace": {"id": self.title_workspace}}
        if request == "j/devices":
            return {"keyboards": [{"main": True, "layout": "us,ara",
                                   "active_keymap": self.layout,
                                   "active_layout_index": self.layout_index}]}
        self.activated.put(request)
        if request == '/dispatch hl.dsp.focus({workspace="\\050"})':
            self.workspace = 2
            self.title_workspace = 2
            self.send("workspacev2>>2,2\n")
            return "ok"
        return "unknown request"

    def serve(self):
        while not self.stopping.is_set():
            ready, _, _ = select.select([self.control, self.events], [], [], 0.05)
            for listener in ready:
                connection, _ = listener.accept()
                if listener is self.events:
                    self.client = connection
                    self.ready.set()
                    continue
                with connection:
                    connection.settimeout(1)
                    request = bytearray()
                    while block := connection.recv(4096):
                        request.extend(block)
                    reply = self.reply(request.decode())
                    text = reply if isinstance(reply, str) else json.dumps(reply, ensure_ascii=False)
                    connection.sendall(text.encode())

    def stop(self):
        self.stopping.set()
        self.worker.join(timeout=2)
        assert not self.worker.is_alive()
        if self.client is not None:
            self.client.close()
        self.control.close()
        self.events.close()
        (self.directory / ".socket.sock").unlink()
        (self.directory / ".socket2.sock").unlink()


def expect(messages, expected, timeout=3):
    try:
        value = messages.get(timeout=timeout)
    except Empty as error:
        raise AssertionError(f"no state received while waiting for {expected!r}") from error
    assert value == expected, (value, expected)


def main():
    with tempfile.TemporaryDirectory(prefix="pr-panel-") as directory:
        path = Path(directory)
        compositor = Compositor(path)
        process = subprocess.Popen(
            [sys.argv[1], path, "test-output", "2"],
            stdout=subprocess.PIPE, text=True,
        )
        messages = Queue()

        def collect():
            for line in process.stdout:
                messages.put(line.rstrip("\n"))

        reader = threading.Thread(target=collect, daemon=True)
        reader.start()
        try:
            expect(messages, "1\tInitial title\tUS\tWeb")
            expect(compositor.activated, '/dispatch hl.dsp.focus({workspace="\\050"})')
            activated = messages.get(timeout=3)
            if activated == "2\t\tUS\tWork":
                expect(messages, "2\tInitial title\tUS\tWork")
            else:
                assert activated == "2\tInitial title\tUS\tWork", activated
            while not compositor.snapshots.empty():
                compositor.snapshots.get_nowait()
            compositor.title = "Edited title"
            compositor.send("windowti", "tlev2>>123,Edited title\n")
            expect(messages, "2\tEdited title\tUS\tWork")
            expect(compositor.snapshots, "j/activewindow")
            assert compositor.snapshots.empty(), "title changes should fetch only the active window"
            compositor.layout = "Arabic"
            compositor.layout_index = 1
            compositor.send("activelayout>>main,Arabic\n")
            expect(messages, "2\tEdited title\tARA\tWork")
            expect(compositor.snapshots, "j/devices")
            assert compositor.snapshots.empty(), "layout changes should fetch only input devices"

            compositor.default_names = {2: "أعمال"}
            compositor.send("configreloaded>>\n")
            expect(messages, "2\tEdited title\tARA\tأعمال")
            compositor.default_names = {}
            compositor.send("configreloaded>>\n")
            expect(messages, "2\tEdited title\tARA\t2")

            # The monitor snapshot reports this new workspace before it appears
            # in the list. A slow title reply must not defer its selection.
            compositor.pause_title.set()
            compositor.workspace = 3
            compositor.send("workspacev2>>3,3\n")
            try:
                assert compositor.title_requested.wait(3), "title request did not arrive"
                expect(messages, "3\t\tARA\t3", timeout=0.2)
            finally:
                compositor.release_title.set()

            compositor.stop()
            compositor = None
            expect(messages, "unavailable")
            compositor = Compositor(path)
            expect(messages, "1\tInitial title\tUS\tWeb")
            # New Hyprland versions assign only an address to a named special
            # workspace. Check its actual dispatch through the provider.
            process.terminate()
            process.wait(timeout=3)
            reader.join(timeout=1)
            process = subprocess.Popen([sys.argv[1], path, "test-output", "special:plainroot-debug-test-7"],
                                       stdout=subprocess.DEVNULL)
            name = "".join(f"\\{ord(char):03d}" for char in "plainroot-debug-test-7")
            expect(compositor.activated, f'/dispatch hl.dsp.workspace.toggle_special("{name}")')
        finally:
            process.terminate()
            process.wait(timeout=3)
            reader.join(timeout=1)
            if compositor is not None:
                compositor.stop()

    print("Hyprland provider snapshot, activation, event, and reconnect checks passed.")


if __name__ == "__main__":
    main()
