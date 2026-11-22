"""Measure an existing panel or run a replay in an isolated Hyprland session."""

import argparse
from contextlib import ExitStack, contextmanager
from itertools import cycle
import json
import os
from pathlib import Path
import subprocess
import threading
import time

from output_lifecycle import check_bar, hypr, monitors, wait_for


def proc_fields(path):
    fields = {}
    for line in path.read_text().splitlines():
        name, separator, value = line.partition(":")
        if separator:
            fields[name] = value.strip()
    return fields


def cpu_ticks(path):
    fields = path.read_text().rsplit(")", 1)[1].split()
    return int(fields[11]) + int(fields[12])


def thread_snapshot(process):
    threads = {}
    for task in process.joinpath("task").iterdir():
        try:
            status = proc_fields(task / "status")
            threads[task.name] = {
                "name": status["Name"],
                "ticks": cpu_ticks(task / "stat"),
                "switches": sum(int(status[key]) for key in
                                ("voluntary_ctxt_switches", "nonvoluntary_ctxt_switches")),
            }
        except (FileNotFoundError, ProcessLookupError):
            pass
    return threads


def memory(process):
    fields = proc_fields(process / "smaps_rollup")
    keys = ("Rss", "Pss", "Pss_Anon", "Pss_File", "Private_Clean", "Private_Dirty")
    return {key: int(fields[key].split()[0]) for key in keys}


def measure(pid, seconds, profile):
    process = Path(f"/proc/{pid}")
    first_memory = memory(process)
    first_threads = thread_snapshot(process)
    start_time = time.monotonic()
    start_ticks = last_ticks = cpu_ticks(process / "stat")
    last_time = start_time
    peak = 0.0
    frequency = os.sysconf("SC_CLK_TCK")
    # One-second samples give comparable peaks without turning the benchmark into a busy poll.
    for second in range(1, seconds + 1):
        time.sleep(max(0.0, start_time + second - time.monotonic()))
        now = time.monotonic()
        ticks = cpu_ticks(process / "stat")
        peak = max(peak, (ticks - last_ticks) * 100 / (frequency * (now - last_time)))
        last_time, last_ticks = now, ticks
    elapsed = last_time - start_time
    workers = []
    for tid, final in thread_snapshot(process).items():
        initial = first_threads.get(tid, {"ticks": 0, "switches": 0})
        workers.append({"tid": int(tid), "name": final["name"],
                        "cpu_percent": round((final["ticks"] - initial["ticks"]) * 100 /
                                             (frequency * elapsed), 2),
                        "context_switches": final["switches"] - initial["switches"]})
    result = {"seconds": round(elapsed, 2),
              "cpu_percent_one_core": round((last_ticks - start_ticks) * 100 /
                                           (frequency * elapsed), 2),
              "peak_cpu_percent_one_core": round(peak, 2),
              "memory_start_kib": first_memory, "memory_end_kib": memory(process),
              "threads": sorted(workers, key=lambda thread: thread["cpu_percent"], reverse=True)}
    if profile is not None:
        result["toolkit_profile"] = str(profile)
        with profile.open() as log:
            timestamps = (int(line.split("steady_ns=", 1)[1].split()[0]) for line in log
                          if line.startswith("plainroot-toolkit-frame event=submit "))
            result["frames"] = sum(start_time <= timestamp / 1e9 <= last_time
                                   for timestamp in timestamps)
    return result


@contextmanager
def running(arguments, **kwargs):
    with subprocess.Popen(arguments, **kwargs) as process:
        try:
            yield process
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    process.kill()


@contextmanager
def title_replay(build):
    with running([build / "plainroot-panel-title-window"], stdin=subprocess.PIPE,
                 text=True) as frame:
        window = wait_for(lambda: next((entry for entry in json.loads(hypr("-j", "clients"))
                                        if entry.get("pid") == frame.pid), None),
                          "title fixture did not map")
        address = window["address"]
        assert hypr("dispatch", f'hl.dsp.focus({{window="address:{address}"}})').strip() == "ok"
        stop = threading.Event()

        def send_titles():
            for number in cycle((0, 1)):
                if stop.is_set() or frame.poll() is not None:
                    return
                frame.stdin.write(f"Panel benchmark title {number}\n")
                frame.stdin.flush()
                stop.wait(0.05)

        worker = threading.Thread(target=send_titles)
        worker.start()
        try:
            yield
        finally:
            stop.set()
            worker.join()
            if frame.poll() is not None:
                raise RuntimeError("title fixture stopped during benchmark")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, help="panel build directory for a nested replay")
    parser.add_argument("--binary", type=Path, help="alternative panel binary for A/B comparison")
    parser.add_argument("--pid", type=int, help="measure an existing panel in the host session")
    parser.add_argument("--seconds", type=int, default=65)
    parser.add_argument("--runs", type=int, default=3)
    parser.add_argument("--profile", type=Path, help="write a separate Toolkit profiling run")
    parser.add_argument("--workload", choices=["idle", "title"], default="idle")
    parser.add_argument("--outputs", type=int, choices=[1, 2], default=1)
    args = parser.parse_args()
    if args.seconds < 1 or args.runs < 1 or bool(args.build) == bool(args.pid):
        parser.error("provide either --build or --pid, with positive --seconds and --runs")
    if args.profile and args.runs != 1:
        parser.error("a profiling file holds one run, use --runs 1")
    if args.pid:
        if args.profile or args.workload != "idle":
            parser.error("a profiled or scripted replay requires --build")
        for run in range(1, args.runs + 1):
            print(json.dumps({"pid": args.pid, "run": run, **measure(args.pid, args.seconds, None)}),
                  flush=True)
        return

    runtime = os.environ.get("XDG_RUNTIME_DIR")
    if not runtime or runtime != os.environ.get("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR"):
        parser.error("launch a replay inside a private PlainrootDE debug session")
    source = Path(__file__).resolve().parents[1]
    build = args.build.resolve()
    binary = (args.binary or build / "plainroot-panel").resolve()
    with ExitStack() as session:
        if args.outputs == 2 and len(monitors()) == 1:
            output = "plainroot-panel-performance"
            assert hypr("output", "create", "headless", output).strip() == "ok"
            session.callback(hypr, "output", "remove", output)
        outputs = {name: {key: item[key] for key in ("width", "height", "scale", "refreshRate")}
                   for name, item in monitors().items()}
        if len(outputs) != args.outputs:
            parser.error(f"expected {args.outputs} outputs, found {len(outputs)}")
        env = {**os.environ, "DBUS_SYSTEM_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"],
               "PULSE_SERVER": f"unix:{runtime}/no-pulse",
               "PLAINROOT_PROFILE_RENDER": "1" if args.profile else "0"}
        for run in range(1, args.runs + 1):
            with ExitStack() as stack:
                profile = stack.enter_context(args.profile.open("w")) if args.profile else None
                panel = stack.enter_context(running([binary, "--config", source / "examples/config.lua"],
                                                     stderr=profile, env=env))
                for output in outputs:
                    wait_for(lambda: check_bar(panel, output),
                             f"panel did not map on {output}")
                time.sleep(3)
                if args.workload == "title":
                    stack.enter_context(title_replay(build))
                result = measure(panel.pid, args.seconds, args.profile)
                print(json.dumps({"panel": str(binary), "workload": args.workload,
                                  "run": run, "outputs": outputs, **result}), flush=True)


if __name__ == "__main__":
    main()
