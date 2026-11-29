#!/usr/bin/env python3
"""End-to-end smoke test for QtMcp using the widgets demo.

    python3 tests/smoke_test.py [build-dir] [--screenshot out.png]

Starts qtmcp-widgets-demo on the offscreen platform, then talks MCP to it
over Streamable HTTP (including the SSE notification stream) and over the
local socket via qtmcp-bridge. Uses only the Python standard library.
"""

import base64
import http.client
import json
import os
import subprocess
import sys
import threading
import time

BUILD = sys.argv[1] if len(sys.argv) > 1 and not sys.argv[1].startswith("--") else "build"
SHOT = sys.argv[sys.argv.index("--screenshot") + 1] if "--screenshot" in sys.argv else None
PORT = 18765 + os.getpid() % 1000
LOCAL = f"qtmcp-smoke-{os.getpid()}"

failures = 0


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
    env.pop("QTMCP_HTTP", None)
    env.pop("QTMCP_LOCAL", None)
    demo = subprocess.Popen([os.path.join(BUILD, "examples/widgets/qtmcp-widgets-demo"),
                             "--port", str(PORT), "--local", LOCAL],
                            env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        wait_for_port(PORT, demo)
        run_http()
        run_bridge()
    finally:
        demo.terminate()
        demo.wait(5)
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
    expected = {"app_info", "list_windows", "screenshot", "object_at", "object_tree", "object_inspect",
                "object_set_property", "object_invoke", "mouse_click", "mouse_move", "mouse_drag",
                "mouse_scroll", "key_press", "type_text", "events_read", "events_wait"}
    check(expected <= tools, f"all tools registered ({len(tools)})")

    r, text = c.call("app_info")
    check(r["structuredContent"]["applicationName"] == "qtmcp-widgets-demo", "app_info")

    r, text = c.call("list_windows")
    wins = r["structuredContent"]["windows"]
    check(any(w["title"] == "QtMcp Widgets Demo" for w in wins), "list_windows finds main window")

    r, text = c.call("screenshot")
    imgs = [x for x in r["content"] if x["type"] == "image"]
    png = base64.b64decode(imgs[0]["data"]) if imgs else b""
    check(png.startswith(b"\x89PNG"), f"screenshot returns PNG ({len(png)} bytes): {text}")
    if SHOT and png:
        open(SHOT, "wb").write(png)

    r, text = c.call("screenshot", object="greetButton")
    check(not r.get("isError") and "QPushButton" in text, "screenshot of a single widget")

    r, text = c.call("object_tree", root="mainWindow", depth=3)
    check("QPushButton#greetButton" in text, "object_tree shows widgets")

    r, text = c.call("type_text", object="nameEdit", text="Ada")
    check("Typed 3" in text, f"type_text: {text}")
    r, text = c.call("object_inspect", object="nameEdit", methods=False)
    check('text: QString = "Ada"' in text, "line edit received typed text")

    r, text = c.call("events_read")
    last = r["structuredContent"]["lastSequence"]

    r, text = c.call("mouse_click", object="QPushButton[text=Greet]")
    check("QPushButton#greetButton" in text, f"mouse_click hits button: {text}")
    r, text = c.call("object_inspect", object="greetingLabel", methods=False)
    check("Hello, Ada!" in text, "click triggered the slot")

    r, text = c.call("events_wait", sinceSequence=last, contains="Greeted", timeoutMs=2000)
    check(r["structuredContent"]["matched"] and "Greeted" in text, f"events_wait sees log line: {text}")

    # Async wait satisfied by a later event: start waiting, then trigger.
    result_box = {}
    def waiter():
        w = HttpClient(PORT)
        w.session, w.next_id = c.session, 1000
        result_box["r"] = w.call("events_wait", contains="History cleared", timeoutMs=5000)
    wt = threading.Thread(target=waiter)
    wt.start()
    time.sleep(0.3)
    r, text = c.call("key_press", keys="Ctrl+L")
    wt.join(10)
    check("r" in result_box and result_box["r"][0]["structuredContent"]["matched"],
          "events_wait resolves when shortcut (Ctrl+L) fires")
    r, text = c.call("object_inspect", object="historyList", methods=False)
    check("count: int = 0" in text, "shortcut cleared the list")
    r, text = c.call("object_invoke", object="nameEdit", method="setText", args=["Eve"])
    r2, text2 = c.call("object_inspect", object="nameEdit", methods=False)
    check('text: QString = "Eve"' in text2, f"object_invoke with arguments: {text}")

    r, text = c.call("key_press", object="nameEdit", keys="Backspace", repeat=3)
    r, text = c.call("type_text", text="Bob\n")
    r, text = c.call("object_inspect", object="greetingLabel", methods=False)
    check("Hello, Bob!" in text, "Backspace + Return via keyboard")

    r, text = c.call("object_set_property", object="shoutCheck", property="checked", value=True)
    check("true" in text, f"set_property: {text}")
    c.call("mouse_click", object="greetButton")
    r, text = c.call("object_inspect", object="greetingLabel", methods=False)
    check("HELLO, BOB!" in text, "property change affects behaviour")

    r, text = c.call("object_set_property", object="colorCombo", property="currentIndex", value=2)
    r, text = c.call("events_read", contains="Color changed", limit=5)
    check("Blue" in text, "debug-level category logging captured")

    r, text = c.call("mouse_drag", object="volumeSlider", x=2, y=5, toObject="volumeSlider", toX=1000, toY=5)
    check(r.get("isError"), "drag outside the window is rejected")
    r, text = c.call("object_tree", root="volumeSlider", depth=0)
    sl = c.call("object_inspect", object="volumeSlider", methods=False)[1]
    geo = [l for l in sl.splitlines() if l.strip().startswith("geometry:")][0]
    width = json.loads(geo.split("=", 1)[1])["width"]
    r, text = c.call("mouse_drag", object="volumeSlider", x=3, y=8, toObject="volumeSlider", toX=width - 2, toY=8)
    r, text = c.call("object_inspect", object="volumeSlider", methods=False)
    check("value: int = 100" in text or "value: int = 99" in text, "mouse_drag moves the slider")
    r, text = c.call("events_read", minLevel="warning")
    check("dangerously high" in text, "warning from slider captured")

    r, text = c.call("mouse_scroll", object="volumeSlider", deltaY=3)
    r, text2 = c.call("object_inspect", object="volumeSlider", methods=False)
    check("value: int = 100" not in text2, f"mouse_scroll changes the slider ({text})")

    r, text = c.call("object_at", x=10, y=10)
    check(not r.get("isError"), f"object_at: {text.splitlines()[0]}")

    r, text = c.call("mouse_click", object="doesNotExist")
    check(r.get("isError") and "No object matches" in text, "unknown object gives a helpful error")
    r, text = c.call("mouse_click", x="nope", y=1)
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
    print("Local socket via qtmcp-bridge")
    # --wait is a flag; it must not swallow the socket name.
    bridge = subprocess.Popen([os.path.join(BUILD, "tools/bridge/qtmcp-bridge"), "--wait", LOCAL],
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
    r = rpc({"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {"name": "list_windows"}})
    check("QtMcp Widgets Demo" in r["result"]["content"][0]["text"], "tools/call over bridge")
    bridge.stdin.close()
    check(bridge.wait(5) == 0, "bridge exits cleanly on EOF")

    # Requests piped in with stdin closed straight away are still delivered and answered.
    lines = [json.dumps({"jsonrpc": "2.0", "id": 1, "method": "initialize",
                         "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                                    "clientInfo": {"name": "smoke", "version": "1"}}}),
             json.dumps({"jsonrpc": "2.0", "method": "notifications/initialized"}),
             json.dumps({"jsonrpc": "2.0", "id": 2, "method": "ping"}),
             json.dumps({"jsonrpc": "2.0", "id": 3, "method": "tools/list"})]
    piped = subprocess.run([os.path.join(BUILD, "tools/bridge/qtmcp-bridge"), LOCAL],
                           input=("\n".join(lines) + "\n").encode(), capture_output=True, timeout=30)
    answered = {json.loads(l).get("id") for l in piped.stdout.decode().splitlines() if l.strip()}
    check(piped.returncode == 0 and answered == {1, 2, 3},
          f"bridge answers every piped request after stdin closes (got ids {sorted(answered)})")


if __name__ == "__main__":
    sys.exit(main())
