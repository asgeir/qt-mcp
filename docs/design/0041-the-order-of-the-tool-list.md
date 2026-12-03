# 0041: The order of the tool list

| | |
|---|---|
| **Status** | Implemented |
| **Implemented in** | "Implement design 0041: the order of the tool list" (2026-12-03) |
| **Created** | 2026-12-03 |
| **Updated** | 2026-12-03 |
| **Related** | [0039](0039-testing-the-tool-list.md) (the tool-list test), [0040](0040-what-the-model-sees.md) (the message first in a result), [0027](0027-tool-names-and-token-cost.md) (names and groups) |

## Summary

Sonde lists its tools in alphabetical order, because it keeps them in a map
by name: `action_list` first, `window_screenshot` last. An agent reads the
list in that order, and what it reads first shapes what it reaches for. This
design orders the list from the most generally useful tools to the most
conditionally useful, in the order of a typical session: look, act, check,
then diagnose.

## Motivation

**Order matters to agents.** It took the maintainer several rounds of
reordering Sonde's guides before agents used the MCP tools instead of the
`sonde` command line: an agent tends to take the first route that looks like
it works. Design 0040 makes the same point inside a result, where `$message`
comes before the data.

**Today's order is an accident.** `ServerPrivate::tools` is a
`QMap<QString, ToolEntry>`, so `tools/list` is sorted by name. The first
tools an agent reads are `action_list`, `app_info`, `app_stall_arm` and
`app_status`; the ones it uses most come later.

**What agents use most.** In the tool-list test's second run (26 runs, after
0040): `object_inspect` 38 calls, `input_click` 36, `object_tree` 23,
`window_list` 19, `window_screenshot` 18, `model_read` 16, `state_wait` 10,
`input_text` 8. In the Wireshark field test: `input_click` 18,
`window_screenshot` 12, `model_read` 10, `object_tree` 8. Both depend on
their tasks, but they agree with the typical session in tools.md.

**Claude Code keeps the server's order, as far as we can tell:** its session
start lists Sonde's tools in the order `tools/list` gave them. Since that
order was alphabetical, the transcripts can't show whether Claude Code sorts
them itself; the first run after this change will.

**Goals:**
- The tools an agent needs in almost every session come first.
- An application's own tools aren't buried among Sonde's.
- The order is stated in one place, and a test keeps it.

**Non-goals:**
- Removing or hiding tools (version C of design 0039, not warranted).
- Ordering an application's own tools among themselves beyond the order it
  adds them.

## Design

### 1. Sonde's tools in the order of a typical session

| | Tools |
|---|---|
| Look | `window_list`, `window_screenshot`, `object_tree`, `object_inspect`, `object_at` |
| Act | `input_click`, `input_text`, `input_keys`, `input_scroll`, `input_drag`, `input_move` |
| Wait and check | `state_wait`, `event_read`, `event_wait` |
| Data and commands | `model_read`, `model_locate`, `action_list`, `object_invoke`, `object_set` |
| What changed | `state_snapshot`, `state_diff` |
| Layout | `layout_explain`, `layout_overflow` |
| Signals | `signal_watch`, `signal_unwatch`, `signal_trace_start`, `signal_trace_stop` |
| The application | `app_info`, `app_status`, `app_stall_arm`, `window_resize` |
| QML | `qml_eval`, `qml_binding` |
| Windows of the agent's own | `ui_template_list`, `ui_open`, `ui_close`, `ui_template_save`, `ui_template_delete` |

Within a row, the more general tool comes first.

### 2. An application's own tools first

An application's tools (added with `Server::addTool()`) come before Sonde's,
in the order it adds them (decision 2).

### 3. Where the order lives

A private list of Sonde's tool names, in this order, in the server
(`dispatch.cpp`, where `publishCatalog()` builds the list). A tool on it is
placed at its rank; a tool not on it is an application's, placed by when it
was added. The tools are still kept by name for lookups; only the published
list is ordered.

### 4. The same order elsewhere

- `sonde tools` and `sonde describe` print the list in the server's order,
  so they follow on their own.
- The tool tables in README.md and tools.md keep their grouping by purpose;
  `tests/gui/test_catalogue.cpp` checks only that they name every tool.

### 5. Tests

- The catalogue test checks Sonde's order: the published list, with an
  application tool added, is that tool, then the list above.
- Every tool `installStandardTools()` and `installQmlTools()` add is on the
  list: a new Sonde tool that isn't would be taken for an application's and
  placed first, so the test fails until it is ranked.

