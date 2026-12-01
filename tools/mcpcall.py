#!/usr/bin/env python3
"""mcpcall: call MCP tools on a Sonde HTTP server from the command line.

Usage:
    mcpcall.py list                          list the server's tools, one line each
    mcpcall.py describe [<tool> ...]         each tool's full description and arguments
                                             (every tool if none is named)
    mcpcall.py <tool> ['<json arguments>']   call a tool and print its result
    mcpcall.py reset                         forget the session (start a new one)

Options (before the command):
    --url URL       server endpoint (default: $SONDE_URL, else the "url" in the nearest
                    .qtmcp-run/endpoint.json, which qtmcp-run writes, else
                    http://127.0.0.1:8765/mcp)
    --image PATH    where to save images in the result (default: mcpcall-<n>.png)
    --token TOKEN   bearer token, if the server requires one (default: $SONDE_TOKEN)

Examples:
    mcpcall.py screenshot
    mcpcall.py mouse_click '{"object": "QPushButton[text=OK]"}'
    mcpcall.py --url http://127.0.0.1:8799/mcp events_read '{"limit": 5}'

The MCP session is created on first use and remembered in a file in a
per-user directory ($XDG_RUNTIME_DIR, or ~/.cache/mcpcall), so consecutive
calls share one session (which matters for events_read / events_wait sequence
numbers and log levels).
Only the Python standard library is used.
"""

import base64
import hashlib
import http.client
import json
import os
import sys
import textwrap
import urllib.parse


def session_dir():
    """A directory only the current user can write to (created if needed)."""
    runtime = os.environ.get("XDG_RUNTIME_DIR")
    path = runtime if runtime and os.path.isdir(runtime) else os.path.join(os.path.expanduser("~"), ".cache", "mcpcall")
    os.makedirs(path, mode=0o700, exist_ok=True)
    return path


def session_file(url):
    key = hashlib.sha1(url.encode()).hexdigest()[:12]
    return os.path.join(session_dir(), f"mcpcall-{key}.session")


def write_private(path, text):
    """Write text to path without following a symlink, readable by the user only."""
    flags = os.O_WRONLY | os.O_CREAT | os.O_TRUNC | getattr(os, "O_NOFOLLOW", 0)
    fd = os.open(path, flags, 0o600)
    with os.fdopen(fd, "w") as f:
        f.write(text)


_OLD_NAMES_WARNED = set()


def env(name, default=None):
    """Environment variable name (SONDE_...), or its old name (QTMCP_...) with a warning, read
    until Sonde 0.6 (design 0026)."""
    if name in os.environ:
        return os.environ[name]
    old = "QTMCP_" + name[len("SONDE_"):]
    if name.startswith("SONDE_") and old in os.environ:
        if old not in _OLD_NAMES_WARNED:
            _OLD_NAMES_WARNED.add(old)
            print(f"note: {old} is the old name of {name}, read until Sonde 0.6: set {name} instead",
                  file=sys.stderr)
        return os.environ[old]
    return default


TOKEN = env("SONDE_TOKEN", "")
EXPECTED_EXECUTABLE = None  # with a URL from endpoint.json: the build it belongs to


def post(url, message, session=None):
    parts = urllib.parse.urlsplit(url)
    conn = http.client.HTTPConnection(parts.hostname, parts.port or 80, timeout=330)
    headers = {"Content-Type": "application/json", "Accept": "application/json, text/event-stream"}
    if TOKEN:
        headers["Authorization"] = f"Bearer {TOKEN}"
    if session:
        headers["Mcp-Session-Id"] = session
    conn.request("POST", parts.path or "/", json.dumps(message), headers)
    response = conn.getresponse()
    body = response.read()
    if response.status == 401:
        sys.exit("mcpcall: the server refused the request: it needs the right bearer token (pass --token or set SONDE_TOKEN)")
    if "json" not in (response.getheader("Content-Type") or ""):
        return response.status, response.getheader("Mcp-Session-Id"), (body.decode(errors="replace") or None)
    return response.status, response.getheader("Mcp-Session-Id"), (json.loads(body) if body else None)


