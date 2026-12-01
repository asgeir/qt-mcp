"""What the smoke test's parts share: the build directory, ports and names, and the programs."""

import os
import subprocess
import sys

from mcptest import EXE, ROOT, check

BUILD = sys.argv[1] if len(sys.argv) > 1 and not sys.argv[1].startswith("--") else "build"
SHOT = sys.argv[sys.argv.index("--screenshot") + 1] if "--screenshot" in sys.argv else None
PORT = 18765 + os.getpid() % 1000
LOCAL = f"sonde-smoke-{os.getpid()}"
DEMO = "examples/widgets/sonde-widgets-demo"
BRIDGE = "tools/bridge/sonde-bridge"


def program(path):
    """Absolute path of a program in the build directory (with .exe on Windows). Exits with
    what the directory holds instead if it isn't there, which says more than CreateProcess.

    On Windows, qt_standard_project_setup() puts every executable at the top of the build
    directory (next to the DLLs), not in its target's directory, so that is tried too."""
    full = os.path.abspath(os.path.join(BUILD, path)) + EXE
    top = os.path.abspath(os.path.join(BUILD, os.path.basename(path))) + EXE
    if not os.path.isfile(full) and os.name == "nt" and os.path.isfile(top):
        return top
    if not os.path.isfile(full):
        folder = os.path.dirname(full)
        found = sorted(os.listdir(folder)) if os.path.isdir(folder) else "(no such directory)"
        sys.exit(f"smoke_test.py: {full} is missing. Was it built? {folder} holds: {found}")
    return full


def tool_args(args):
    """sonde's arguments for what mcpcall.py was given: list became `sonde tools`."""
    return ["tools", *args[1:]] if args and args[0] == "list" else list(args)


def config_file(work):
    """The path of work's .sonde/config.json (design 0028), its directory created."""
    os.makedirs(os.path.join(work, ".sonde"), exist_ok=True)
    return os.path.join(work, ".sonde", "config.json")


def both_sondes(work, env, *args, what=None, files=(), between=None, normalise=None, timeout=60):
    """Runs the Python sonde (tools/sonde) and the C++ one (<build>/sonde, design 0030) with
    args in work, and checks that they print the same, exit with the same status and leave
    the same content in files (paths relative to work). between, if given, runs after the
    Python one, to put back what it changed; normalise, if given, makes stdout and stderr
    comparable. Returns the Python one's (status, stdout + stderr).

    work is given as realpath() spells it, as the application does: on Windows, a temporary
    directory's path may have 8.3 short names in it, which os.getcwd() keeps."""
    work = os.path.realpath(work)
    def read(path):
        try:
            with open(os.path.join(work, path), "rb") as f:
                return f.read()
        except OSError:
            return None

    results = []
    for command in ([sys.executable, os.path.join(ROOT, "tools/sonde"), *args], [program("sonde"), *args]):
        if results and between:
            between()
        p = subprocess.run(command, cwd=work, env=env, capture_output=True, text=True, timeout=timeout)
        out, err = (normalise(p.stdout), normalise(p.stderr)) if normalise else (p.stdout, p.stderr)
        results.append((p.returncode, out, err, [read(path) for path in files]))
    python, cpp = results
    check(python == cpp, f"the C++ sonde, {what or ' '.join(args)}: as the Python one"
          + ("" if python == cpp else f": {python!r} vs {cpp!r}"))
    return python[0], python[1] + python[2]