## Implementation notes

In "Implement design 0041: the order of the tool list" (2026-12-03).

- **`sondeToolOrder()`** in `dispatch.cpp` holds the ranks;
  `publishCatalog()` sorts by rank, an application's tools (rank -1) first,
  then by when each was first added. `ToolEntry::added` records that, and
  `ServerPrivate::insertTool()` keeps a replaced tool's place.
- **The test,** `GuiTest.ToolsAreListedAsATypicalSessionGoes`, checks the
  whole published order, so a standard tool left off the ranks fails it; and
  that two application tools come first, in the order added, after one of
  them is replaced.
- **Claude Code sorts the tools itself.** The single-task run of decision 4
  found the session's tool list alphabetical although the server sent the
  new order. A second run asked the agent for its first and last five tools
  as presented: alphabetical, "with no exceptions" (Claude Code 2.1.311,
  2026-12-03). So the Motivation's "Claude Code keeps the server's order"
  was wrong. In Claude Code the order changes nothing an agent sees,
  application tools first included: a tool's place comes from its name.
  It still holds for `sonde tools`, `sonde describe` and `sonde types`, and
  for clients that keep the server's order. What does reach a Claude Code
  agent in Sonde's order is the server's instructions, each description and
  each result (`$message` first, design 0040). The maintainer's idea of
  comparing the list against Sonde's part reversed couldn't be run on the
  list as it is: both orders reach the agent alike.
- **The order, tested anyway** (2026-12-03), to have the datapoint. A build
  that was never merged gave Sonde's tools prefixes, `t01_` to `t38_`, which
  Claude Code's sorting keeps: arm P in this design's order, arm R
  reversed, every tool name in the instructions, descriptions and results
  rewritten to match. 13 tasks per arm, Haiku 5.5, one run each. Both passed
  12 of 13, failing the same task the same way. Leaving out one run in which
  the agent wrote its own chart window (28 calls, as one did in the first
  run, alphabetically), the arms used the same tokens and calls to within
  1%: 1.13 M and 105 calls against 1.12 M and 104. The one difference was
  the first move: with `window_list` first, 10 of 13 runs started with it;
  with it last, 6 did, and the rest started with `object_tree`. So the order
  nudges where an agent starts and changed nothing it achieved here; the
  prefixes aren't worth breaking the names for.
- **extending.md** tells application authors their tools come first, and to
  add the most useful one first.

## Decisions as proposed

1. **The order:** the typical session's order. Settled; see below.
2. **An application's own tools:** first, in the order added. Settled; see below.
3. **The mechanism:** a private ranked list in the server. Settled; see below.
4. **Checking that it helps:** one single-task run. Settled; see below.

## Decisions

Settled one at a time, in the order above.

1. **The order:** the typical session's order, as in the table in Design 1:
   look, act, wait and check, data and commands, what changed, layout,
   signals, the application, QML, and windows of the agent's own. Ranking by
   call counts would follow the tasks that happened to be written; the counts
   agree with the session order at the top (2026-12-03).
2. **An application's own tools:** first, before Sonde's, in the order the
   application adds them. The maintainer: an agent shouldn't spend calls
   inspecting the object tree when the application has a bespoke operation
   for the job. Placed after Sonde's 38, such a tool is easy to miss
   (2026-12-03).
3. **The mechanism:** a private list of Sonde's tool names in the server,
   where the published list is built; any other tool is an application's. A
   test fails if a standard tool isn't on it. A public `ToolDefinition` field
   for interleaving can be added in 1.x if someone needs it (2026-12-03).
4. **Checking it:** one run of one task of the tool-list test, to see the
   order Claude Code shows; no full rerun for this alone. The next full run
   measures it with whatever changes next (2026-12-03).

## Alternatives considered

- **Keep alphabetical order:** predictable for a person scanning the list,
  but agents read it front to back, and the general tools come late.
- **Fewer tools in the list by default** (design 0039's version C): the test
  showed no tool confusing the agents, so there is nothing to hide yet.

## References

- `src/core/dispatch.cpp` (`publishCatalog()`), `src/core/server_p.h`
  (`ServerPrivate::tools`)
- `tests/gui/test_catalogue.cpp`
- [docs/field-tests/tool-list.md](../field-tests/tool-list.md),
  [docs/field-tests/wireshark.md](../field-tests/wireshark.md)
- [tools.md](../guide/tools.md), "What a typical agent session looks like"
