#!/usr/bin/env python3
"""Installs Sonde and checks an application can use it through find_package (design 0025).

    python3 tests/package_test.py <build-dir> [<build-dir> ...]

Each build directory (already built) is installed into the same prefix: give a Debug and
a Release build to check that both configurations can share one, as on Windows. Then:

  * the prefix is moved, to check the install is relocatable
  * tests/package is configured and built against it, once per configuration installed,
    with find_package(Sonde <major.minor> REQUIRED COMPONENTS Widgets Quick)
  * the application runs, and the installed sonde-bridge reaches it: app_info answers
  * the installed sonde computes the same instance key as the application (so it
    found the installed word list)
  * a component that doesn't exist, and an older minor version, are refused

Uses only the standard library.
"""

import json
import os
import queue
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = ".exe" if os.name == "nt" else ""

failures = 0


def check(cond, what):
    global failures
    print(("  ok   " if cond else "  FAIL ") + what, flush=True)
    if not cond:
        failures += 1


def run(command, **kwargs):
    """Runs command; returns (status, output)."""
    result = subprocess.run(command, capture_output=True, text=True, **kwargs)
    return result.returncode, result.stdout + result.stderr


def cache_value(build, name):
    """A variable's value from build's CMakeCache.txt, or ""."""
    with open(os.path.join(build, "CMakeCache.txt"), encoding="utf-8") as f:
        for line in f:
            if line.startswith(name + ":"):
                return line.split("=", 1)[1].strip()
    return ""


def project_version():
    with open(os.path.join(ROOT, "CMakeLists.txt"), encoding="utf-8") as f:
        m = re.search(r"project\(Sonde\s+VERSION\s+(\d+)\.(\d+)\.(\d+)", f.read())
    return int(m.group(1)), int(m.group(2))


def line_reader(stream):
    """A function returning stream's next line, or None at its end or after timeout seconds."""
    lines = queue.Queue()

    def pump():
        for line in stream:
            lines.put(line)
        lines.put(None)
    threading.Thread(target=pump, daemon=True).start()

    def next_line(timeout):
        try:
            return lines.get(timeout=max(0.0, timeout))
        except queue.Empty:
            return None
    return next_line


