#!/usr/bin/env python3
"""Builds Qt's dev branch from source, then builds and tests Sonde against it (design 0043).

    python3 tests/qt-next/run.py --work <dir> [--summary <file>]

<dir> holds Qt's sources (qt5.git at dev, with qtbase, qtshadertools and qtdeclarative at
the commits it pins), its build and its install. A second run updates the sources, and
builds Qt again only if a pin changed. Sonde is built in build-qt-next/ in this checkout,
from scratch each run, with warnings not as errors; the warnings are listed instead.

Then the unit tests, the smoke test and the threaded smoke test, each run even when one
before it failed. The summary says which stage failed (Qt's build, Sonde's build, or the
tests), the Qt commits, and the warnings. It is printed, and written as Markdown to
--summary, or to $GITHUB_STEP_SUMMARY on GitHub Actions. The exit status is 0 only if
everything passed.

Linux or macOS, with git, CMake, Ninja and a C++ compiler on PATH. A build of Qt takes
one to three hours, and about 10 GB of disk.
"""

import argparse
import json
import os
import pathlib
import platform
import re
import shutil
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
QT5 = "https://code.qt.io/qt/qt5.git"
BRANCH = "dev"
MODULES = ("qtbase", "qtshadertools", "qtdeclarative")
SONDE_BUILD = ROOT / "build-qt-next"
# What Sonde doesn't need, as the TSan image leaves it out (tests/tsan/Dockerfile): the tests
# run on the offscreen platform, where Qt Quick draws with its software renderer.
LINUX_OPTIONS = ("-no-opengl", "-no-xcb", "-no-dbus", "-no-glib", "-no-openssl",
                 "-qt-zlib", "-qt-libpng", "-qt-libjpeg", "-qt-pcre", "-qt-harfbuzz",
                 "-qt-doubleconversion")


def log(message):
    print(f"== {message}", flush=True)


def run(command, cwd=None, env=None, capture=False):
    """Runs command; with capture, returns (success, output), else success. Output shows as
    it comes when not captured."""
    log(" ".join(str(c) for c in command))
    if capture:
        result = subprocess.run(command, cwd=cwd, env=env, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True, errors="replace")
        return result.returncode == 0, result.stdout
    return subprocess.run(command, cwd=cwd, env=env).returncode == 0


def git(*args, cwd):
    return subprocess.run(["git", *args], cwd=cwd, check=True, capture_output=True,
                          text=True).stdout.strip()


def fetch(work):
    """qt5.git at dev, and the modules at its pins; returns {repository: commit}."""
    source = work / "qt5"
    if not (source / ".git").exists():
        if not run(["git", "clone", "--depth", "1", "--branch", BRANCH, QT5, str(source)]):
            return None
    elif not (run(["git", "fetch", "--depth", "1", "origin", BRANCH], cwd=source)
              and run(["git", "reset", "--hard", "FETCH_HEAD"], cwd=source)):
        return None
    if not run(["git", "submodule", "update", "--init", "--depth", "1", "--force", *MODULES],
               cwd=source):
        return None
    pins = {"qt5": git("rev-parse", "HEAD", cwd=source)}
    for module in MODULES:
        pins[module] = git("rev-parse", "HEAD", cwd=source / module)
    return pins


def build_qt(work, pins):
    """Builds and installs Qt into <work>/qt, unless that is a build of the same pins."""
    prefix, stamp = work / "qt", work / "qt" / "sonde-pins.json"
    if stamp.exists() and json.loads(stamp.read_text()) == pins:
        log("Qt is already built at these commits")
        return True
    build = work / "qt-build"
    for directory in (build, prefix):
        shutil.rmtree(directory, ignore_errors=True)
    build.mkdir(parents=True)
    options = ["-prefix", str(prefix), "-release", "-nomake", "tests", "-nomake", "examples",
               "-submodules", ",".join(MODULES)]
    if platform.system() == "Linux":
        options += LINUX_OPTIONS
    if not (run([str(work / "qt5" / "configure"), *options], cwd=build)
            and run(["cmake", "--build", ".", "--parallel"], cwd=build)
            and run(["cmake", "--install", "."], cwd=build)):
        return False
    stamp.write_text(json.dumps(pins, indent=2) + "\n")
    shutil.rmtree(build, ignore_errors=True)  # a few GB, not needed once installed
    return True


