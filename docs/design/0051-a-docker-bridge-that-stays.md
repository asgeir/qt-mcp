# 0051: A docker bridge that stays

| | |
|---|---|
| **Status** | Implemented |
| **Implemented in** | "Keep sonde bridge --docker running as a relay" (2026-12-04) |
| **Created** | 2026-12-04 |
| **Updated** | 2026-12-04 |
| **Related** | [0038](0038-bridge-before-the-application.md) (the bridge answers before the application), [0030](0030-sonde-command-in-cpp.md) (`sonde bridge`), [0006](0006-containers.md) (containers) |

## Summary

`sonde bridge --docker` waits for a container, then replaces itself with
`docker exec -i <container> sonde-bridge --wait <socket>`. Until it does,
nothing answers the MCP client, which may give up; and when the container
stops, `docker exec` ends and the client's connection with it. This design
keeps `sonde bridge --docker` running as a relay. It runs the same bridge as
`sonde bridge` does for a local socket, with `docker exec` as the server it
talks to: it answers `initialize` while there is no container (design
0038), replays the client's handshake when one is there, holds requests
while it is away, and finds the container again after a restart.

## Motivation

**What happens today** (containers.md says so): the agent's session
starts before the container. `sonde bridge --docker` waits, silently, for a
container that matches. The client's connection times out, it marks the
server failed, and Claude Code needs Reconnect in `/mcp` by hand. Inside a
running container, `sonde-bridge --wait` already answers early for an
application that isn't there yet; the gap is the container itself.

**And later:** the container is rebuilt or restarted, as dev containers
are, after a change to its image. `docker exec` ends, the bridge is gone,
and the client's connection closes. Reconnecting is again a step by hand,
and an agent can't do it from inside its session.

**The bridge already does all this for a local socket:** with
`--reconnect` it answers `initialize` itself while the application is
away, replays the client's handshake when it comes back, holds requests
meanwhile, and tells the client its tool list changed. A container is
another way for the server to be away.

**Goals:**
- An MCP client connected through `sonde bridge --docker` never sees its
  connection fail because the container wasn't running yet, or restarted.
- One implementation of holding, replaying and answering early, not two.

**Non-goals:**
- Containers on another machine, or orchestrators (Kubernetes,
  Compose's own restart rules).
- Changing what the `sonde` calling commands do with `--docker` (design
  0047): each is one call.

## Design

### The relay

`sonde bridge --docker CONTAINER [SOCKET]` no longer replaces itself. It
runs the bridge, with `--reconnect`'s policy, and a different kind of
server: instead of connecting to a local socket, it starts

```
docker exec -i [--user USER] <container> sonde-bridge --reconnect --answer-after 3600 SOCKET
```

and copies lines to and from its stdin and stdout.

- **Before there is a container:** the bridge answers the client's
  `initialize` itself after 2 seconds, with no tools, and holds or answers
  what follows, as it does for an application that isn't there (design
  0038). It keeps looking for a container that matches, as today.
- **When there is one:** it starts `docker exec`, replays the client's
  handshake, and sends what it held. It counts as connected when the
  application answers the replayed `initialize` through the container, not
  when `docker exec` starts: inside, `sonde-bridge` may still be waiting
  for the application. Then the client gets `tools/list_changed`.
- **When `docker exec` ends** (the container stopped or restarted): the
  bridge answers what was outstanding with an error, as after an
  application restart, holds new requests for up to `--hold` seconds, and
  looks for a container that matches again. A new container from the same
  filter, with a new id, is the same server.
- **Inside the container,** `sonde-bridge --reconnect` keeps the
  connection across restarts of the application, so `docker exec` runs as
  long as the container does. `--answer-after 3600` keeps it from answering
  the client itself: the relay outside does that.
- **What `docker exec` writes on stderr** is passed on, as now.

### Options

`--timeout` keeps its meaning for the first wait (0, the default: no
limit). After that the relay waits for the container as long as the client
is connected. `--hold` is taken as for `sonde bridge`. Nothing is renamed or
removed.

### What it needs in the container

`sonde-bridge` 1.4 or newer (`--answer-after`, design 0038). An older one
in the container refuses the option; the relay then says so on stderr and
answers the client with an error that names the version needed.

### Guides

containers.md: the paragraph that says the container should be running
before the agent's session starts goes; it says what happens when the
container starts later or restarts. agent-loop.md's note on
`sonde bridge --docker` likewise. The changelog.

### Tests