def app_info_through_bridge(bridge, name):
    """(app_info's structured result or None, what the bridge wrote to stderr), asked through
    sonde-bridge on local socket name."""
    proc = subprocess.Popen([bridge, "--wait", "--wait-timeout", "20", name], stdin=subprocess.PIPE,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    info = None
    try:
        for message in ({"jsonrpc": "2.0", "id": 1, "method": "initialize",
                         "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                                    "clientInfo": {"name": "package-test", "version": "1"}}},
                        {"jsonrpc": "2.0", "method": "notifications/initialized"},
                        {"jsonrpc": "2.0", "id": 2, "method": "tools/call",
                         "params": {"name": "app_info", "arguments": {}}}):
            proc.stdin.write(json.dumps(message) + "\n")
        proc.stdin.flush()
        next_line = line_reader(proc.stdout)
        deadline = time.time() + 30
        while time.time() < deadline:
            line = next_line(deadline - time.time())
            if not line:
                break
            reply = json.loads(line)
            if reply.get("id") == 2:
                info = reply.get("result", {}).get("structuredContent")
                break
    except BrokenPipeError:
        pass  # the bridge exited: its stderr says why
    finally:
        try:
            proc.stdin.close()
        except BrokenPipeError:
            pass
        proc.terminate()
        try:
            _, err = proc.communicate(timeout=10)
        except subprocess.TimeoutExpired:
            proc.kill()
            _, err = proc.communicate()
    return info, (err or "").strip()


def refused(prefix, qt_dir, find_args):
    """Whether find_package(Sonde <find_args>) fails, and its output."""
    with tempfile.TemporaryDirectory() as src:
        with open(os.path.join(src, "CMakeLists.txt"), "w", encoding="utf-8") as f:
            f.write("cmake_minimum_required(VERSION 3.24)\nproject(refused LANGUAGES NONE)\n"
                    f"find_package(Sonde {find_args})\n")
        status, out = run(["cmake", "-S", src, "-B", os.path.join(src, "build"),
                           f"-DCMAKE_PREFIX_PATH={prefix}", f"-DQt6_DIR={qt_dir}"])
    return status != 0, out


def main():
    builds = [os.path.abspath(b) for b in sys.argv[1:]] or [os.path.join(ROOT, "build")]
    major, minor = project_version()
    qt_dir = cache_value(builds[0], "Qt6_DIR")
    configs = [cache_value(b, "CMAKE_BUILD_TYPE") or "Debug" for b in builds]

    with tempfile.TemporaryDirectory() as work:
        print("install")
        installed = os.path.join(work, "installed")
        for build in builds:
            status, out = run(["cmake", "--install", build, "--prefix", installed])
            check(status == 0, f"cmake --install {os.path.relpath(build, ROOT)}" + ("" if status == 0 else f": {out}"))
        prefix = os.path.join(work, "moved")
        os.rename(installed, prefix)  # an install must work wherever it ends up
        bindir = os.path.join(prefix, "bin")
        check(os.path.isfile(os.path.join(prefix, "include", "sonde", "server.h"))
              and not any(f.endswith("_p.h") for f in os.listdir(os.path.join(prefix, "include", "sonde"))),
              "public headers installed, private ones not")
        if failures:
            return 1

        print("find_package")
        consumers = {}
        for config in dict.fromkeys(configs):
            out_dir = os.path.join(work, f"consumer-{config}")
            status, out = run(["cmake", "-S", os.path.join(ROOT, "tests", "package"), "-B", out_dir, "-G", "Ninja",
                               f"-DCMAKE_BUILD_TYPE={config}", f"-DCMAKE_PREFIX_PATH={prefix}",
                               f"-DQt6_DIR={qt_dir}", f"-DSONDE_EXPECTED_VERSION={major}.{minor}"])
            check(status == 0, f"configure ({config})" + ("" if status == 0 else f": {out[-3000:]}"))
            if status != 0:
                continue
            status, out = run(["cmake", "--build", out_dir])
            check(status == 0, f"build and link ({config})" + ("" if status == 0 else f": {out[-3000:]}"))
            if status == 0:
                consumers[config] = os.path.join(out_dir, "package-consumer" + EXE)
        if not consumers:
            return 1

        print("run")
        consumer = next(iter(consumers.values()))
        name = f"sonde-package-{os.getpid()}"
        # Shared libraries on Windows are found on PATH: the install's bin/.
        env = dict(os.environ, QT_QPA_PLATFORM="offscreen", SONDE_LOCAL=name,
                   PATH=bindir + os.pathsep + os.environ.get("PATH", ""))
        env.pop("SONDE_HTTP", None)
        app = subprocess.Popen([consumer], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            info, bridge_err = app_info_through_bridge(os.path.join(bindir, "sonde-bridge" + EXE), name)
            info = info or {}
            check(info.get("applicationName") == "package-consumer",
                  "the installed sonde-bridge reaches the application"
                  + ("" if info else f": no answer; the bridge said: {bridge_err[-1500:] or '(nothing)'}"
                     + ("" if app.poll() is None else f"; the application exited with {app.returncode}")))
            key = info.get("instance", "")

            project = os.path.join(work, "project")
            os.makedirs(project)
            os.makedirs(os.path.join(project, ".sonde"))
            with open(os.path.join(project, ".sonde", "config.json"), "w", encoding="utf-8") as f:
                json.dump({"run": [consumer], "local": "x-{instance}"}, f)
            status, out = run([sys.executable, os.path.join(bindir, "sonde"), "endpoint"], cwd=project)
            check(status == 0 and bool(key) and f"x-{key}" in out,
                  f"the installed sonde computes the application's instance key ({key}, for "
                  f"{info.get('executable')}): {out.strip()}")
        finally:
            app.terminate()
            app.wait(10)

        status, out = run([sys.executable, os.path.join(bindir, "sonde"), "--version"])
        check(status == 0 and f"sonde {major}.{minor}" in out, f"the installed sonde knows its version: {out.strip()}")

        print("refusals")
        is_refused, out = refused(prefix, qt_dir, "REQUIRED COMPONENTS Nope")
        check(is_refused and "no such component" in out, "an unknown component is refused, and named")
        if minor > 0:
            is_refused, out = refused(prefix, qt_dir, f"{major}.{minor - 1} REQUIRED")
            check(is_refused, f"{major}.{minor - 1} is refused: 0.x minor releases may change the API")

    print("PASSED" if failures == 0 else f"FAILED ({failures})")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
