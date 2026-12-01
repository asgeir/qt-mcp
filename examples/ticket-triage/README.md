# Ticket triage: an agent that reproduces, minimises and fixes bug tickets

An example of what Sonde makes possible: a loop that takes bug tickets from a
tracker, has an agent reproduce each one in the running application, cut the
steps down to the ones that matter, record them on the ticket with
screenshots and the environment, and then spend a fixed time trying to fix
it. [notes/guide/ticket-triage.md](../../notes/guide/ticket-triage.md)
explains how it works, why it must run in a disposable container, and what a
good result looks like.

| Path | What it is |
|------|------------|
| `app/` | **Chores**, a small Qt Widgets to-do list with three bugs planted in it, and the files an agent needs to work on it: `.sonde/config.json` and `CLAUDE.md` |
| `tickets/seed.json` | The three tickets: an easy one, one whose report has far too many steps, and one that depends on state from an earlier run |
| `tickets/server.py` | A stand-in bug tracker: an MCP server on stdio that keeps tickets in a JSON file. A real tracker's MCP server slots in instead |
| `agent/triage.py` | The loop. It claims tickets over MCP and runs Claude Code (`claude -p`) on each, with time limits |
| `Dockerfile` | The disposable container the loop runs in |
| `check.py` | What CI checks without a model: the ticket server, Chores' tests, and that each planted bug still reproduces |

**Don't fix the bugs in `app/`.** They are what the agent is meant to find, and
`check.py` fails if one stops reproducing. The container copies `app/` alone,
without this README or the guide, so the agent can't read the answers.

## Run it

You need Docker and an Anthropic API key. From the root of the Sonde checkout:

```bash
docker build -f examples/ticket-triage/Dockerfile -t sonde-ticket-triage .
mkdir -p triage-store
docker run --rm -e ANTHROPIC_API_KEY -v "$PWD/triage-store:/tickets" \
    --label sonde.app=chores sonde-ticket-triage --once
```

The tickets, with the agent's findings, are in `triage-store/tickets.json`,
and the screenshots and patches in `triage-store/attachments/`. Without
`--once`, the loop keeps watching for new tickets. `--fix-minutes` and
`--triage-minutes` (15 each by default) limit the time spent per ticket.

## Check it without a model

```bash
python3 examples/ticket-triage/check.py --sonde build/sonde \
    build/examples/ticket-triage/app/chores build/examples/ticket-triage/app/chores-tests
```

ctest runs the same as `TicketTriage.Example`.