def new_session(url):
    status, session, body = post(url, {
        "jsonrpc": "2.0", "id": 0, "method": "initialize",
        "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                   "clientInfo": {"name": "mcpcall", "version": "1"}}})
    if status != 200 or not session:
        sys.exit(f"mcpcall: initialize failed (HTTP {status}): {body}")
    post(url, {"jsonrpc": "2.0", "method": "notifications/initialized"}, session)
    if EXPECTED_EXECUTABLE:
        check_executable(url, session)
    write_private(session_file(url), session)
    return session


def check_executable(url, session):
    """Stops if the server at url, found through endpoint.json, is another build's copy.

    The URL was right when qtmcp-run wrote it, but a copy started since may have
    taken another port, and another checkout's copy this one (design 0019).
    """
    status, _, body = post(url, {"jsonrpc": "2.0", "id": 0, "method": "tools/call",
                                 "params": {"name": "app_info", "arguments": {}}}, session)
    info = ((body or {}).get("result") or {}).get("structuredContent") if isinstance(body, dict) else None
    found = (info or {}).get("executable")
    if status == 200 and found and found != EXPECTED_EXECUTABLE:
        sys.exit(f"mcpcall: {url} is {found}, not this checkout's {EXPECTED_EXECUTABLE}. "
                 "Run `qtmcp-run endpoint` to find this checkout's copy.")


def request(url, method, params):
    path = session_file(url)
    session = open(path).read().strip() if os.path.exists(path) else None
    if not session:
        session = new_session(url)
    message = {"jsonrpc": "2.0", "id": 1, "method": method, "params": params}
    status, _, body = post(url, message, session)
    if status == 404:  # the server restarted or the session expired
        session = new_session(url)
        status, _, body = post(url, message, session)
    if status != 200:
        sys.exit(f"mcpcall: HTTP {status}: {body}")
    if "error" in body:
        sys.exit(f"mcpcall: {body['error'].get('message')}")
    return body["result"]


def first_sentence(text):
    """The first sentence of a tool description, for list."""
    text = " ".join(text.split())
    end = text.find(". ")
    return text if end < 0 else text[:end + 1]


def describe(tool):
    """A tool's name, title, description and arguments, as describe prints them."""
    lines = [tool["name"] + (f": {tool['title']}" if tool.get("title") else "")]
    lines += textwrap.wrap(" ".join(tool.get("description", "").split()), 78,
                           initial_indent="  ", subsequent_indent="  ")
    schema = tool.get("inputSchema", {})
    required = set(schema.get("required", []))
    properties = schema.get("properties", {})
    if properties:
        lines.append("  Arguments:")
    for name, prop in sorted(properties.items(), key=lambda p: p[0] not in required):
        kind = prop.get("type", "")
        if "enum" in prop:
            kind = " | ".join(json.dumps(v) for v in prop["enum"])
        elif kind == "array" and "items" in prop:
            items = prop["items"]
            kind = "array of " + (" | ".join(json.dumps(v) for v in items["enum"])
                                  if "enum" in items else items.get("type", "values"))
        head = f"    {name} ({kind}{', required' if name in required else ''})"
        text = " ".join(prop.get("description", "").split())
        lines += textwrap.wrap(f"{head}: {text}" if text else head, 78,
                               subsequent_indent="        ")
    return "\n".join(lines)


def endpoint_url():
    """The "url" and "executable" of the nearest .qtmcp-run/endpoint.json, from here upwards.

    qtmcp-run writes it with this checkout's endpoints, so with several
    checkouts, each one's mcpcall.py reaches its own application.
    """
    here = os.getcwd()
    while True:
        try:
            with open(os.path.join(here, ".qtmcp-run", "endpoint.json"), encoding="utf-8") as f:
                record = json.load(f)
            if record.get("url"):
                return record["url"], record.get("executable")
        except (OSError, ValueError, AttributeError):
            pass
        parent = os.path.dirname(here)
        if parent == here:
            return None, None
        here = parent


def main():
    args = sys.argv[1:]
    url = env("SONDE_URL")
    if not url:
        global EXPECTED_EXECUTABLE
        url, EXPECTED_EXECUTABLE = endpoint_url()
        url = url or "http://127.0.0.1:8765/mcp"
    image = None
    while args and args[0].startswith("--"):
        option = args.pop(0)
        if option == "--url" and args:
            url = args.pop(0)
        elif option == "--token" and args:
            global TOKEN
            TOKEN = args.pop(0)
        elif option == "--image" and args:
            image = args.pop(0)
        else:
            sys.exit(__doc__)
    if not args:
        sys.exit(__doc__)

    command = args[0]
    try:
        if command == "reset":
            if os.path.exists(session_file(url)):
                os.remove(session_file(url))
            return
        if command == "list":
            for tool in request(url, "tools/list", {})["tools"]:
                print(f"{tool['name']:22} {first_sentence(tool.get('description', ''))}")
            print("\n`mcpcall.py describe <tool>` gives a tool's full description and arguments.")
            return
        if command == "describe":
            tools = request(url, "tools/list", {})["tools"]
            wanted = args[1:]
            unknown = [n for n in wanted if n not in {t["name"] for t in tools}]
            if unknown:
                sys.exit(f"mcpcall: no such tool: {', '.join(unknown)} (see `mcpcall.py list`)")
            print("\n\n".join(describe(t) for t in tools if not wanted or t["name"] in wanted))
            return
        arguments = json.loads(args[1]) if len(args) > 1 else {}
        result = request(url, "tools/call", {"name": command, "arguments": arguments})
    except ConnectionRefusedError:
        sys.exit(f"mcpcall: nothing is listening at {url}")
    except OSError as e:
        sys.exit(f"mcpcall: {e}")

    images = 0
    for block in result.get("content", []):
        if block["type"] == "text":
            print(block["text"])
        elif block["type"] == "image":
            images += 1
            ext = "jpg" if block.get("mimeType") == "image/jpeg" else "png"
            path = image if image and images == 1 else f"mcpcall-{images}.{ext}"
            with open(path, "wb") as f:
                f.write(base64.b64decode(block["data"]))
            print(f"[image saved to {path}]")
    if result.get("isError"):
        sys.exit(1)


if __name__ == "__main__":
    main()
