#!/usr/bin/env python3
"""End-to-end smoke test for Sonde using the widgets demo.

    python3 tests/smoke_test.py [build-dir] [--screenshot out.png]

Starts sonde-widgets-demo on the offscreen platform, then talks MCP to it
over Streamable HTTP (including the SSE notification stream) and over the
local socket via sonde-bridge. Uses only the Python standard library.
"""

import base64
import http.client
import json
import os
import subprocess
import sys
import tempfile
import threading
import time

BUILD = sys.argv[1] if len(sys.argv) > 1 and not sys.argv[1].startswith("--") else "build"
SHOT = sys.argv[sys.argv.index("--screenshot") + 1] if "--screenshot" in sys.argv else None
PORT = 18765 + os.getpid() % 1000
LOCAL = f"sonde-smoke-{os.getpid()}"


EXE = ".exe" if os.name == "nt" else ""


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


def local_listening(name):
    """Whether something listens on QLocalServer name: a named pipe on Windows, a socket
    file in the temporary directory elsewhere."""
    if os.name == "nt":
        return os.path.exists("\\\\.\\pipe\\" + name)
    import socket
    with socket.socket(socket.AF_UNIX) as probe:
        return probe.connect_ex(os.path.join(tempfile.gettempdir(), name)) == 0


def line_reader(stream):
    """A function that returns stream's next line, or None at its end or after timeout seconds.
    (A plain readline() waits forever for a program that never answers.)"""
    import queue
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


def same_path(a, b):
    """Whether a and b name the same file path (Qt writes '/' on Windows, Python '\\')."""
    return bool(a) and bool(b) and os.path.normcase(os.path.normpath(a)) == os.path.normcase(os.path.normpath(b))


failures = 0


def tool_args(args):
    """sonde's arguments for what mcpcall.py was given: list became `sonde tools`."""
    return ["tools", *args[1:]] if args and args[0] == "list" else list(args)


def config_file(work):
    """The path of work's .sonde/config.json (design 0028), its directory created."""
    os.makedirs(os.path.join(work, ".sonde"), exist_ok=True)
    return os.path.join(work, ".sonde", "config.json")


def check(cond, what):
    global failures
    print(("  ok   " if cond else "  FAIL ") + what)
    if not cond:
        failures += 1


class HttpClient:
    def __init__(self, port):
        self.port = port
        self.session = None
        self.next_id = 1

    def post(self, payload, extra_headers=None):
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=30)
        headers = {"Content-Type": "application/json",
                   "Accept": "application/json, text/event-stream"}
        if self.session:
            headers["Mcp-Session-Id"] = self.session
        headers.update(extra_headers or {})
        conn.request("POST", "/mcp", json.dumps(payload), headers)
        resp = conn.getresponse()
        body = resp.read()
        sid = resp.getheader("Mcp-Session-Id")
        conn.close()
        try:
            parsed = json.loads(body) if body else None
        except ValueError:
            parsed = body.decode(errors="replace")
        return resp.status, sid, parsed

    def request(self, method, params=None):
        msg = {"jsonrpc": "2.0", "id": self.next_id, "method": method}
        self.next_id += 1
        if params is not None:
            msg["params"] = params
        status, sid, body = self.post(msg)
        if sid:
            self.session = sid
        assert status == 200, (status, body)
        return body

    def notify(self, method, params=None):
        msg = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            msg["params"] = params
        return self.post(msg)[0]

    def call(self, name, **arguments):
        r = self.request("tools/call", {"name": name, "arguments": arguments})
        result = r["result"]
        text = "\n".join(c.get("text", "") for c in result["content"] if c["type"] == "text")
        return result, text


def sse_listener(port, session, sink, stop):
    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=30)
    conn.request("GET", "/mcp", headers={"Accept": "text/event-stream", "Mcp-Session-Id": session})
    resp = conn.getresponse()
    sink.append(("status", resp.status))
    data = b""
    while not stop.is_set():
        try:
            chunk = resp.fp.readline()
        except Exception:
            break
        if not chunk:
            break
        if chunk.startswith(b"data: "):
            sink.append(("message", json.loads(chunk[6:])))


