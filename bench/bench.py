#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0
"""Measures ord against the phase 0 gates.

    bench/bench.py startup memory typing scrolling idle
    bench/bench.py --weston startup            # in a private headless compositor
    bench/bench.py --backend opengl,vulkan,software --text qt,native,curve typing

Without --weston, windows open in the current session. Typing and scrolling use a
generated 100 MB file in bench/data, which is not committed.
"""

import argparse
import contextlib
import json
import os
import pathlib
import signal
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
SMALL = ROOT / "src/core/text_buffer.cpp"
LARGE = ROOT / "bench/data/large.txt"
LARGE_BYTES = 100_000_000

BACKENDS = {
    "opengl": {"QSG_RHI_BACKEND": "opengl"},
    "vulkan": {"QSG_RHI_BACKEND": "vulkan"},
    "software": {"QT_QUICK_BACKEND": "software"},
    "default": {},
}


def summary(values):
    values = sorted(values)
    if not values:
        return {"n": 0}
    return {
        "n": len(values),
        "median": round(statistics.median(values), 2),
        "min": round(values[0], 2),
        "p95": round(values[min(len(values) - 1, int(len(values) * 0.95))], 2),
        "max": round(values[-1], 2),
    }


def show(title, stats):
    print(f"  {title:34}" + "  ".join(f"{key} {value}" for key, value in stats.items()), flush=True)


