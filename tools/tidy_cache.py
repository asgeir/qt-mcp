#!/usr/bin/env python3
"""A cache in front of clang-tidy: skips a file whose last check found nothing and
whose input hasn't changed.

run-clang-tidy runs it in place of clang-tidy (cmake/SondeTooling.cmake does that), with
the real one in SONDE_TIDY_CACHE_CLANG_TIDY and the cache in SONDE_TIDY_CACHE_DIR.

A file's key is a hash of: clang-tidy's version, the arguments, every .clang-tidy from the
file's directory up to the root, the file's compile command, and the file preprocessed with
that command, which takes in every header it includes. A file whose check was clean (exit
status 0, no warning or error) is remembered under its key; next time, the same key skips
clang-tidy and prints nothing. Findings are never cached, so a file with any is checked
every time. Anything this can't work out (no compile command, preprocessing fails) runs
clang-tidy as if the cache weren't there. Standard library only.
"""

import hashlib
import json
import os
import pathlib
import shlex
import subprocess
import sys

REAL = os.environ.get("SONDE_TIDY_CACHE_CLANG_TIDY", "clang-tidy")
CACHE = os.environ.get("SONDE_TIDY_CACHE_DIR")


def run_real(args):
    """Runs clang-tidy with args; returns (status, its output)."""
    p = subprocess.run([REAL, *args], capture_output=True, text=True)
    return p.returncode, p.stdout + p.stderr


def option(args, name):
    """The value of -name=VALUE or -name VALUE in args, or None."""
    for i, a in enumerate(args):
        if a.startswith(f"-{name}=") or a.startswith(f"--{name}="):
            return a.split("=", 1)[1]
        if a in (f"-{name}", f"--{name}") and i + 1 < len(args):
            return args[i + 1]
    return None


def compile_entry(build, source):
    """The compile_commands.json entry for source in build, or None."""
    try:
        with open(os.path.join(build, "compile_commands.json"), encoding="utf-8") as f:
            entries = json.load(f)
    except (OSError, ValueError):
        return None
    wanted = os.path.realpath(source)
    for e in entries:
        path = e["file"] if os.path.isabs(e["file"]) else os.path.join(e["directory"], e["file"])
        if os.path.realpath(path) == wanted:
            return e
    return None


def preprocessed(entry, extra):
    """The source of entry preprocessed with its own command (and extra arguments), or None."""
    argv = entry.get("arguments") or shlex.split(entry["command"])
    out, skip = [], False
    for a in argv:
        if skip:
            skip = False
            continue
        if a in ("-o", "-MF", "-MT", "-MQ"):
            skip = True
            continue
        if a in ("-c", "-MD", "-MMD") or a.startswith("-o"):
            continue
        out.append(a)
    # -C keeps comments, so a NOLINT added or removed changes the key; -P drops line markers.
    p = subprocess.run([*out[:1], *extra, *out[1:], "-E", "-C", "-P", "-o", "-"], cwd=entry["directory"],
                       capture_output=True)
    return p.stdout if p.returncode == 0 else None


def configs(source):
    """The contents of every .clang-tidy from source's directory up."""
    found = []
    here = pathlib.Path(source).resolve().parent
    for d in (here, *here.parents):
        f = d / ".clang-tidy"
        if f.is_file():
            found.append(str(f).encode() + b"\0" + f.read_bytes())
    return found


def main():
    args = sys.argv[1:]
    sources = [a for a in args if not a.startswith("-") and a.endswith((".cpp", ".cc", ".cxx", ".c"))]
    build = option(args, "p")
    if not CACHE or len(sources) != 1 or not build:
        os.execvp(REAL, [REAL, *args])  # --version, -list-checks, ...: clang-tidy itself
    source = sources[0]
    entry = compile_entry(build, source)
    extra = [a.split("=", 1)[1] for a in args if a.startswith(("-extra-arg=", "--extra-arg="))]
    before = [a.split("=", 1)[1] for a in args if a.startswith(("-extra-arg-before=", "--extra-arg-before="))]
    text = preprocessed(entry, before + extra) if entry else None
    if text is None:
        os.execvp(REAL, [REAL, *args])

    key = hashlib.sha256()
    for part in (subprocess.run([REAL, "--version"], capture_output=True).stdout,
                 "\0".join(args).encode(), *configs(source), json.dumps(entry, sort_keys=True).encode(),
                 text):
        key.update(hashlib.sha256(part).digest())
    marker = pathlib.Path(CACHE) / key.hexdigest()
    if marker.exists():
        marker.touch()  # still in use: CI drops entries untouched for a month
        return 0

    status, output = run_real(args)
    sys.stdout.write(output)
    if status == 0 and "warning:" not in output and "error:" not in output:
        marker.parent.mkdir(parents=True, exist_ok=True)
        marker.write_text(os.path.relpath(source) + "\n", encoding="utf-8")
    return status


if __name__ == "__main__":
    sys.exit(main())
