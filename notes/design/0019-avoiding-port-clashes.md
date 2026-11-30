# 0019: Avoiding port clashes between checkouts

| | |
|---|---|
| **Status** | Implemented |
| **Created** | 2026-11-30 |
| **Updated** | 2026-11-30 |
| **Implemented in** | "Avoid port clashes between checkouts, and fix two key mismatches" (2026-11-30) |
| **Updates** | [0018](0018-endpoints-per-checkout.md) |
| **Related** | [0010](0010-agent-loop.md) |

## Summary

In 0018, `{instance}` in `QTMCP_HTTP` picks a port from a range by the
instance key, and when two checkouts get the same port, `qtmcp-run` reports
it and one checkout has to be configured differently. This design avoids
the clash instead:
- the hashed port is the application's first choice, and if it is taken,
  the application takes the next free port in the range;
- `qtmcp-run` asks the running copy which port it got, and writes that to
  `.qtmcp-run/endpoint.json`, which `mcpcall.py` reads.

It also moves the default range to 28600-29599, away from common development
ports, and adds `.qtmcp-run.local.json` for settings that belong to one
machine rather than the project.

## Motivation

Feedback on 0018 from an agent that used it on several worktrees:
- **A clash is permanent for that pair of checkouts.** The key depends only
  on the executable's path, so the same two checkouts clash every time. The
  fix 0018 gave, "one checkout's local configuration", means editing the
  committed `.qtmcp-run.json` in exactly that case, and then the one
  configuration no longer fits every checkout.
- **A per-checkout override wouldn't be enough on its own.** A copy started
  from the IDE computes the hashed port itself. With an override in one
  checkout, that checkout's IDE copy and `qtmcp-run` copy would disagree
  about the port.
- **The default range, 8765-9764, overlaps ports developers use:** 8888
  (Jupyter), 9000 and 9090 among them.

Only HTTP is affected. The bridge uses the local socket, and socket names
can't realistically collide (33 bits of key).

Goals:
- Two checkouts whose keys give the same port both work, with no change to
  any configuration.
- Every client still reaches the copy it means: `mcpcall.py` through
  `endpoint.json`, the bridge through the socket.
- The default range is unlikely to meet another service.

Non-goals:
- Ports without `{instance}`. A fixed port that is taken still fails, as it
  always has: the configuration asked for that port.
- Finding the port of a copy that has no local socket and isn't the one
  `qtmcp-run` started. Its port is still the hashed one, or one of the next.

## Design

### Taking the next free port

With `{instance}` in `QTMCP_HTTP`, `listenFromEnvironment()` tries the
hashed port first, then the following ports in the range, wrapping around
at its end, and listens on the first one that is free. It tests each port
with a throwaway `QTcpServer` before calling `listenHttp()`: a failed
`listenHttp()` prints "QtMcp: cannot listen", which `qtmcp-run` rightly
treats as an error, so taken ports must be skipped quietly. If every port in
the range is taken, it prints one warning and listens on none.

A fixed port keeps its old behaviour: one attempt, and a warning if it fails.

### Which port it got

`app_info`'s `endpoints` already gives the URL the server listens on (0018).
`qtmcp-run`:
- **after starting the application,** waits for the local socket, then asks
  the copy for `app_info` over it, and writes the HTTP URL it reports to
  `endpoint.json`. The `ready:` line shows that URL. Without a local socket,
  it looks for its own copy on the hashed port and the ones after it,
  recognized by its executable and process id in `app_info`: another
  checkout's copy may be on one of those ports.
- **for `qtmcp-run endpoint`,** asks a running copy the same way, so the
  file is right for a copy started from the IDE too. With nothing running,
  it gives the hashed port, marked as the first choice.
- **`endpoint.json` only records a URL a running copy confirmed.** A first
  choice nobody confirmed may be another checkout's port, and `mcpcall.py`
  would then talk to the wrong copy.
- **before starting,** no longer counts a taken port as a reason to refuse
  when the port comes from `{instance}`: the new copy will take the next one.
  A taken socket name still stops it, since that is the same checkout's
  copy, or names a fixed port that is taken.

### `mcpcall.py` checks the build

`endpoint.json` can still go stale: a copy started from the IDE after
`qtmcp-run` wrote it may have taken another port, and another checkout's
copy the recorded one. So when `mcpcall.py` starts a session with a URL
from `endpoint.json`, it calls `app_info` and compares the `executable`
with the one `endpoint.json` records. If they differ, it stops and says
which build it reached, and that `qtmcp-run endpoint` finds the right one.
That is one extra call per session, not per command. A URL given with
`--url` or `QTMCP_URL` isn't checked: it means what it says.

### The default range

28600 to 29599. Below 30000, so it stays clear of Linux's ephemeral ports
(32768 and up) and Kubernetes' NodePort range (30000 to 32767). In IANA's
registry it is one of the quietest blocks of 1000 below 30000: two ports are
assigned, 29000 and 29167. None of the well-known development ports checked
(MongoDB, CockroachDB, RethinkDB, RabbitMQ, Minecraft and others) are in it.

### Settings for one machine: `.qtmcp-run.local.json`

Next to `.qtmcp-run.json`, and ignored by git. Its keys replace those of
`.qtmcp-run.json`, except `env`, whose variables are added to the shared
ones. For things that differ per machine or per person: another port
range, `QT_QPA_PLATFORM`, a different build directory. It only affects
`qtmcp-run` and what it starts; a copy started from the IDE doesn't read
it, which the guide says.

## Alternatives considered

- **Only a local override file:** the IDE's copy wouldn't see it, so one
  checkout would have two ports (see Motivation).
- **Hashing the key again on a clash** (a second choice from a second hash):
  just as quiet, but two checkouts could still clash on the second choice,
  and "the next port" is easier to explain and to predict.
- **Port 0, any free port, always:** clashes never happen, but nothing
  could find the port without asking the application, and a copy started
  from the IDE would get a new port each run.
- **Asking the OS which process holds the port** (`lsof`, `netstat`): not
  available everywhere, and it says less than `app_info`.

## Implementation notes

- **Both of 0018's key mismatches,** found by the same feedback, are fixed
  in the same commit and recorded in 0018's implementation notes:
  `qtmcp-run` now reads the on-disk spelling of the executable's path on
  macOS, and runs the binary inside an `.app` bundle.

## References

- `src/core/instance.cpp`, `src/core/server.cpp` (`listenFromEnvironment()`)
- `tools/qtmcp-run`, `tools/mcpcall.py`
- [agent-loop.md](../guide/agent-loop.md#several-checkouts)
- `tests/core/test_server.cpp`, `tests/smoke_test.py` (`run_instances`)