WARNING = re.compile(r"^(\S+?):\d+(?::\d+)?: warning: (.*)$")


def build_sonde(prefix):
    """Configures and builds Sonde against prefix; returns (success, its warnings, sorted and
    without repeats, with paths relative to this checkout)."""
    shutil.rmtree(SONDE_BUILD, ignore_errors=True)
    configured, output = run(
        ["cmake", "-S", str(ROOT), "-B", str(SONDE_BUILD), "-G", "Ninja",
         "-DCMAKE_BUILD_TYPE=Debug", f"-DCMAKE_PREFIX_PATH={prefix}",
         "--compile-no-warning-as-error"], capture=True)
    built = False
    if configured:
        built, build_output = run(["cmake", "--build", str(SONDE_BUILD)], capture=True)
        output += build_output
    print(output[-20000:] if not configured or not built else "", end="")
    warnings = set()
    for line in output.splitlines():
        match = WARNING.match(line.strip())
        if match:
            path = match.group(1)
            if path.startswith(str(ROOT) + "/"):
                path = path[len(str(ROOT)) + 1:]
            warnings.add(f"{path}: {match.group(2)}")
    return configured and built, sorted(warnings)


def test():
    """The unit tests, the smoke test and the threaded smoke test, each run; returns the names
    of those that failed."""
    env = dict(os.environ, SONDE_BUILD_DIR=SONDE_BUILD.name, QT_QPA_PLATFORM="offscreen",
               QT_QUICK_BACKEND="software")
    return [command for command in ("unit", "smoke", "smoke-threaded")
            if not run([sys.executable, str(ROOT / "tools" / "check.py"), command], env=env)]


def summary(pins, stage, failed, warnings, minutes):
    lines = ["# Sonde against Qt's next release (design 0043)", ""]
    if stage == "fetch":
        lines.append("**Failed: getting Qt's sources.**")
    elif stage == "qt":
        lines.append("**Failed: Qt's own build.** Qt's `dev` is broken, or needs something "
                     "this machine lacks. Nothing to do in Sonde unless it lasts.")
    elif stage == "sonde":
        lines.append("**Failed: Sonde's build.** Look at the Qt commits since the last good run.")
    elif failed:
        lines.append(f"**Failed: the tests ({', '.join(failed)}).** Look at the Qt commits "
                     "since the last good run.")
    else:
        lines.append("**Passed.**")
    lines += ["", f"Took {minutes:.0f} minutes.", ""]
    if pins:
        lines += ["| Repository | Commit |", "|---|---|"]
        for name, commit in pins.items():
            lines.append(f"| {name} | [`{commit[:12]}`](https://code.qt.io/cgit/qt/{name}.git/"
                         f"commit/?id={commit}) |")
        lines.append("")
    if stage not in ("fetch", "qt"):
        lines.append(f"### Compiler warnings ({len(warnings)})")
        lines.append("")
        lines += [f"- `{w}`" for w in warnings[:100]] or ["None."]
        if len(warnings) > 100:
            lines.append(f"- and {len(warnings) - 100} more")
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--work", required=True, type=pathlib.Path,
                        help="directory for Qt's sources, build and install")
    parser.add_argument("--summary", type=pathlib.Path,
                        default=os.environ.get("GITHUB_STEP_SUMMARY"),
                        help="file to append the Markdown summary to")
    args = parser.parse_args()
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)

    start = time.monotonic()
    stage, failed, warnings = None, [], []
    pins = fetch(work)
    if pins is None:
        stage = "fetch"
    elif not build_qt(work, pins):
        stage = "qt"
    else:
        built, warnings = build_sonde(work / "qt")
        if not built:
            stage = "sonde"
        else:
            failed = test()

    text = summary(pins, stage, failed, warnings, (time.monotonic() - start) / 60)
    print(text)
    if args.summary:
        with open(args.summary, "a", encoding="utf-8") as file:
            file.write(text)
    return 1 if stage or failed else 0


if __name__ == "__main__":
    sys.exit(main())
