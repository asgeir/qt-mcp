#!/usr/bin/env python3
"""Checks the parts of the ticket-triage example that need no model or API key.

    python3 examples/ticket-triage/check.py [--sonde SONDE] CHORES [CHORES_TESTS]

CHORES is the built Chores application, CHORES_TESTS its test program, and
SONDE the compiled sonde (by default, the one on PATH). ctest runs this as
TicketTriage.Example (tests/CMakeLists.txt). It checks:

1. the stand-in ticket server: listing, claiming (once), triage, comments and
   attachments, and that it refuses files from outside --files-from;
2. Chores' own tests pass, as they do in the agent's worktree before a fix;
3. each planted bug still reproduces, by playing the minimal steps a good
   triage finds (see README.md, "What a good result looks like") through
   `sonde start` and Sonde's tools, as the agent does.

If 3 fails, someone fixed a planted bug in the example by mistake, or Sonde's
tools changed what they report. Either way the example no longer shows what
its README says.

Standard library only.
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
SONDE = "sonde"  # main() sets the path
TICKET_SERVER = os.path.join(HERE, "tickets", "server.py")

failures = 0


def check(ok, what):
    global failures
    print(("  ok   " if ok else "  FAIL ") + what, flush=True)
    if not ok:
        failures += 1
    return ok


# --- the ticket server ------------------------------------------------------------------

class StdioClient:
    """An MCP client for a server on stdio (newline-delimited JSON-RPC)."""

    def __init__(self, command):
        self.process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.next_id = 1
        self.request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                    "clientInfo": {"name": "check", "version": "1"}})
        self.send({"jsonrpc": "2.0", "method": "notifications/initialized"})

    def send(self, message):
        self.process.stdin.write(json.dumps(message) + "\n")
        self.process.stdin.flush()

    def request(self, method, params):
        self.next_id += 1
        self.send({"jsonrpc": "2.0", "id": self.next_id, "method": method, "params": params})
        return json.loads(self.process.stdout.readline())["result"]

    def call(self, name, args):
        """(structured content, whether it is an error) of a tool call."""
        result = self.request("tools/call", {"name": name, "arguments": args})
        return result.get("structuredContent"), bool(result.get("isError"))

    def close(self):
        self.process.stdin.close()
        self.process.wait(10)


def check_ticket_server(work):
    print("ticket server", flush=True)
    store, files = os.path.join(work, "store"), os.path.join(work, "files")
    os.makedirs(files)
    shot = os.path.join(files, "shot.png")
    with open(shot, "wb") as f:
        f.write(b"\x89PNG not really")
    outside = os.path.join(work, "secret.txt")
    with open(outside, "w") as f:
        f.write("not for tickets")

    server = StdioClient([sys.executable, TICKET_SERVER, "--store", store, "--files-from", files])
    tools = {t["name"] for t in server.request("tools/list", {})["tools"]}
    check({"tickets_list", "ticket_get", "ticket_claim", "ticket_triage", "ticket_comment",
           "ticket_attach", "ticket_set_status"} <= tools, "it has the tools the prompts name")
    new, _ = server.call("tickets_list", {"status": "new"})
    check([t["id"] for t in new["tickets"]] == ["CH-1", "CH-2", "CH-3"], "the three seed tickets are new")
    _, error = server.call("ticket_claim", {"id": "CH-1", "by": "check"})
    check(not error, "a new ticket can be claimed")
    _, error = server.call("ticket_claim", {"id": "CH-1", "by": "another"})
    check(error, "but only once")
    _, error = server.call("ticket_triage", {"id": "CH-1", "reproduced": True, "steps": ["a", "b"],
                                             "observed": "o", "environment": "e"})
    check(not error, "triage is recorded")
    server.call("ticket_comment", {"id": "CH-1", "text": "hello"})
    _, error = server.call("ticket_attach", {"id": "CH-1", "path": shot})
    check(not error, "a file under --files-from can be attached")
    _, error = server.call("ticket_attach", {"id": "CH-1", "path": outside})
    check(error, "a file outside it can't")
    _, error = server.call("ticket_set_status", {"id": "CH-1", "status": "done"})
    check(error, "an unknown status is refused")
    server.close()

    # A second server on the same store sees what the first wrote.
    server = StdioClient([sys.executable, TICKET_SERVER, "--store", store])
    ticket, _ = server.call("ticket_get", {"id": "CH-1"})
    server.close()
    check(ticket["status"] == "triaged" and ticket["triage"]["steps"] == ["a", "b"]
          and ticket["comments"][0]["text"] == "hello" and len(ticket["attachments"]) == 1,
          "a second server reads the same store")
    attached = os.path.join(store, ticket["attachments"][0]["file"])
    check(os.path.isfile(attached), "the attachment was copied into the store")


# --- Chores, through sonde ----------------------------------------------------------------

class Chores:
    """Chores started by `sonde start` in a project of its own, with a fresh chores file."""

    def __init__(self, work, executable):
        # As realpath() spells it, as the application does: on Windows, a temporary
        # directory's path may have 8.3 short names in it, and sonde would wait for an
        # application in a directory of another name (as in tests/smoke/common.py).
        self.root = os.path.join(os.path.realpath(work), "project")
        os.makedirs(os.path.join(self.root, ".sonde"))
        config = {"run": [executable, "--file", "chores.json"],
                  "env": {"QT_QPA_PLATFORM": "offscreen"},
                  "local": f"chores-check-{os.getpid()}-{{instance}}", "http": "{instance}"}
        with open(os.path.join(self.root, ".sonde", "config.json"), "w") as f:
            json.dump(config, f)
        self.restart()

    def sonde(self, *args):
        try:
            result = subprocess.run([SONDE, *args], cwd=self.root, capture_output=True, text=True, timeout=60)
        except subprocess.TimeoutExpired as e:
            log = subprocess.run([SONDE, "log", "-n", "40"], cwd=self.root, capture_output=True, text=True,
                                 timeout=10)
            raise RuntimeError(f"sonde {' '.join(args)} timed out:\n{e.stdout or ''}{e.stderr or ''}\n"
                               f"sonde log:\n{log.stdout}{log.stderr}") from None
        if result.returncode != 0:
            raise RuntimeError(f"sonde {' '.join(args)} failed:\n{result.stdout}{result.stderr}")
        return result.stdout

    def restart(self):
        """Starts Chores, or quits and starts it again: the chores file stays."""
        self.sonde("restart", "--no-build")
        with open(os.path.join(self.root, ".sonde", "state", "endpoint.json")) as f:
            self.url = json.load(f)["url"]
        self.session = None
        self.request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                    "clientInfo": {"name": "check", "version": "1"}})

    def stop(self):
        self.sonde("stop")

    def request(self, method, params):
        headers = {"Content-Type": "application/json", "Accept": "application/json, text/event-stream"}
        if self.session:
            headers["Mcp-Session-Id"] = self.session
        body = json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": params}).encode()
        with urllib.request.urlopen(urllib.request.Request(self.url, body, headers), timeout=30) as reply:
            self.session = reply.headers.get("Mcp-Session-Id") or self.session
            return json.loads(reply.read())["result"]

    def call(self, name, args):
        """The structured content of a tool call, or its text if it has none."""
        result = self.request("tools/call", {"name": name, "arguments": args})
        if result.get("isError"):
            raise RuntimeError(f"{name} {args} failed: {result['content'][0]['text']}")
        return result.get("structuredContent") or result["content"][0]["text"]

    # The steps a ticket's reproduction is made of.

    def add(self, title):
        self.call("input_text", {"object": "newChore", "text": title + "\n"})

    def select(self, row):
        cell = self.call("model_locate", {"object": "choreList", "row": row})
        self.call("input_click", {"window": cell["window"], "x": cell["centerX"], "y": cell["centerY"]})

    def tick(self, row):
        self.select(row)
        self.call("input_keys", {"object": "choreList", "keys": "Space"})

    def click(self, name):
        self.call("input_click", {"object": name})

    def chores(self):
        """[(title, done)] of the chores the list shows."""
        read = self.call("model_read", {"object": "choreList", "roles": ["display", "checkState"]})
        return [(row["cells"][0]["display"], row["cells"][0]["checkState"] == "checked") for row in read["rows"]]

    def open_count(self):
        text = self.call("object_inspect", {"object": "openCount", "methods": False})
        return re.search(r'text="([^"]*)"', text).group(1)


def ch1(app):
    """CH-1: ticking a chore off leaves the open count as it was."""
    app.add("Water plants")
    app.tick(0)
    check(app.chores() == [("Water plants", True)], "CH-1: the chore is ticked")
    count = app.open_count()
    return count == "1 open", f'after ticking the only chore, the count says "{count}"'


def ch2(app):
    """CH-2: with done chores hidden, Remove takes a hidden chore instead of the selected one."""
    app.add("Buy milk")
    app.add("Pay rent")
    app.tick(0)
    app.click("hideDone")
    check(app.chores() == [("Pay rent", False)], "CH-2: only the open chore is shown")
    app.select(0)
    app.click("removeButton")
    app.click("hideDone")
    left = app.chores()
    return left == [("Pay rent", False)], f"after removing Pay rent, the list holds {left}"


def ch3(app):
    """CH-3: after a restart, a new chore shares an id with an old one, and Remove takes the old one."""
    app.add("Book dentist")
    app.restart()
    app.add("Take out bins")
    app.select(1)
    app.click("removeButton")
    left = app.chores()
    return left == [("Take out bins", False)], f"after removing Take out bins, the list holds {left}"


def check_bugs(work, executable):
    print("planted bugs (each must still reproduce)", flush=True)
    for repro in (ch1, ch2, ch3):
        ticket = repro.__name__.upper().replace("CH", "CH-")
        app = Chores(os.path.join(work, ticket), executable)
        try:
            reproduced, observed = repro(app)
            check(reproduced, f"{ticket} reproduces: {observed}" if reproduced else
                  f"{ticket} no longer reproduces ({observed}). Was the planted bug fixed?")
        finally:
            app.stop()


def main():
    global SONDE
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sonde", default=shutil.which("sonde"), help="the compiled sonde")
    parser.add_argument("chores")
    parser.add_argument("chores_tests", nargs="?")
    options = parser.parse_args()
    if not options.sonde:
        parser.error("no sonde on PATH: give the compiled one with --sonde")
    SONDE = os.path.abspath(options.sonde)
    executable = os.path.abspath(options.chores)
    with tempfile.TemporaryDirectory(prefix="ticket-triage-") as work:
        check_ticket_server(work)
        if options.chores_tests:
            print("Chores' tests", flush=True)
            result = subprocess.run([options.chores_tests], capture_output=True, text=True)
            check(result.returncode == 0, "they pass" if result.returncode == 0 else
                  f"they fail:\n{result.stdout}{result.stderr}")
        check_bugs(work, executable)
    print("ticket-triage example: " + ("ok" if failures == 0 else f"{failures} check(s) failed"))
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