In `tests/docker_test.py`, which already runs containers:
- The client first, then the container: the client gets an answer to
  `initialize` within 3 seconds, then the application's tools and a
  `tools/list_changed` when the container and the application are up.
- The container restarted under a connected client: one call fails with
  the "not connected" error or is held, and calls after the restart work,
  with no new `initialize` from the client.
- An old `sonde-bridge` in the container (simulated by a stub that refuses
  `--answer-after`): the error names the version.

And a unit test of the bridge with a child process as its server (a small
stub program), so the holding and replay are tested without Docker.

## Implementation notes

- **Connected, decision 3:** the relay sends `ping`, with an id of its own,
  through `docker exec` as soon as it starts. `sonde-bridge` inside holds it
  until the application is there; the answer, even an error, means the
  application is up. The relay then replays the client's handshake. A
  server answers `ping` before `initialize`, so the probe can't upset it.
- **One bridge:** `bridge.cpp` has an `Upstream`, a local socket or a child
  process, behind the holding, replay and answering early, which are as
  before. `Bridge::run()` takes either a socket name or a function that
  finds the command to run, called on every connection attempt, so a
  restarted container is looked up again.
- **Two fixes on the way:** a bridge that gives up for good now answers
  the requests outstanding with the reason, which is how the client hears
  that the container's `sonde-bridge` is too old. And an upstream no longer
  tells the bridge anything while it is destroyed: a `QProcess` destroyed
  while it ran said it had finished, to a bridge half gone, and crashed
  when a client left during an early answer. The smoke test checks both.
- **Messages:** the upstream names itself, `'myapp-mcp'` for a socket, as
  before, and `myapp-mcp in container 3f2a...` or `a container matching
  'label=...'` for the relay: "waiting for a container matching
  'label=app' (none is running)".
- **Tests:** instead of a unit test with a stub child, the smoke test runs
  `sonde bridge --docker` with a stand-in `docker` whose `exec` runs the
  real `sonde-bridge`: before the container, the container coming,
  restarting (its `sonde-bridge` killed), an old `sonde-bridge`, and a
  client that leaves early. POSIX only, for the stand-in. The Docker test
  restarts a real container under a connected client.

## Decisions as proposed

1. **Relay or hand over.** Settled; see below.
2. **One bridge for both.** Settled; see below.
3. **When the relay counts as connected.** Settled; see below.
4. **Application restarts inside the container.** Settled; see below.
5. **`--timeout`.** Settled; see below.

The options as proposed, with the recommendation first:

1. **Relay or hand over:** the relay, `sonde bridge --docker` keeps
   running. *Alternatives:* keep handing over, and document that the
   container must run first (today; the client fails when it doesn't); or a
   long-running `sonde-bridge` started inside the container by its entry
   point, reached with `docker attach` (changes every image, and `attach`
   has one stdin for everyone).
2. **One bridge for both:** the bridge's server is a local socket or a
   child process, with one implementation of holding, replay and answering
   early. *Alternative:* a separate relay in the `sonde` command (two
   copies of rules that must stay the same).
3. **When the relay counts as connected:** when the application answers
   the replayed `initialize`, not when `docker exec` starts.
   *Alternative:* when `docker exec` starts (simpler, but the client would
   be told the list changed while nothing behind it answers yet).
4. **Application restarts inside the container:** handled by
   `sonde-bridge --reconnect` inside, so `docker exec` keeps running.
   *Alternative:* inside, `sonde-bridge --wait` as today, and the relay
   starts a new `docker exec` for each application restart (slower, and
   one more process start for every rebuild of the application).
5. **`--timeout`:** for the first wait only; afterwards the relay waits as
   long as the client is connected. *Alternative:* every wait (a container
   rebuild that takes longer than the timeout would end the connection).

## Decisions

All five settled as recommended (2026-12-04).

1. **Relay or hand over:** the relay; `sonde bridge --docker` keeps running.
2. **One bridge for both:** the bridge's server is a local socket or a
   child process, with one implementation of holding, replay and answering
   early.
3. **When the relay counts as connected:** when the application answers
   the replayed `initialize`.
4. **Application restarts inside the container:** handled by
   `sonde-bridge --reconnect` inside.
5. **`--timeout`:** for the first wait only.

## Alternatives considered

- **Publish the HTTP port and connect over HTTP.** Works across restarts
  for clients that reconnect over HTTP, but it opens a port on the
  container's network, and most set-ups keep to the socket (containers.md).

## References

- containers.md, "Set up once", step 4, the paragraph this design removes.
- The decision to make this design after 1.5 (2026-12-04).
