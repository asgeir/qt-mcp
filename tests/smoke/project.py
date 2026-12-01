"""The sonde command on a project: start, stop and restart, QML templates and trust, projects
set up before 0.5, and an endpoint for each checkout."""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import time

from mcptest import EXE, ROOT, check, line_reader, local_listening, same_path, wait_for_port
from smoke.common import BRIDGE, BUILD, DEMO, LOCAL, PORT, both_sondes, config_file, program, tool_args


def sonde_command(cpp):
    """How to run sonde: the C++ one (<build>/sonde, design 0030), or the Python tools/sonde."""
    return [program("sonde")] if cpp else [sys.executable, os.path.join(ROOT, "tools/sonde")]


def run_launcher(cpp=False):
    """sonde: start, survive a restart (with sonde), refuse a taken name, stop. With cpp, the
    C++ sonde, and the Python one reads what it wrote."""
    print("sonde (C++)" if cpp else "sonde")
    launcher = sonde_command(cpp)
    port = PORT + 1
    local = LOCAL + "-run"
    with tempfile.TemporaryDirectory() as work:
        config = {"run": [program(DEMO)],
                  "env": {"QT_QPA_PLATFORM": "offscreen"}, "local": local, "http": port}
        with open(config_file(work), "w") as f:
            json.dump(config, f)
        env = dict(os.environ, SONDE_URL=f"http://127.0.0.1:{port}/mcp")
        env.pop("SONDE_HTTP", None)
        env.pop("SONDE_LOCAL", None)

        def run(*args, tool=None):
            command = [*launcher, *tool_args(args)] if tool else [*launcher, *args]
            p = subprocess.run(command, cwd=work, env=env, capture_output=True, text=True, timeout=60)
            return p.returncode, p.stdout + p.stderr

        try:
            status, out = run("start")
            check(status == 0 and "ready:" in out, f"start waits until ready (status {status}): {out.strip()[-500:]}")
            status, out = run("app_info", tool=True)
            check(status == 0 and "sonde-widgets-demo" in out, "sonde talks to it")
            status, out = run("list", tool=True)
            check(status == 0 and "window_resize" in out and "Resize a top-level window" in out,
                  "sonde list gives each tool's first sentence")
            status, out = run("describe", "window_resize", tool=True)
            check(status == 0 and "Arguments:" in out and "settleMs (integer)" in out
                  and "layout_explain" in out, f"sonde describe gives the arguments: {out[:200]}")
            status, out = run("describe", "no_such_tool", tool=True)
            check(status != 0 and "no such tool" in out, "sonde describe names an unknown tool")
            if not cpp:
                compare_tool_commands(work, env)
            status, out = run("restart")
            check(status == 0 and "ready:" in out, f"restart (status {status}): {out.strip()[-500:]}")
            status, out = run("app_info", tool=True)
            check(status == 0 and "sonde-widgets-demo" in out,
                  f"sonde carries on after the restart (status {status}): {out.strip()[:300]}")
            status, out = run("status")
            check(status == 0 and "running, pid" in out, f"status (status {status}): {out.strip()}")
            if cpp:
                # Each reads the other's pid file: the pid, and when that process started.
                both_sondes(work, env, "status", what="status, of what the C++ one started")
                status, out = run("log", "-n", "200")
                check(status == 0 and "MCP (local)" in out, f"log shows the application's output: {out[-200:]}")
                both_sondes(work, env, "log", "-n", "x")

            # Another copy holding the name (as one started from an IDE would).
            run("stop")
            other = subprocess.Popen(config["run"] + ["--local", local],
                                     env=dict(env, QT_QPA_PLATFORM="offscreen"),
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            try:
                deadline = time.time() + 15
                while time.time() < deadline and not local_listening(local):
                    time.sleep(0.1)
                status, out = run("start", "--no-build")
                check(status == 1 and "already listening" in out, f"refuses to start when the name is taken: {out.strip()}")
            finally:
                other.terminate()
                other.wait(5)
        finally:
            status, out = run("stop")
        check("stopped" in out or "not running" in out, "stop")


def compare_tool_commands(work, env):
    """Design 0030: the C++ sonde's commands that start no processes, against the Python one's."""
    endpoint = os.path.join(".sonde", "state", "endpoint.json")
    for args in (["--version"], ["--help"], ["endpoint"], ["tools"], ["describe"],
                 ["describe", "window_resize", "layout_explain"], ["describe", "no_such_tool"],
                 ["app_info"], ["call", "object_tree", '{"depth": 1}'], ["object_tree", "[1]"],
                 ["call"], ["session", "--reset"], ["session"], ["no-such-command"],
                 ["--url", "http://127.0.0.1:1/mcp", "tools"],
                 ["--token"]):
        both_sondes(work, env, *args, files=[endpoint] if args == ["endpoint"] else ())
    both_sondes(work, env, "--image", "shot.png", "window_screenshot")
    with open(os.path.join(work, "shot.png"), "rb") as f:
        check(f.read(8) == b"\x89PNG\r\n\x1a\n", "the C++ sonde saves an image where --image says")


def run_templates():
    """QML templates (design 0023): refused until `sonde trust`, then opened by name."""
    print("QML templates and trust")
    port = PORT + 3
    with tempfile.TemporaryDirectory() as work:
        library = os.path.join(work, ".sonde", "qml")
        os.makedirs(library)
        with open(os.path.join(library, "hello.qml"), "w") as f:
            f.write("// sonde-template\n// description: Says hello.\nimport QtQuick\n"
                    "Window { width: 120; height: 40; Text { objectName: 'greeting'; text: 'hello' } }\n")
        config = {"run": [program(DEMO)],
                  "env": {"QT_QPA_PLATFORM": "offscreen"}, "local": LOCAL + "-templates", "http": port}
        with open(config_file(work), "w") as f:
            json.dump(config, f)
        env = dict(os.environ, SONDE_URL=f"http://127.0.0.1:{port}/mcp",
                   XDG_CONFIG_HOME=os.path.join(work, "config"))
        for name in ("SONDE_HTTP", "SONDE_LOCAL", "SONDE_QML_LIBRARY", "SONDE_TRUST_FILE"):
            env.pop(name, None)

        def run(*args, tool=None):
            command = ([sys.executable, os.path.join(ROOT, "tools/sonde"), *tool_args(args)] if tool
                       else [sys.executable, os.path.join(ROOT, "tools/sonde"), *args])
            p = subprocess.run(command, cwd=work, env=env, capture_output=True, text=True, timeout=60)
            return p.returncode, p.stdout + p.stderr

        try:
            status, out = run("start", "--no-build")
            check(status == 0, f"the demo starts in a checkout with a QML library: {out.strip()[-200:]}")
            status, out = run("ui_template_list", tool=True)
            check("hello (project, not trusted here: new): Says hello." in out,
                  f"ui_template_list finds the project library above the working directory: {out[:300]}")
            status, out = run("ui_open", '{"template": "hello"}', tool=True)
            check(status != 0 and "sonde trust hello" in out, f"an untrusted template is refused: {out[:300]}")
            compare_trust(work, env)
            status, out = run("trust", "hello")
            check(status == 0 and "trusted" in out, f"sonde trust: {out.strip()}")
            status, out = run("ui_open", '{"template": "hello"}', tool=True)
            check(status == 0 and "Opened" in out, f"it opens once trusted: {out[:300]}")
            # A Qt Widgets application: ui_open brings the Qt Quick item geometry along.
            status, out = run("input_click", '{"window": "hello", "object": "greeting"}', tool=True)
            check(status == 0 and "Clicked" in out,
                  f"an item in the QML window can be clicked by object in a widgets application: {out[:300]}")
        finally:
            run("stop")


def compare_trust(work, env):
    """Design 0030: the C++ sonde's `trust` against the Python one's, each reading what the
    other wrote. Leaves nothing trusted."""
    def python_trusts():
        subprocess.run([sys.executable, os.path.join(ROOT, "tools/sonde"), "trust", "hello"], cwd=work, env=env,
                       capture_output=True, timeout=60)

    for args in (["trust", "--list"], ["trust", "hello"], ["trust", "--list"], ["trust", "--all"],
                 ["trust", "nope"], ["trust", "Nope"], ["trust"], ["trust", "--revoke"],
                 ["trust", "--user", "--all"], ["trust", "-h"], ["trust", "hello", "--all", "x"]):
        both_sondes(work, env, *args)
    both_sondes(work, env, "trust", "--revoke", "hello", between=python_trusts)
    both_sondes(work, env, "trust", "--list", what="trust --list, with nothing trusted")
    p = subprocess.run([program("sonde"), "trust", "hello"], cwd=work, env=env, capture_output=True, text=True,
                       timeout=60)
    check(p.returncode == 0 and "trusted" in p.stdout, f"the C++ sonde trusts: {p.stdout.strip()}")
    both_sondes(work, env, "trust", "--list", what="trust --list, of what the C++ one trusted")
    both_sondes(work, env, "trust", "--rev", "hello", between=python_trusts)


def compare_migrate():
    """Design 0030: the C++ sonde's `migrate` against the Python one's, on two copies of a
    project set up before 0.5, with a trust grant for each one's QML file."""
    def canonical(path):
        # As sonde records a grant's path: realpath() (which on Windows expands 8.3 short names
        # such as RUNNER~1), with '/' as the separator, as Qt writes it.
        return os.path.realpath(path).replace("\\", "/")

    with tempfile.TemporaryDirectory() as top:
        config = os.path.join(top, "config")
        env = {k: v for k, v in os.environ.items() if k not in ("SONDE_QML_LIBRARY", "SONDE_TRUST_FILE")}
        env["XDG_CONFIG_HOME"] = config
        grants = []
        for name in ("python", "cpp"):
            work = os.path.join(top, name)
            os.makedirs(os.path.join(work, ".qtmcp", "qml"))
            os.makedirs(os.path.join(work, ".qtmcp-run"))
            for path, text in ((".qtmcp-run.json", '{"run": ["app"], "local": "x"}'),
                               (".qtmcp-run.local.json", '{"http": 1234}'),
                               (".gitignore", ".qtmcp-run/\n"),
                               (os.path.join(".qtmcp", "qml", "hello.qml"), "Item {}\n"),
                               (os.path.join(".qtmcp-run", "app.log"), "log\n")):
                with open(os.path.join(work, path), "w") as f:
                    f.write(text)
            if shutil.which("git"):  # so that the configuration moves with git mv
                subprocess.run(["git", "init", "-q"], cwd=work, check=True)
                subprocess.run(["git", "add", ".qtmcp-run.json"], cwd=work, check=True)
            grants.append({"sha256": "0" * 64, "where": "everywhere", "how": "user", "date": "2026-01-01T00:00:00Z",
                           "path": canonical(os.path.join(work, ".qtmcp", "qml", "hello.qml")),
                           "name": "hello"})
        os.makedirs(os.path.join(config, "sonde"))
        with open(os.path.join(config, "sonde", "trust.json"), "w") as f:
            json.dump({"version": 1, "files": grants}, f)
        python, cpp = (os.path.join(top, n) for n in ("python", "cpp"))
        # In the directory as realpath() spells it, as both_sondes() runs them.
        results = [subprocess.run(command, cwd=os.path.realpath(cwd), env=env, capture_output=True, text=True,
                                  timeout=60)
                   for command, cwd in (([sys.executable, os.path.join(ROOT, "tools/sonde"), "migrate"], python),
                                        ([program("sonde"), "migrate"], cpp))]
        # The only difference: the note names each one's .gitignore, in its project directory
        # (spelled either way, in case).
        def normalise(text, work):
            for spelling in (os.path.realpath(work), os.path.abspath(work)):
                text = text.replace(spelling, "<work>")
            return text
        outputs = [(p.returncode, normalise(p.stdout, w), p.stderr) for p, w in zip(results, (python, cpp))]
        check(outputs[0] == outputs[1] and "updated 1 trust grant(s)" in outputs[0][1],
              "the C++ sonde, migrate: as the Python one"
              + ("" if outputs[0] == outputs[1] else f": {outputs[0]!r} vs {outputs[1]!r}"))

        def tree(work):
            found = {}
            for directory, dirs, names in os.walk(work):
                dirs[:] = [d for d in dirs if d != ".git"]
                for n in names:
                    with open(os.path.join(directory, n), "rb") as f:
                        found[os.path.relpath(os.path.join(directory, n), work)] = f.read()
            return found
        check(tree(python) == tree(cpp), f"and leaves the same files: {sorted(tree(python))} vs {sorted(tree(cpp))}")
        with open(os.path.join(config, "sonde", "trust.json")) as f:
            paths = sorted(e["path"] for e in json.load(f)["files"])
        check(paths == sorted(canonical(os.path.join(w, ".sonde", "qml", "hello.qml")) for w in (cpp, python)),
              f"and points the trust grants at the moved files: {paths}")
        both_sondes(cpp, env, "migrate", what="migrate, with nothing left to migrate")
        with open(os.path.join(cpp, ".qtmcp-run.json"), "w") as f:
            f.write("{}")
        both_sondes(cpp, env, "migrate", what="migrate, with the old and new files both there")
        both_sondes(cpp, env, "endpoint", what="endpoint, with the old configuration there too")


def run_old_names():
    """Design 0028: a project set up before 0.5 is refused, with `sonde migrate` named, which moves it."""
    print("projects set up before 0.5")
    demo = program(DEMO)
    with tempfile.TemporaryDirectory() as work:
        with open(os.path.join(work, ".qtmcp-run.json"), "w") as f:
            json.dump({"run": [demo], "local": "x-{instance}"}, f)
        sonde = [sys.executable, os.path.join(ROOT, "tools/sonde")]
        p = subprocess.run([*sonde, "endpoint"], cwd=work, capture_output=True, text=True, timeout=60)
        check(p.returncode != 0 and "sonde migrate" in p.stderr, f"the old layout is refused: {p.stderr.strip()}")
        both_sondes(work, None, "endpoint", what="endpoint, in a project set up before 0.5")
        p = subprocess.run([*sonde, "migrate"], cwd=work, capture_output=True, text=True, timeout=60)
        check(p.returncode == 0 and os.path.isfile(os.path.join(work, ".sonde", "config.json"))
              and not os.path.exists(os.path.join(work, ".qtmcp-run.json")),
              f"sonde migrate moves the configuration: {p.stdout.strip()}")
        p = subprocess.run([*sonde, "endpoint"], cwd=work, capture_output=True, text=True, timeout=60)
        check(p.returncode == 0 and "local: x-" in p.stdout, f"and then it works: {p.stdout.strip()}")
    compare_migrate()


def run_instances(cpp=False):
    """Design 0018: an endpoint for each checkout, from {instance} in one configuration. With
    cpp, started and stopped by the C++ sonde."""
    print("sonde with {instance}" + (" (C++)" if cpp else ""))
    launcher = sonde_command(cpp)
    demo = program(DEMO)
    with tempfile.TemporaryDirectory() as work:
        # On Windows without .exe, as a configuration shared across platforms has it: the
        # instance key is computed from the path, so sonde must find the same file the
        # application reports.
        config = {"run": [demo[:-len(EXE)] if EXE else demo], "env": {"QT_QPA_PLATFORM": "offscreen"},
                  "local": f"sonde-smoke-{os.getpid()}-{{instance}}", "http": "{instance:21000-21999}",
                  "bridge": program(BRIDGE)}
        with open(config_file(work), "w") as f:
            json.dump(config, f)
        env = {k: v for k, v in os.environ.items() if k not in ("SONDE_URL", "SONDE_HTTP", "SONDE_LOCAL")}

        def run(*args, tool=False, **kwargs):
            command = [sys.executable, os.path.join(ROOT, "tools/sonde"), *tool_args(args)] if tool else [*launcher, *args]
            p = subprocess.run(command, cwd=work, env=env, capture_output=True, text=True, timeout=60, **kwargs)
            return p.returncode, p.stdout + p.stderr

        endpoint = os.path.join(".sonde", "state", "endpoint.json")
        both_sondes(work, env, "endpoint", files=[endpoint], what="endpoint, with nothing running")
        status, out = run("endpoint")
        fields = dict(line.split(": ", 1) for line in out.strip().splitlines() if ": " in line)
        key = fields.get("instance", "")
        check(status == 0 and len(key.split("-")) == 3 and fields.get("local", "").endswith(key)
              and fields.get("url", "").startswith("http://127.0.0.1:21"), f"endpoint resolves {{instance}}: {out.strip()}")

        def app_info():
            status, out = run("app_info", tool=True)  # no SONDE_URL: from .sonde/state/endpoint.json
            try:
                return json.loads(out)
            except ValueError:
                return {"error": out}

        # Design 0019: another program holds the first-choice port; the application takes the next.
        import re
        import socket
        first = int(re.search(r":(\d+)/mcp", fields.get("url", ":0/mcp")).group(1))
        holder = socket.socket()
        holder.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        holder.bind(("127.0.0.1", first))
        holder.listen()
        try:
            status, out = run("start", "--no-build")
            check(status == 0 and f"ready: local socket {fields.get('local')}" in out
                  and f":{first}/mcp" not in out, f"start takes the next port when the first is taken: {out.strip()}")
            with open(os.path.join(work, ".sonde", "state", "endpoint.json")) as f:
                recorded = json.load(f).get("url", "")
            fields["url"] = recorded
            both_sondes(work, env, "endpoint", files=[endpoint], what="endpoint, asking the running copy")
            both_sondes(work, env, "app_info", what="app_info, from endpoint.json")
            info = app_info()
            # The application and sonde compute the key independently: they must agree.
            check(info.get("instance") == key, f"the application computes the same key: {info.get('instance')} vs {key}")
            check(same_path(info.get("executable"), os.path.realpath(demo)), "app_info names the executable")
            check(info.get("endpoints", {}).get("http") == recorded and recorded.endswith(f":{first + 1}/mcp"),
                  f"endpoint.json has the port the application took: {recorded}")
            holder.close()

            # sonde bridge reaches the same copy, through the local socket.
            # With "bridge" in the configuration, the C++ sonde runs that program.
            bridge = subprocess.Popen([*launcher, "bridge"], cwd=work, env=env, stdin=subprocess.PIPE,
                                      stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
            try:
                for message in ({"jsonrpc": "2.0", "id": 1, "method": "initialize",
                                 "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                                            "clientInfo": {"name": "smoke", "version": "1"}}},
                                {"jsonrpc": "2.0", "method": "notifications/initialized"},
                                {"jsonrpc": "2.0", "id": 2, "method": "tools/call",
                                 "params": {"name": "app_info", "arguments": {}}}):
                    bridge.stdin.write(json.dumps(message) + "\n")
                bridge.stdin.flush()
                reply = {}
                deadline = time.time() + 15
                next_line = line_reader(bridge.stdout)
                while time.time() < deadline:
                    line = next_line(deadline - time.time())
                    if not line:
                        break
                    reply = json.loads(line)
                    if reply.get("id") == 2:
                        break
                bridged = reply.get("result", {}).get("structuredContent", {})
                check(bridged.get("instance") == key, "sonde bridge reaches this checkout's copy")
            finally:
                bridge.stdin.close()
                bridge.terminate()
                bridge.wait(5)

            # The endpoint taken: by this checkout's build, then by another build.
            run("stop")
            for name, exe, expect in (("this checkout's build", demo, ": this checkout's build, already running"),
                                      ("another build", os.path.join(work, "other-demo" + EXE), "other-demo" + EXE + " (pid")):
                if exe != demo:
                    shutil.copy2(demo, exe)
                other = subprocess.Popen([exe], env=dict(env, QT_QPA_PLATFORM="offscreen", SONDE_LOCAL=fields["local"]),
                                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                try:
                    deadline = time.time() + 15
                    listening = False
                    while time.time() < deadline and not listening and other.poll() is None:
                        listening = local_listening(fields["local"])
                        time.sleep(0.1)
                    check(listening, f"{name} listens on the checkout's socket")
                    status, out = run("start", "--no-build")
                    check(status == 1 and expect in out, f"says what holds the endpoint ({name}): {out.strip()}")
                finally:
                    other.terminate()
                    other.wait(5)
        finally:
            holder.close()
            run("stop")
    run_instance_details(launcher, demo)


def run_instance_details(launcher, demo):
    """Designs 0018 and 0019: sonde checks the build; case, bundles and the local file."""
    print("sonde details")
    env = {k: v for k, v in os.environ.items() if k not in ("SONDE_URL", "SONDE_HTTP", "SONDE_LOCAL")}

    def run(work, *args, tool=False):
        command = [sys.executable, os.path.join(ROOT, "tools/sonde"), *tool_args(args)] if tool else [*launcher, *args]
        p = subprocess.run(command, cwd=work, env=env, capture_output=True, text=True, timeout=60)
        return p.returncode, p.stdout + p.stderr

    def write(work, name, value):
        os.makedirs(os.path.dirname(os.path.join(work, name)), exist_ok=True)
        with open(os.path.join(work, name), "w") as f:
            json.dump(value, f)

    def fields_of(out):
        return dict(line.split(": ", 1) for line in out.strip().splitlines() if ": " in line)

    with tempfile.TemporaryDirectory() as work:
        os.makedirs(os.path.join(work, ".sonde", "state"))
        write(work, ".sonde/config.json", {"run": [demo], "local": f"sonde-details-{os.getpid()}-{{instance}}",
                                        "http": "{instance:23000-23999}"})
        endpoint = os.path.join(".sonde", "state", "endpoint.json")
        both_sondes(work, env, "endpoint", files=[endpoint])
        key = fields_of(run(work, "endpoint")[1]).get("instance")

        # local.json replaces keys, and adds to "env".
        write(work, ".sonde/local.json", {"http": "{instance:24000-24099}", "env": {"A": "1"}})
        out = run(work, "endpoint")[1]
        check(":24" in fields_of(out).get("url", ""), f"local.json replaces a key: {out.strip()}")
        both_sondes(work, env, "endpoint", files=[endpoint], what="endpoint, with local.json")
        os.remove(os.path.join(work, ".sonde", "local.json"))

        # A path written with other capitals gives the same key on a case-insensitive disk.
        upper = demo.replace("/examples/", "/EXAMPLES/")
        if os.path.exists(upper):
            write(work, ".sonde/config.json", {"run": [upper], "local": "x-{instance}"})
            out = run(work, "endpoint")[1]
            check(fields_of(out).get("instance") == key, f"the disk's spelling of the path counts: {out.strip()}")
            both_sondes(work, env, "endpoint", what="endpoint, with other capitals")

        # sonde refuses a URL from endpoint.json that another build holds.
        other = os.path.join(work, "other-demo" + EXE)
        shutil.copy2(demo, other)
        port = PORT + 7
        proc = subprocess.Popen([other], env=dict(env, QT_QPA_PLATFORM="offscreen", SONDE_HTTP=str(port)),
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            wait_for_port(port, proc)
            write(work, ".sonde/state/endpoint.json", {"url": f"http://127.0.0.1:{port}/mcp",
                                                     "executable": os.path.realpath(demo)})
            status, out = run(work, "app_info", tool=True)
            check(status != 0 and "not this checkout's" in out, f"sonde names another build's copy: {out.strip()}")
            both_sondes(work, env, "app_info", what="app_info, from another build's copy")

            # Without a local socket, sonde finds the copy on the ports {instance} may take.
            config = os.path.join(".sonde", "config.json")
            with open(os.path.join(work, config)) as f:
                saved = f.read()
            write(work, config, {"run": [other], "http": f"{{instance:{port}-{port}}}"})
            status, out = run(work, "endpoint")
            check(status == 0 and f"url: http://127.0.0.1:{port}/mcp\n" in out,
                  f"endpoint asks the copy on the port over HTTP: {out.strip()}")
            both_sondes(work, env, "endpoint", files=[endpoint], what="endpoint, asking over HTTP")
            with open(os.path.join(work, config), "w") as f:
                f.write(saved)
        finally:
            proc.terminate()
            proc.wait(5)

    # An application bundle is run, and hashed, as the binary inside it. (Bundles are a macOS
    # thing; sonde handles them the same way on Linux, so that is checked too.)
    if os.name == "nt":
        return
    with tempfile.TemporaryDirectory() as work:
        import plistlib
        macos = os.path.join(work, "Fake.app", "Contents", "MacOS")
        os.makedirs(macos)
        shutil.copy2(demo, os.path.join(macos, "fakedemo"))
        with open(os.path.join(work, "Fake.app", "Contents", "Info.plist"), "wb") as f:
            plistlib.dump({"CFBundleExecutable": "fakedemo"}, f)
        write(work, ".sonde/config.json", {"run": ["Fake.app"], "env": {"QT_QPA_PLATFORM": "offscreen"},
                                        "local": f"sonde-bundle-{os.getpid()}-{{instance}}"})
        both_sondes(work, env, "endpoint", files=[os.path.join(".sonde", "state", "endpoint.json")],
                    what="endpoint, of an application bundle")
        try:
            # "ready" means the binary listened on the socket name sonde computed for it.
            status, out = run(work, "start", "--no-build")
            check(status == 0 and "ready:" in out, f"a bundle starts as its binary, with the same key: {out.strip()}")
        finally:
            run(work, "stop")


def compare_start_failures():
    """Design 0030: what the C++ sonde says when the build fails, the application exits, or it
    doesn't listen, against the Python one; the pids differ, and the build's time may."""
    print("sonde start failures, C++ and Python")
    import re

    def normalise(text):
        return re.sub(r"built in [\d.]+ s", "built in T s", re.sub(r"pid \d+", "pid N", text))

    python = [sys.executable, "-c"]
    with tempfile.TemporaryDirectory() as work:
        env = {k: v for k, v in os.environ.items() if k not in ("SONDE_URL", "SONDE_HTTP", "SONDE_LOCAL")}
        local = f"sonde-failures-{os.getpid()}"
        cases = (
            ("a build that fails", {"build": [*python, "print('compiling'); raise SystemExit(3)"]}),
            ("an application that exits", {"build": [*python, "print('compiled')"],
                                            "run": [*python, "print('bye'); raise SystemExit(4)"]}),
            ("an application that doesn't listen", {"run": [*python, "import time; print('up'); time.sleep(60)"],
                                                    "readyTimeout": 1}),
            ("Sonde's warning that it can't listen",
             {"run": [*python, "import time; print('Sonde: cannot listen on x', flush=True); time.sleep(60)"]}),
            ("an endpoint that is taken", None),
        )
        holder = None
        try:
            for what, change in cases:
                config = {"run": [*python, "pass"], "local": local}
                if change is None:  # something else listens on the local name
                    holder = subprocess.Popen([program(DEMO), "--local", local], env=dict(env, QT_QPA_PLATFORM="offscreen"),
                                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                    deadline = time.time() + 15
                    while time.time() < deadline and not local_listening(local):
                        time.sleep(0.1)
                else:
                    config.update(change)
                with open(config_file(work), "w") as f:
                    json.dump(config, f)
                both_sondes(work, env, "start", what=f"start, {what}", normalise=normalise)
                # The C++ one starts it again in between: the Python one stopped what it started.
                both_sondes(work, env, "stop", what=f"stop, after {what}", normalise=normalise,
                            between=lambda: subprocess.run([program("sonde"), "start"], cwd=work, env=env,
                                                           capture_output=True, timeout=60))
        finally:
            subprocess.run([program("sonde"), "stop"], cwd=work, env=env, capture_output=True, timeout=60)
            if holder:
                holder.terminate()
                holder.wait(5)


def compare_bridge_commands():
    """Design 0030: the C++ sonde's `bridge` arguments, and `--docker` with a stand-in docker
    (POSIX), against the Python one's."""
    print("sonde bridge, C++ and Python")
    with tempfile.TemporaryDirectory() as work:
        env = {k: v for k, v in os.environ.items() if k not in ("SONDE_URL", "SONDE_HTTP", "SONDE_LOCAL")}
        with open(config_file(work), "w") as f:
            json.dump({"run": ["app"], "http": 1234}, f)
        for args in (["bridge", "-h"], ["bridge", "a", "b"], ["bridge", "--timeout", "x"], ["bridge"],
                     ["bridge", "--docker", "label=x"]):
            both_sondes(work, env, *args)
        if os.name == "nt":
            return
        # A docker that finds a container by label only, and whose exec exits with 7.
        bin_dir = os.path.join(work, "bin")
        os.makedirs(bin_dir)
        log = os.path.join(work, "docker.log")
        with open(os.path.join(bin_dir, "docker"), "w") as f:
            f.write(f"""#!/bin/sh
echo "$@" >> '{log}'
case "$1" in
ps) case "$4" in label=*) echo abc123 ;; esac ;;
exec) echo "exec $*"; exit 7 ;;
esac
""")
        os.chmod(os.path.join(bin_dir, "docker"), 0o755)
        docker_env = dict(env, PATH=bin_dir + os.pathsep + env.get("PATH", ""))
        both_sondes(work, docker_env, "bridge", "--docker", "label=app=1", "sock", "--user", "me",
                    what="bridge --docker, found by label")
        both_sondes(work, docker_env, "bridge", "--docker", "nope", "sock", "--timeout", "1",
                    what="bridge --docker, with no such container")
        with open(log) as f:
            calls = f.read().splitlines()
        check(calls.count("exec -i --user me abc123 sonde-bridge --wait sock") == 2
              and "ps -q --filter name=^/nope$" in calls and "ps -q --filter id=nope" in calls,
              f"and they ask docker the same: {sorted(set(calls))}")
        both_sondes(work, dict(env, PATH=os.path.join(work, "nothing")), "bridge", "--docker", "x", "sock",
                    what="bridge --docker, without docker")


def run_example_configs():
    """The examples' .sonde/config.json name a program the build made, on every platform."""
    print("the examples' sonde configurations")
    if os.path.normcase(os.path.abspath(BUILD)) != os.path.normcase(os.path.join(ROOT, "build")):
        print(f"  skipped: they name ../../build, and this build is {BUILD}")
        return
    examples = os.path.join(ROOT, "examples")
    for name in sorted(os.listdir(examples)):
        path = os.path.join(examples, name, ".sonde", "config.json")
        if not os.path.isfile(path):
            continue
        with open(path, encoding="utf-8") as f:
            run = json.load(f)["run"][0]
        program_path = os.path.normpath(os.path.join(examples, name, run))
        if not os.path.isdir(os.path.dirname(program_path)):
            print(f"  skipped: {name} isn't built here")
            continue
        found = os.path.isfile(program_path) or (EXE and os.path.isfile(program_path + EXE))
        check(found, f"{name}: \"run\" names {run}, which the build made")
