# The tool-list test

Does Sonde's tool list explain itself well enough, and is it bigger than it needs
to be? This test gives small tasks on the example applications to fresh agents
that have **only Sonde's tools**, and checks the results with a script. Design
[0039](../../docs/design/0039-testing-the-tool-list.md) says why it is built this
way.

It is never part of `tools/check.py` or CI: it needs a signed-in Claude Code, and
every run costs tokens.

## What it runs

- `tasks.py`: 13 tasks on the widgets and Quick demos, `acme-orders`, `parts-bin`
  and the Chores application. Each has a prompt that names no tool, a set-up, the
  tools that answer it, the route a skilled user would take, and a check: of the
  agent's final answer, of the application's state afterwards, or both.
- `run.py`: for each task and each version of the list, it starts the
  application offscreen, makes the set-up calls, runs
  `claude -p` in the workspace, and scores the transcript.

Each agent runs with:
- Sonde as its only MCP server (`--mcp-config`, `--strict-mcp-config`), through
  `sonde-bridge`;
- no built-in tools (`--tools ""`), so it can't read files or run commands;
- no saved session (`--no-session-persistence`).

Versions of the list: only **A**, the list as built. The first runs compared it
with **B**, every description cut to its first sentence and every argument's to
a few words; B did as well, and became Sonde's list
([the report](../../docs/field-tests/tool-list.md)). To compare a new variant,
give it a switch in the application's environment and add it to `VERSIONS` in
`run.py`.

## Running it

Build first (`cmake --build build`). Then make an empty folder outside any
checkout, so no `CLAUDE.md` is found above it, and trust it once by starting
`claude` there and accepting the prompt. Keep the results out of the repository.

```bash
python3 tests/tool-list/run.py --build build --workspace ~/tool-list/workspace --results ~/tool-list/results
```

Options:
- `--model`: `claude-haiku-5-5` by default.
- `--versions A`: which versions of the list (`VERSIONS` in `run.py`).
- `--tasks lowest-stock,greet`: only those tasks.
- `--timeout 600`: the most seconds one run may take.

Each run leaves its transcript (`<task>-<version>.jsonl`) and its score
(`<task>-<version>.json`) in a folder named after the time, with a `summary.md`
table: passed, whether a tool that answers the task was used, calls, failed
calls, turns and tokens.

## Checking the test itself

```bash
python3 tests/tool-list/run.py --build build --results /tmp/tool-list --dry-run
```

`--dry-run` runs each task's known route instead of a model, and costs nothing.
It also checks that no task's check passes when nothing was done. Run it after
changing a task, an example, or a tool the routes use.

## Adding a task

Give it a prompt a person would write, without tool names. Check what the
agent can't fake: the application's state afterwards where there is one, and
exact values in the answer. Then run `--dry-run --tasks <id>`.

The planted bugs in `acme-orders` and the Chores application are part of some
tasks: never fix them (AGENTS.md).