def wait_for_port(port, proc, timeout=15):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if proc.poll() is not None:
            raise RuntimeError("demo exited early")
        try:
            c = http.client.HTTPConnection("127.0.0.1", port, timeout=1)
            c.request("OPTIONS", "/mcp")
            c.getresponse().read()
            return
        except OSError:
            time.sleep(0.2)
    raise RuntimeError("demo did not start listening")


def main():
    env = dict(os.environ)
    env.setdefault("QT_QPA_PLATFORM", "offscreen")
    env.pop("SONDE_HTTP", None)
    env.pop("SONDE_LOCAL", None)
    demo = subprocess.Popen([program("examples/widgets/sonde-widgets-demo"),
                             "--port", str(PORT), "--local", LOCAL],
                            env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        wait_for_port(PORT, demo)
        run_http()
        run_bridge()
    finally:
        demo.terminate()
        demo.wait(5)
    run_reconnect(env)
    run_launcher()
    run_instances()
    run_templates()
    run_old_names()
    print(f"\n{'PASSED' if failures == 0 else f'{failures} FAILURE(S)'}")
    return 1 if failures else 0


def run_http():
    print("HTTP transport")
    c = HttpClient(PORT)

    status, _, body = c.post({"jsonrpc": "2.0", "id": 0, "method": "tools/list"})
    check(status == 400, "request without session is rejected (400)")

    init = c.request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                    "clientInfo": {"name": "smoke", "version": "1"}})
    check(c.session is not None, "initialize returns Mcp-Session-Id")
    check(init["result"]["protocolVersion"] == "2025-06-18", "protocol version negotiated")
    check("instructions" in init["result"], "server provides instructions")
    check(c.notify("notifications/initialized") == 202, "notification answered with 202")

    events, stop = [], threading.Event()
    t = threading.Thread(target=sse_listener, args=(PORT, c.session, events, stop), daemon=True)
    t.start()
    c.request("logging/setLevel", {"level": "debug"})

    tools = {t["name"] for t in c.request("tools/list")["result"]["tools"]}
    expected = {"app_info", "window_list", "window_screenshot", "object_at", "object_tree", "object_inspect",
                "object_set", "object_invoke", "input_click", "input_move", "input_drag",
                "input_scroll", "input_keys", "input_text", "event_read", "event_wait", "signal_watch",
                "signal_unwatch", "action_list", "model_read", "model_locate", "state_wait", "state_snapshot",
                "state_diff", "layout_explain", "app_status", "window_resize", "layout_overflow"}
    check(expected <= tools, f"all tools registered ({len(tools)})")

    r, text = c.call("action_list")
    check('"Clear history"  Ctrl+L  [File]' in text, f"action_list finds the closed File menu's actions: {text}")

    r, text = c.call("app_status")
    check(r["structuredContent"]["mainThreadResponding"], f"app_status: {text}")

    r, text = c.call("app_info")
    check(r["structuredContent"]["applicationName"] == "sonde-widgets-demo", "app_info")

    r, text = c.call("window_list")
    wins = r["structuredContent"]["windows"]
    check(any(w["title"] == "Sonde Widgets Demo" for w in wins), "window_list finds main window")

    r, text = c.call("window_screenshot")
    imgs = [x for x in r["content"] if x["type"] == "image"]
    png = base64.b64decode(imgs[0]["data"]) if imgs else b""
    check(png.startswith(b"\x89PNG"), f"screenshot returns PNG ({len(png)} bytes): {text}")
    if SHOT and png:
        open(SHOT, "wb").write(png)

    r, text = c.call("window_screenshot", object="greetButton")
    check(not r.get("isError") and "QPushButton" in text, "screenshot of a single widget")

    r, text = c.call("object_tree", root="mainWindow", depth=3)
    check("QPushButton#greetButton" in text, "object_tree shows widgets")

    r, text = c.call("input_text", object="nameEdit", text="Ada")
    check("Typed 3" in text, f"input_text: {text}")
    r, text = c.call("object_inspect", object="nameEdit", methods=False)
    check('text: QString = "Ada"' in text, "line edit received typed text")

    r, text = c.call("signal_watch", object="greetButton", signal="clicked")
    check(not r.get("isError"), f"signal_watch: {text}")
    watch = r["structuredContent"]["watch"]
    r, text = c.call("event_read")
    last = r["structuredContent"]["lastSequence"]

    r, text = c.call("input_click", object="QPushButton[text=Greet]")
    check("QPushButton#greetButton" in text, f"input_click hits button: {text}")
    check("press: " in text and "Note:" not in text, "input_click reports the press reached the button")
    r, text = c.call("event_wait", sinceSequence=last, sources=["signals"], timeoutMs=2000)
    check(r["structuredContent"]["matched"] and "clicked(false)" in text, f"signal_watch saw clicked(): {text}")
    r, text = c.call("signal_unwatch", watch=watch)
    check(not r.get("isError"), f"signal_unwatch: {text}")
    r, text = c.call("state_wait", object="greetingLabel", property="text", contains="Ada", timeoutMs=2000)
    check(r["structuredContent"]["met"], f"state_wait sees the greeting: {text}")
    r, text = c.call("object_inspect", object="greetingLabel", methods=False)
    check("Hello, Ada!" in text, "click triggered the slot")

    r, text = c.call("event_wait", sinceSequence=last, contains="Greeted", timeoutMs=2000)
    check(r["structuredContent"]["matched"] and "Greeted" in text, f"event_wait sees log line: {text}")

    # Async wait satisfied by a later event: start waiting, then trigger.
    result_box = {}
    def waiter():
        w = HttpClient(PORT)
        w.session, w.next_id = c.session, 1000
        result_box["r"] = w.call("event_wait", contains="History cleared", timeoutMs=5000)
    wt = threading.Thread(target=waiter)
    wt.start()
    time.sleep(0.3)
    r, text = c.call("input_keys", keys="Ctrl+L")
    wt.join(10)
    check("r" in result_box and result_box["r"][0]["structuredContent"]["matched"],
          "event_wait resolves when shortcut (Ctrl+L) fires")
    r, text = c.call("object_inspect", object="historyList", methods=False)
    check("count: int = 0" in text, "shortcut cleared the list")
    r, text = c.call("object_invoke", object="nameEdit", method="setText", args=["Eve"])
    r2, text2 = c.call("object_inspect", object="nameEdit", methods=False)
    check('text: QString = "Eve"' in text2, f"object_invoke with arguments: {text}")

    r, text = c.call("input_keys", object="nameEdit", keys="Backspace", repeat=3)
    r, text = c.call("input_text", text="Bob\n")
    r, text = c.call("object_inspect", object="greetingLabel", methods=False)
    check("Hello, Bob!" in text, "Backspace + Return via keyboard")

    r, text = c.call("object_set", object="shoutCheck", property="checked", value=True)
    check("true" in text, f"set_property: {text}")
    c.call("input_click", object="greetButton")
    r, text = c.call("object_inspect", object="greetingLabel", methods=False)
    check("HELLO, BOB!" in text, "property change affects behaviour")

    r, text = c.call("object_set", object="colorCombo", property="currentIndex", value=2)
    r, text = c.call("event_read", contains="Color changed", limit=5)
    check("Blue" in text, "debug-level category logging captured")

    r, text = c.call("input_drag", object="volumeSlider", x=2, y=5, toObject="volumeSlider", toX=1000, toY=5)
    check(r.get("isError"), "drag outside the window is rejected")
    r, text = c.call("object_tree", root="volumeSlider", depth=0)
    sl = c.call("object_inspect", object="volumeSlider", methods=False)[1]
    geo = [l for l in sl.splitlines() if l.strip().startswith("geometry:")][0]
    width = json.loads(geo.split("=", 1)[1])["width"]
    r, text = c.call("input_drag", object="volumeSlider", x=3, y=8, toObject="volumeSlider", toX=width - 2, toY=8)
    r, text = c.call("object_inspect", object="volumeSlider", methods=False)
    check("value: int = 100" in text or "value: int = 99" in text, "input_drag moves the slider")
    r, text = c.call("event_read", minLevel="warning")
    check("dangerously high" in text, "warning from slider captured")

    r, text = c.call("input_scroll", object="volumeSlider", deltaY=3)
    r, text2 = c.call("object_inspect", object="volumeSlider", methods=False)
    check("value: int = 100" not in text2, f"input_scroll changes the slider ({text})")

    r, text = c.call("object_at", x=10, y=10)
    check(not r.get("isError"), f"object_at: {text.splitlines()[0]}")

    r, text = c.call("input_click", object="doesNotExist")
    check(r.get("isError") and "No object matches" in text, "unknown object gives a helpful error")
    r, text = c.call("input_click", x="nope", y=1)
    check(r.get("isError") and "Invalid arguments" in text, "schema validation")
    r = c.request("tools/call", {"name": "nope"})
    check("error" in r, "unknown tool is a JSON-RPC error")

    rl = c.request("resources/list")["result"]["resources"]
    check(any(x["uri"] == "events://log" for x in rl), "events://log resource listed")
    rr = c.request("resources/read", {"uri": "events://log"})["result"]["contents"][0]["text"]
    check("Greeted" in rr, "events://log readable")

    time.sleep(0.5)
    stop.set()
    msgs = [m for kind, m in events if kind == "message"]
    check(events and events[0] == ("status", 200), "SSE stream opened")
    check(any(m.get("method") == "notifications/message" for m in msgs),
          f"log notifications streamed over SSE ({len(msgs)} messages)")

    # Origin protection and session deletion.
    status, _, _ = c.post({"jsonrpc": "2.0", "id": 99, "method": "ping"}, {"Origin": "http://evil.example"})
    check(status == 403, "foreign Origin rejected")
    conn = http.client.HTTPConnection("127.0.0.1", PORT, timeout=5)
    conn.request("DELETE", "/mcp", headers={"Mcp-Session-Id": c.session})
    check(conn.getresponse().status == 200, "DELETE ends session")
    status, _, _ = c.post({"jsonrpc": "2.0", "id": 100, "method": "ping"})
    check(status == 404, "deleted session gives 404")


