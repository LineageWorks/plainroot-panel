"""Test the fallback StatusNotifier watcher on a disposable session bus."""

import subprocess
import sys
import time

KDE = "org.kde.StatusNotifierWatcher"
FREEDESKTOP = "org.freedesktop.StatusNotifierWatcher"
WATCHER = "/StatusNotifierWatcher"
ITEM = "org.plainroot.Panel.MockItem"


def gdbus(destination, path, method, *arguments, check=True):
    return subprocess.run(
        ["gdbus", "call", "--session", "--dest", destination, "--object-path", path,
         "--method", method, *arguments],
        check=check, capture_output=True, text=True, timeout=3,
    )


def owner(service):
    result = gdbus("org.freedesktop.DBus", "/org/freedesktop/DBus",
                   "org.freedesktop.DBus.GetNameOwner", service, check=False)
    return result.stdout.strip() if result.returncode == 0 else ""


def property_value(watcher, property_name):
    return gdbus(watcher, WATCHER, "org.freedesktop.DBus.Properties.Get",
                 watcher, property_name).stdout.strip()


def wait_for(predicate, message):
    deadline = time.monotonic() + 4
    while time.monotonic() < deadline:
        result = predicate()
        if result:
            return result
        time.sleep(0.05)
    raise AssertionError(message)


def fixture(executable, mode):
    process = subprocess.Popen(
        [executable, mode], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    unique_name = process.stdout.readline().strip()
    assert unique_name.startswith(":"), (mode, process.poll())
    return process, unique_name


def stop(process):
    process.stdin.close()
    assert process.wait(timeout=3) == 0


def main():
    children = []
    external, name = fixture(sys.argv[2], "external")
    children.append(external)
    probe = subprocess.Popen([sys.argv[1]])
    try:
        time.sleep(0.3)
        assert probe.poll() is None
        assert name in owner(KDE) and not owner(FREEDESKTOP)
        stop(external)
        fallback = wait_for(
            lambda: (kde := owner(KDE)) and kde == owner(FREEDESKTOP) and kde,
            "fallback did not claim both watcher names")
        assert name not in fallback
        assert property_value(KDE, "ProtocolVersion") == "(<0>,)"
        assert property_value(KDE, "IsStatusNotifierHostRegistered") == "(<false>,)"

        item, unique = fixture(sys.argv[2], "item")
        children.append(item)
        for watcher in (KDE, FREEDESKTOP):
            registered = property_value(watcher, "RegisteredStatusNotifierItems")
            assert registered.count(unique + "/CustomItem") == 1, registered
            assert ITEM + "/StatusNotifierItem" in registered, registered

        forged = gdbus(KDE, WATCHER, KDE + ".RegisterStatusNotifierItem", ITEM, check=False)
        assert forged.returncode != 0 and "AccessDenied" in forged.stderr

        host, _ = fixture(sys.argv[2], "host")
        children.append(host)
        assert property_value(KDE, "IsStatusNotifierHostRegistered") == "(<true>,)"
        stop(host)
        wait_for(lambda: property_value(KDE, "IsStatusNotifierHostRegistered") == "(<false>,)",
                 "watcher kept a disconnected host")

        item.stdin.write("release\n")
        item.stdin.flush()
        wait_for(lambda: ITEM not in property_value(KDE, "RegisteredStatusNotifierItems"),
                 "watcher kept an item whose public service was lost")
        assert unique + "/CustomItem" in property_value(KDE, "RegisteredStatusNotifierItems")
        stop(item)
        wait_for(lambda: unique not in property_value(KDE, "RegisteredStatusNotifierItems"),
                 "watcher kept a disconnected item")
    finally:
        for child in children:
            if child.poll() is None:
                stop(child)
        probe.terminate()
        probe.wait(timeout=3)

    print("Watcher ownership, registration, and disconnect handling passed.")


if __name__ == "__main__":
    main()
