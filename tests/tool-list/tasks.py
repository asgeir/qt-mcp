"""The tool-list test's tasks (design 0039): each a question or an action on one of Sonde's
example applications, with an answer a script can check.

A task has:
- app, args, env: the program under the build directory, and how to start it;
- prompt: what the agent is asked, without naming a tool;
- setup: tool calls the runner makes first, as (tool, arguments) pairs, or ("sleep", s);
- tools: the tools that answer it; using one of them counts as finding the way;
- route: what a skilled user would call, for --dry-run, which checks the task itself;
- check(answer, app): (passed, why), from the final answer and the application's state.

The planted bugs in acme-orders and the Chores application are used as they are, never
fixed (AGENTS.md).
"""

import json
import os
import tempfile
import time
from dataclasses import dataclass, field


@dataclass
class Task:
    id: str
    app: str
    prompt: str
    tools: list
    route: list
    check: object
    setup: list = field(default_factory=list)
    args: list = field(default_factory=list)
    env: dict = field(default_factory=dict)


def mentions(*needles, any_of=()):
    """A check that the answer mentions every needle (case-insensitively), and at least one
    of any_of if given."""
    def check(answer, app):
        text = answer.lower()
        missing = [n for n in needles if n.lower() not in text]
        if missing:
            return False, "the answer doesn't mention " + ", ".join(repr(m) for m in missing)
        if any_of and not any(a.lower() in text for a in any_of):
            return False, "the answer mentions none of " + ", ".join(repr(a) for a in any_of)
        return True, ""
    return check


def state(tool, arguments, *needles):
    """A check that a tool's result, called by the runner afterwards, contains every needle."""
    def check(answer, app):
        text = app.call(tool, arguments)
        missing = [n for n in needles if n not in text]
        if missing:
            return False, f"{tool} {json.dumps(arguments)} doesn't show " + ", ".join(
                repr(m) for m in missing)
        return True, ""
    return check


def windows(at_least):
    """A check that the application has at least that many windows open."""
    def check(answer, app):
        found = json.loads(app.call("window_list", {}))["windows"]
        if len(found) < at_least:
            return False, f"{len(found)} window(s) open, not {at_least}"
        return True, ""
    return check


def both(*checks):
    def check(answer, app):
        for c in checks:
            passed, why = c(answer, app)
            if not passed:
                return passed, why
        return True, ""
    return check


#: In a task's args: a new, empty chores file for each run, so no run sees another's chores.
FRESH_CHORES_FILE = "{fresh-chores-file}"


_created = []


def chores_file():
    """A fresh, empty chores file, so each run starts with no chores."""
    fd, path = tempfile.mkstemp(prefix="tool-list-chores-", suffix=".json")
    os.write(fd, b"[]")
    os.close(fd)
    _created.append(path)
    return path


def remove_created_files():
    """Removes the files the runs were given."""
    for path in _created:
        if os.path.exists(path):
            os.remove(path)
    _created.clear()


WIDGETS = "examples/widgets/sonde-widgets-demo"
QUICK = "examples/quick/sonde-quick-demo"
ACME = "examples/acme-orders/acme-orders"
PARTS = "examples/parts-bin/parts-bin"
CHORES = "examples/ticket-triage/app/chores"

COUPON = [("input_text", {"object": "#couponEdit", "text": "SAVE10"}),
          ("input_click", {"object": "#applyCoupon"})]