def run_bridge():
    print("Local socket via sonde-bridge")
    # --wait is a flag; it must not swallow the socket name.
    bridge = subprocess.Popen([program("tools/bridge/sonde-bridge"), "--wait", LOCAL],
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)

    def rpc(msg):
        bridge.stdin.write((json.dumps(msg) + "\n").encode())
        bridge.stdin.flush()
        if "id" in msg:
            return json.loads(bridge.stdout.readline())

    init = rpc({"jsonrpc": "2.0", "id": 1, "method": "initialize",
                "params": {"protocolVersion": "2024-11-05", "capabilities": {},
                           "clientInfo": {"name": "smoke", "version": "1"}}})
    check(init["result"]["protocolVersion"] == "2024-11-05", "initialize over bridge (old protocol)")
    rpc({"jsonrpc": "2.0", "method": "notifications/initialized"})
    r = rpc({"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {"name": "window_list"}})
    check("Sonde Widgets Demo" in r["result"]["content"][0]["text"], "tools/call over bridge")
    bridge.stdin.close()
    check(bridge.wait(5) == 0, "bridge exits cleanly on EOF")

    # Requests piped in with stdin closed straight away are still delivered and answered.
    lines = [json.dumps({"jsonrpc": "2.0", "id": 1, "method": "initialize",
                         "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                                    "clientInfo": {"name": "smoke", "version": "1"}}}),
             json.dumps({"jsonrpc": "2.0", "method": "notifications/initialized"}),
             json.dumps({"jsonrpc": "2.0", "id": 2, "method": "ping"}),
             json.dumps({"jsonrpc": "2.0", "id": 3, "method": "tools/list"})]
    piped = subprocess.run([program("tools/bridge/sonde-bridge"), LOCAL],
                           input=("\n".join(lines) + "\n").encode(), capture_output=True, timeout=30)
    answered = {json.loads(l).get("id") for l in piped.stdout.decode().splitlines() if l.strip()}
    check(piped.returncode == 0 and answered == {1, 2, 3},
          f"bridge answers every piped request after stdin closes (got ids {sorted(answered)})")


def run_reconnect(env):
    """sonde-bridge --reconnect: one client connection across application restarts."""
    print("sonde-bridge --reconnect")
    import queue
    local = LOCAL + "-reconnect"
    demo_command = [program("examples/widgets/sonde-widgets-demo"), "--local", local]

    def start_demo():
        return subprocess.Popen(demo_command, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    demo = start_demo()
    bridge = subprocess.Popen([program("tools/bridge/sonde-bridge"), "--reconnect", "--hold", "2", local],
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    lines = queue.Queue()
    threading.Thread(target=lambda: [lines.put(json.loads(l)) for l in bridge.stdout], daemon=True).start()

    def send(msg):
        bridge.stdin.write((json.dumps(msg) + "\n").encode())
        bridge.stdin.flush()

    def receive(predicate, timeout=20):
        seen = []
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                m = lines.get(timeout=max(0.1, deadline - time.time()))
            except queue.Empty:
                break
            seen.append(m)
            if predicate(m):
                return m, seen
        return None, seen

    try:
        send({"jsonrpc": "2.0", "id": 1, "method": "initialize",
              "params": {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "smoke", "version": "1"}}})
        r, _ = receive(lambda m: m.get("id") == 1)
        check(r is not None and "result" in r, "initialize through a --reconnect bridge")
        send({"jsonrpc": "2.0", "method": "notifications/initialized"})
        send({"jsonrpc": "2.0", "id": 2, "method": "logging/setLevel", "params": {"level": "debug"}})
        receive(lambda m: m.get("id") == 2)

        # A request in flight when the application exits gets an error, not silence.
        send({"jsonrpc": "2.0", "id": 3, "method": "tools/call",
              "params": {"name": "event_wait", "arguments": {"contains": "never", "timeoutMs": 20000}}})
        time.sleep(0.5)
        demo.kill()
        demo.wait(5)
        r, _ = receive(lambda m: m.get("id") == 3)
        check(r is not None and r.get("error", {}).get("code") == -32000,
              f"a request left unanswered by the exit gets an error ({r})")
        check(bridge.poll() is None, "the bridge keeps running while the application is away")

        # A request sent while the application is away is held until it is back.
        send({"jsonrpc": "2.0", "id": 4, "method": "tools/call", "params": {"name": "app_info", "arguments": {}}})
        time.sleep(1)
        demo = start_demo()
        r, seen = receive(lambda m: m.get("id") == 4)
        check(r is not None and "sonde-widgets-demo" in json.dumps(r), "a held request is answered after the restart")
        methods = {m.get("method") for m in seen}
        check("notifications/tools/list_changed" in methods, "the client is told the tool list may have changed")
        check(not any(str(m.get("id", "")).startswith("sonde-bridge:") for m in seen),
              "answers to the replayed handshake are not passed to the client")

        # The replayed handshake set the session up: the new copy accepts calls as normal.
        send({"jsonrpc": "2.0", "id": 5, "method": "tools/call", "params": {"name": "window_list", "arguments": {}}})
        r, _ = receive(lambda m: m.get("id") == 5)
        check(r is not None and "Sonde Widgets Demo" in json.dumps(r), "tools work on the restarted application")

        # Held too long (--hold 2): an error after the hold time.
        demo.kill()
        demo.wait(5)
        time.sleep(0.5)
        send({"jsonrpc": "2.0", "id": 6, "method": "ping"})
        r, _ = receive(lambda m: m.get("id") == 6, timeout=10)
        check(r is not None and "waited 2 s" in r.get("error", {}).get("message", ""),
              f"a request held past --hold gets an error ({r})")

        # The client leaves while the application is away: held requests are answered, then it exits.
        send({"jsonrpc": "2.0", "id": 7, "method": "ping"})
        time.sleep(0.2)
    finally:
        bridge.stdin.close()
        status = bridge.wait(10)
        demo.terminate()
        demo.wait(5)
    r, _ = receive(lambda m: m.get("id") == 7, timeout=2)
    check(r is not None and "error" in r, "closing stdin while reconnecting answers held requests")
    check(status == 0, f"the bridge exits cleanly when stdin closes (status {status})")


def run_launcher():
    """tools/sonde: start, survive a restart (with sonde), refuse a taken name, stop."""
    print("sonde")
    import tempfile
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    launcher = [sys.executable, os.path.join(root, "tools/sonde")]
    port = PORT + 1
    local = LOCAL + "-run"
    with tempfile.TemporaryDirectory() as work:
        config = {"run": [program("examples/widgets/sonde-widgets-demo")],
                  "env": {"QT_QPA_PLATFORM": "offscreen"}, "local": local, "http": port}
        with open(config_file(work), "w") as f:
            json.dump(config, f)
        env = dict(os.environ, SONDE_URL=f"http://127.0.0.1:{port}/mcp")
        env.pop("SONDE_HTTP", None)
        env.pop("SONDE_LOCAL", None)

        def run(*args, tool=None):
            command = [sys.executable, os.path.join(root, "tools/sonde"), *tool_args(args)] if tool else [*launcher, *args]
            p = subprocess.run(command, cwd=work, env=env, capture_output=True, text=True, timeout=60)
            return p.returncode, p.stdout + p.stderr

        try:
            status, out = run("start")
            check(status == 0 and "ready:" in out, f"start waits until ready: {out.strip().splitlines()[-1:]}")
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
            status, out = run("restart")
            check(status == 0 and "ready:" in out, "restart")
            status, out = run("app_info", tool=True)
            check(status == 0 and "sonde-widgets-demo" in out, "sonde carries on after the restart")
            status, out = run("status")
            check(status == 0 and "running, pid" in out, "status")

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


def run_templates():
    """QML templates (design 0023): refused until `sonde trust`, then opened by name."""
    print("QML templates and trust")
    import tempfile
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    port = PORT + 3
    with tempfile.TemporaryDirectory() as work:
        library = os.path.join(work, ".sonde", "qml")
        os.makedirs(library)
        with open(os.path.join(library, "hello.qml"), "w") as f:
            f.write("// sonde-template\n// description: Says hello.\nimport QtQuick\n"
                    "Window { width: 120; height: 40; Text { objectName: 'greeting'; text: 'hello' } }\n")
        config = {"run": [program("examples/widgets/sonde-widgets-demo")],
                  "env": {"QT_QPA_PLATFORM": "offscreen"}, "local": LOCAL + "-templates", "http": port}
        with open(config_file(work), "w") as f:
            json.dump(config, f)
        env = dict(os.environ, SONDE_URL=f"http://127.0.0.1:{port}/mcp",
                   XDG_CONFIG_HOME=os.path.join(work, "config"))
        for name in ("SONDE_HTTP", "SONDE_LOCAL", "SONDE_QML_LIBRARY", "SONDE_TRUST_FILE"):
            env.pop(name, None)

        def run(*args, tool=None):
            command = ([sys.executable, os.path.join(root, "tools/sonde"), *tool_args(args)] if tool
                       else [sys.executable, os.path.join(root, "tools/sonde"), *args])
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


def run_old_names():
    """Design 0028: until 0.6, the old scripts run sonde, and a project's old files are read."""
    print("old names (until 0.6)")
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    demo = program("examples/widgets/sonde-widgets-demo")
    with tempfile.TemporaryDirectory() as work:
        with open(os.path.join(work, ".qtmcp-run.json"), "w") as f:
            json.dump({"run": [demo], "local": "x-{instance}"}, f)
        p = subprocess.run([sys.executable, os.path.join(root, "tools/qtmcp-run"), "endpoint"], cwd=work,
                           capture_output=True, text=True, timeout=60)
        out = p.stdout + p.stderr
        check(p.returncode == 0 and "local: x-" in out, f"qtmcp-run endpoint still works: {out.strip()[-200:]}")
        check("qtmcp-run is now `sonde`" in out and "sonde migrate" in out,
              "it says to use sonde, and to migrate the old files")
        p = subprocess.run([sys.executable, os.path.join(root, "tools/mcpcall.py"), "--url",
                            "http://127.0.0.1:9/mcp", "list"], capture_output=True, text=True, timeout=60)
        out = p.stdout + p.stderr
        check(p.returncode != 0 and "nothing is listening" in out and "sonde tools" in out,
              f"mcpcall.py list runs sonde tools: {out.strip()}")
        p = subprocess.run([sys.executable, os.path.join(root, "tools/sonde"), "migrate"], cwd=work,
                           capture_output=True, text=True, timeout=60)
        check(p.returncode == 0 and os.path.isfile(os.path.join(work, ".sonde", "config.json"))
              and not os.path.exists(os.path.join(work, ".qtmcp-run.json")),
              f"sonde migrate moves the configuration: {p.stdout.strip()}")


def run_instances():
    """Design 0018: an endpoint for each checkout, from {instance} in one configuration."""
    print("sonde with {instance}")
    import shutil
    import tempfile
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    launcher = [sys.executable, os.path.join(root, "tools/sonde")]
    demo = program("examples/widgets/sonde-widgets-demo")
    with tempfile.TemporaryDirectory() as work:
        config = {"run": [demo], "env": {"QT_QPA_PLATFORM": "offscreen"},
                  "local": f"sonde-smoke-{os.getpid()}-{{instance}}", "http": "{instance:21000-21999}",
                  "bridge": program("tools/bridge/sonde-bridge")}
        with open(config_file(work), "w") as f:
            json.dump(config, f)
        env = {k: v for k, v in os.environ.items() if k not in ("SONDE_URL", "SONDE_HTTP", "SONDE_LOCAL")}

        def run(*args, tool=False, **kwargs):
            command = [sys.executable, os.path.join(root, "tools/sonde"), *tool_args(args)] if tool else [*launcher, *args]
            p = subprocess.run(command, cwd=work, env=env, capture_output=True, text=True, timeout=60, **kwargs)
            return p.returncode, p.stdout + p.stderr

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
            info = app_info()
            # The application and sonde compute the key independently: they must agree.
            check(info.get("instance") == key, f"the application computes the same key: {info.get('instance')} vs {key}")
            check(same_path(info.get("executable"), os.path.realpath(demo)), "app_info names the executable")
            check(info.get("endpoints", {}).get("http") == recorded and recorded.endswith(f":{first + 1}/mcp"),
                  f"endpoint.json has the port the application took: {recorded}")
            holder.close()

            # sonde bridge reaches the same copy, through the local socket.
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
    run_instance_details(root, launcher, demo)


def run_instance_details(root, launcher, demo):
    """Designs 0018 and 0019: sonde checks the build; case, bundles and the local file."""
    print("sonde details")
    import shutil
    import tempfile
    env = {k: v for k, v in os.environ.items() if k not in ("SONDE_URL", "SONDE_HTTP", "SONDE_LOCAL")}

    def run(work, *args, tool=False):
        command = [sys.executable, os.path.join(root, "tools/sonde"), *tool_args(args)] if tool else [*launcher, *args]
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
        key = fields_of(run(work, "endpoint")[1]).get("instance")

        # local.json replaces keys, and adds to "env".
        write(work, ".sonde/local.json", {"http": "{instance:24000-24099}", "env": {"A": "1"}})
        out = run(work, "endpoint")[1]
        check(":24" in fields_of(out).get("url", ""), f"local.json replaces a key: {out.strip()}")
        os.remove(os.path.join(work, ".sonde", "local.json"))

        # A path written with other capitals gives the same key on a case-insensitive disk.
        upper = demo.replace("/examples/", "/EXAMPLES/")
        if os.path.exists(upper):
            write(work, ".sonde/config.json", {"run": [upper], "local": "x-{instance}"})
            out = run(work, "endpoint")[1]
            check(fields_of(out).get("instance") == key, f"the disk's spelling of the path counts: {out.strip()}")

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
        try:
            # "ready" means the binary listened on the socket name sonde computed for it.
            status, out = run(work, "start", "--no-build")
            check(status == 0 and "ready:" in out, f"a bundle starts as its binary, with the same key: {out.strip()}")
        finally:
            run(work, "stop")

if __name__ == "__main__":
    sys.exit(main())