def make_large_file():
    if LARGE.exists() and LARGE.stat().st_size >= LARGE_BYTES:
        return
    LARGE.parent.mkdir(exist_ok=True)
    words = "ord är en snabb editor for text and code with åäö – 漢字 return value; // comment".split()
    lines, size, index = [], 0, 0
    while size < 1_000_000:
        count = index * 7 % 14
        line = " " * (index % 4 * 4) + " ".join(words[(index + i * i) % len(words)] for i in range(count)) + "\n"
        lines.append(line)
        size += len(line.encode())
        index += 1
    block = "".join(lines).encode()
    with LARGE.open("wb") as file:
        for _ in range(LARGE_BYTES // len(block) + 1):
            file.write(block)


@contextlib.contextmanager
def weston(scale):
    """A private compositor that draws to memory with the real GPU."""
    name = f"ord-bench-{os.getpid()}"
    process = subprocess.Popen(
        ["weston", "--backend=headless", "--renderer=gl", "--width=1128", "--height=752",
         f"--scale={scale}", f"--socket={name}", "--no-config", "--idle-time=0"],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        socket = pathlib.Path(os.environ["XDG_RUNTIME_DIR"], name)
        for _ in range(100):
            if socket.exists():
                break
            time.sleep(0.05)
        time.sleep(0.5)
        yield {"WAYLAND_DISPLAY": name}
    finally:
        process.terminate()
        process.wait()


class Runner:
    def __init__(self, binary, environment):
        self.binary = binary
        self.environment = environment
        self.private = tempfile.TemporaryDirectory(prefix="ord-bench-")

    def start(self, file, **extra):
        # Never the settings or the unsaved text of the user.
        private = {"XDG_STATE_HOME": f"{self.private.name}/state", "XDG_CONFIG_HOME": f"{self.private.name}/config"}
        environment = {**os.environ, **private, **self.environment, **extra}
        environment["ORD_BENCH_EDIT"] = "1"  # the answer for a large file
        environment["ORD_TRACE_STARTUP"] = str(time.clock_gettime_ns(time.CLOCK_MONOTONIC))
        return subprocess.Popen([self.binary, file], env=environment, stderr=subprocess.PIPE, text=True)

    def run(self, file, scenario):
        process = self.start(file, ORD_BENCH=scenario)
        try:
            _, output = process.communicate(timeout=60)
        except subprocess.TimeoutExpired:
            process.kill()
            raise
        if process.returncode != 0:
            sys.exit(f"ord failed with {process.returncode}:\n{output}")
        return [line.split() for line in output.splitlines()]


def startup(runner, runs):
    marks = {}
    for index in range(runs + 1):
        for line in runner.run(SMALL, "startup"):
            if line[0] == "ord-trace" and index > 0:  # the first run warms the caches
                marks.setdefault(line[1], []).append(float(line[2]))
        time.sleep(0.1)
    result = {name: summary(values) for name, values in marks.items()}
    for name, stats in result.items():
        show(f"{name} (ms)", stats)
    return result


def pss(pid):
    total = {}
    for line in pathlib.Path(f"/proc/{pid}/smaps_rollup").read_text().splitlines()[1:]:
        key, value, _ = line.split()
        total[key.rstrip(":")] = int(value) / 1024
    return total


def graphics_memory(pid):
    """Memory of the GPU driver, which is not part of PSS, from the kernel's per-client counters."""
    clients = {}
    for path in pathlib.Path(f"/proc/{pid}/fdinfo").iterdir():
        with contextlib.suppress(OSError):
            fields = dict(line.split(":", 1) for line in path.read_text().splitlines() if ":" in line)
            if "drm-client-id" in fields:
                clients[fields["drm-client-id"]] = sum(
                    int(value.split()[0]) / 1024 for key, value in fields.items()
                    if key.startswith("drm-resident-") or key.startswith("drm-memory-") and
                    key.replace("memory", "resident") not in fields)
    return sum(clients.values())


def memory(runner, runs):
    result = {}
    # Run it for one backend at a time: PSS divides pages between processes that share them.
    for file, name in ((SMALL, "small file"), (LARGE, "100 MB file")):
        seen = []
        for _ in range(3 if name == "small file" else 1):
            process = runner.start(file)
            time.sleep(3)
            seen.append({**pss(process.pid), "Graphics": graphics_memory(process.pid)})
            process.send_signal(signal.SIGTERM)
            process.communicate()
        for key in ("Pss", "Pss_Anon", "Pss_File", "Pss_Shmem", "Graphics"):
            result[f"{name} {key}"] = summary([values[key] for values in seen])
            show(f"{name} {key} (MB)", result[f"{name} {key}"])
    return result


def typing(runner, runs):
    result = {}
    for file, name in ((SMALL, "small file"), (LARGE, "100 MB file")):
        keys = [[float(v) for v in line[1:]] for line in runner.run(file, "typing") if line[0] == "ord-key"]
        for index, column in enumerate(("key handled", "key to swap", "key to screen")):
            values = [key[index] for key in keys if key[index] >= 0]
            if values:
                result[f"{name} {column}"] = summary(values)
                show(f"{name} {column} (ms)", result[f"{name} {column}"])
        for limit in (16.7, 20):
            late = sum(1 for key in keys if key[1] < 0 or key[1] > limit)
            result[f"{name} swap later than {limit} ms"] = {"n": late, "of": len(keys)}
            show(f"{name} swap later than {limit} ms", result[f"{name} swap later than {limit} ms"])
    return result


def scrolling(runner, runs):
    frames = [[float(v) for v in line[1:]] for line in runner.run(LARGE, "scrolling") if line[0] == "ord-frame"]
    result = {"interval": summary([frame[0] for frame in frames]), "work": summary([frame[1] for frame in frames]),
              "dropped": {"n": sum(1 for frame in frames if frame[0] > 25), "of": len(frames)}}
    show("time between frames (ms)", result["interval"])
    show("sync and render work (ms)", result["work"])
    show("intervals over 25 ms", result["dropped"])
    return result


def idle(runner, runs):
    frames = [int(line[1]) for line in runner.run(SMALL, "idle") if line[0] == "ord-idle"]
    print("  frames in each second:", *frames)
    return {"frames per second": frames}


def conditions():
    def output(*command):
        try:
            return subprocess.run(command, capture_output=True, text=True, check=True).stdout.strip()
        except (OSError, subprocess.CalledProcessError):
            return "unknown"
    online = pathlib.Path("/sys/class/power_supply").glob("*/online")
    charging = any(path.read_text().strip() != "0" for path in online)
    return {"commit": output("git", "-C", ROOT, "describe", "--always", "--dirty"),
            "kernel": os.uname().release,
            "power source": "charger" if charging else "battery", "power profile": output("powerprofilesctl", "get"),
            "load": os.getloadavg()[0], "date": time.strftime("%Y-%m-%d %H:%M")}


def main():
    scenarios = {"startup": startup, "memory": memory, "typing": typing, "scrolling": scrolling, "idle": idle}
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("scenario", nargs="+", choices=scenarios)
    parser.add_argument("--binary", default=ROOT / "build/release/src/app/ord")
    parser.add_argument("--backend", default="default", help="comma-separated: " + ", ".join(BACKENDS))
    parser.add_argument("--text", default="", help="comma-separated: qt, native, curve")
    parser.add_argument("--runs", type=int, default=20, help="number of launches for startup")
    parser.add_argument("--weston", action="store_true", help="use a private headless Weston")
    parser.add_argument("--scale", type=int, default=2, help="output scale for --weston")
    parser.add_argument("--json", type=pathlib.Path, help="also write the results to this file")
    options = parser.parse_args()

    make_large_file()
    facts = conditions()
    print(", ".join(f"{key}: {value}" for key, value in facts.items()))
    results = {"conditions": facts}
    with weston(options.scale) if options.weston else contextlib.nullcontext({}) as compositor:
        for backend in options.backend.split(","):
            for text in options.text.split(","):
                environment = {**compositor, **BACKENDS[backend], **({"ORD_TEXT_RENDER": text} if text else {})}
                for scenario in options.scenario:
                    title = " ".join(filter(None, (scenario, backend, text)))
                    print(title)
                    results[title] = scenarios[scenario](Runner(options.binary, environment), options.runs)
    if options.json:
        options.json.write_text(json.dumps(results, indent=1))


if __name__ == "__main__":
    main()