TASKS = [
    # What is shown: a table.
    Task("lowest-stock", PARTS,
         "Which part has the fewest pieces in stock, and how many are there? Also give the "
         "total value of all the parts, as the application shows it.",
         tools=["model_read"],
         route=[("model_read", {"object": "#partsTable", "rows": 20}),
                ("object_inspect", {"object": "#totalsLabel", "filter": "text"})],
         check=mentions("7805", "$34.13")),

    # Find a row and act on it.
    Task("restock", PARTS,
         "Restock the 10 µF capacitor once, with the application's own button for it.",
         tools=["model_locate", "input_click"],
         route=[("object_invoke", {"object": "#partsTable", "method": "selectRow",
                                   "args": [3]}),
                ("input_click", {"object": "#restock"})],
         check=state("model_read", {"object": "#partsTable", "find": "C-10U"}, "\"quantity\":13")),

    # Typing and clicking.
    Task("greet", WIDGETS,
         "Greet Ada in the application, with shouting turned on.",
         tools=["input_text", "input_click"],
         route=[("input_text", {"object": "#nameEdit", "text": "Ada"}),
                # The box's middle is past the end of its label, where a click is
                # ignored: click the box itself, near its left edge.
                ("input_click", {"object": "#shoutCheck", "x": 8, "y": 8}),
                ("input_click", {"object": "#greetButton"})],
         check=state("object_inspect", {"object": "#greetingLabel", "filter": "text"},
                     "HELLO, ADA!"),
         args=["--port", "0"]),

    # The application's log.
    Task("warning", WIDGETS,
         "The application logged a warning a moment ago. What did it say?",
         tools=["event_read", "event_wait"],
         setup=[("object_set", {"object": "#volumeSlider", "property": "value", "value": 95})],
         route=[("event_read", {"minLevel": "warning"})],
         check=mentions("Volume dangerously high", "95"),
         args=["--port", "0"]),

    # Menus and the application's own commands.
    Task("clear-history", WIDGETS,
         "Clear the greeting history with the application's own command for it, the one in "
         "its menu, not by editing the list.",
         tools=["action_list", "object_invoke", "input_keys"],
         setup=[("input_text", {"object": "#nameEdit", "text": "Bob"}),
                ("input_click", {"object": "#greetButton"})],
         route=[("action_list", {}),
                ("object_invoke", {"object": "#clearAction", "method": "trigger"})],
         check=both(state("model_read", {"object": "#historyList"}, "0 row(s)"),
                    state("event_read", {"contains": "History cleared"}, "History cleared")),
         args=["--port", "0"]),

    # What changed.
    Task("what-changes", ACME,
         "Apply the coupon SAVE10. Then tell me every object whose visibility changed "
         "because of it, by its objectName.",
         tools=["state_snapshot", "state_diff", "object_tree"],
         route=[("state_snapshot", {})] + COUPON + [("state_diff", {"from": "s1"})],
         check=mentions("toast")),

    # Where the input went.
    Task("blocked-click", ACME,
         "Clicking 'Place order' doesn't seem to place an order. Find out what receives the "
         "click instead, and give its objectName.",
         tools=["input_click", "object_at"],
         setup=COUPON + [("sleep", 2)],
         route=[("input_click", {"object": "#placeOrder"})],
         check=mentions("toast")),

    # Why it is that size.
    Task("button-size", ACME,
         "How wide and how tall is the 'Place order' button, in pixels, and what sets its "
         "height?",
         tools=["layout_explain", "object_inspect"],
         route=[("layout_explain", {"object": "#placeOrder"})],
         check=mentions("342", "40", any_of=["minimum"])),

    # Something that is there only briefly.
    Task("brief-message", ACME,
         "Apply the coupon SAVE10. A confirmation message appears and is cleared a moment "
         "later. Report its exact text.",
         tools=["state_wait", "event_wait", "object_inspect", "input_click"],
         route=COUPON + [("object_inspect", {"object": "#toast", "filter": "text"})],
         check=mentions("Coupon SAVE10 applied!")),

    # Signals.
    Task("signal", PARTS,
         "Take one 220 Ω resistor out of stock with the application's button. Which signal "
         "does the inventory model emit when its totals change? Give the signal's name.",
         tools=["signal_watch", "signal_trace_start", "object_inspect"],
         route=[("object_inspect", {"object": "inventory", "filter": "changed",
                                    "methods": True})],
         check=mentions("totalsChanged")),

    # QML state.
    Task("qml-count", QUICK,
         "Greet three times in the application. Then tell me how many greetings the window "
         "has counted, according to its own property.",
         tools=["qml_eval", "object_inspect"],
         route=[("input_click", {"object": "#greetButton"}),
                ("input_click", {"object": "#greetButton"}),
                ("input_click", {"object": "#greetButton"}),
                ("qml_eval", {"object": "#mainWindow", "expression": "count"})],
         check=both(mentions("3"),
                    state("qml_eval", {"object": "#mainWindow", "expression": "count"}, "3"))),

    # A window of Sonde's own.
    Task("chart", WIDGETS,
         "Open a window that shows the volume slider's value over time, as a chart.",
         tools=["ui_open"],
         route=[("ui_open", {"template": "strip-chart",
                             "objects": {"target": "#volumeSlider"}})],
         # Any title will do: agents name the window themselves.
         check=windows(2),
         args=["--port", "0"]),
]


def _chores_task():
    """The Chores application's first planted bug (CH-1): ticking a chore doesn't update the
    open count. The answer is the label's text after ticking: still "1 open"."""
    return Task("open-count", CHORES,
                "Add a chore called 'Water plants', then mark it done. What does the label "
                "with the number of open chores say afterwards?",
                tools=["input_text", "input_click", "object_inspect"],
                route=[("input_text", {"object": "#newChore", "text": "Water plants"}),
                       ("input_keys", {"object": "#newChore", "keys": "Return"}),
                       ("input_click", {"object": "#choreList", "x": 12, "y": 10}),
                       ("object_inspect", {"object": "#openCount", "filter": "text"})],
                check=both(mentions("1 open"),
                           state("model_read", {"object": "#choreList",
                                                "roles": ["display", "checkState"]},
                                 "\"checkState\":\"checked\"")),
                args=["--file", FRESH_CHORES_FILE])


TASKS.append(_chores_task())


def expand_args(args):
    """A task's args for one run, with FRESH_CHORES_FILE made into a new file."""
    return [chores_file() if a == FRESH_CHORES_FILE else a for a in args]


def sleep_or_call(app, tool, arguments):
    """A set-up step: ("sleep", seconds) waits, anything else is a tool call."""
    if tool == "sleep":
        time.sleep(arguments)
        return ""
    return app.call(tool, arguments)
