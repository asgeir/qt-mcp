# 0007: Limits, hardened parsing, fuzzing and release builds

| | |
|---|---|
| **Status** | Implemented |
| **Created** | 2026-11-29 (after the fact) |
| **Updated** | 2026-11-29 |
| **Implemented in** | "Harden the server for release use, fuzz it, and document release builds" (2026-11-29); a test in "Fix review findings: stale pids, TableView scrolling, diff limits, threads" (2026-11-29) |
| **Updates** | [0002](0002-core-server.md) |
| **Related** | [0015](0015-threaded-transport.md) |

## Summary

So that an application can offer an MCP interface in a release build, made
of its own narrow tools rather than the debugging ones, the server got:
- **resource limits** (`ServerLimits`) for everything a client controls;
- **an HTTP parser in a file of its own,** which is unit-tested and fuzzed;
- **a constant-time token check;**
- **libFuzzer targets** for the code that reads client input.

[release.md](../guide/release.md) says what to do and not to do.

## Motivation

The first version was a debugging aid for trusted local use. People asked
whether an application could ship an MCP interface. It can, if:
- a misbehaving client can't exhaust the application, with too many
  connections, huge or endless requests, or too many concurrent calls;
- the parsing is robust against arbitrary input;
- the documentation is clear that the debugging tools must not ship.

## Design

- **`ServerLimits`** (`Server::setLimits()`):

  | Field | Default |
  |-------|---------|
  | `maxSessions` | 32 |
  | `maxHttpConnections` | 32 |
  | `maxRequestBytes` | 4 MiB |
  | `requestTimeoutMs` | 30 s to receive a whole request |
  | `maxConcurrentToolCalls` | 16 per session |
  | `sessionIdleTimeoutMs` | 30 min |

  Over a limit, the client gets 503, 413 or 408, or a JSON-RPC or tool
  error, and the application carries on.
- **`Sonde::Http`** (`httpparser.cpp`): pure functions with no sockets.
  `parseRequest`, `decodeChunked` (CRLF after chunk data is required) and
  `bearerTokenMatches`, which takes the same time however many characters
  match. The buffer as a whole is capped, so a never-ending chunked body
  can't fill memory.
- **Connection housekeeping:** every 250 ms, idle keep-alive connections are
  closed, and requests that take too long to arrive get 408.
- **Fuzzing:** three libFuzzer targets, built with AddressSanitizer and
  UndefinedBehaviorSanitizer:
  - the HTTP parser;
  - JSON-RPC dispatch, through `ServerPrivate::get()`;
  - JSON and QVariant conversion, together with object-spec lookup.

  `tests/fuzz/run.py` builds and runs them in a Debian container, because
  Apple's clang has no libFuzzer.
- **Release guidance:** link `Sonde::Core` only, keep it off by default,
  prefer the local socket, and use narrow tools that check their own
  arguments. The server checks types, but not ranges or meaning.

## Alternatives considered

- **Limits hard-coded in the transports:** they couldn't be tuned per
  application, and they'd be invisible.
- **Fuzzing on macOS:** Apple's clang has no libFuzzer runtime, which is why
  the fuzzers run in a container.

## Implementation notes

- **The fuzzers found a crash at once,** which no one had written a test for:
  a message with `id`, `method` and `result` crashed the application. See
  [0002](0002-core-server.md).
- **A refused connection lost its 503** to a TCP reset. Closing a socket with
  unread input sends RST. Refused sockets now read and discard their input,
  and linger 200 ms before closing.
- **The 503 response was sent with two `Connection` headers.** It is now
  written raw.
- **A rejected socket leaked.** It is now `deleteLater()`ed when it
  disconnects.
- **"Fix review findings: stale pids, TableView scrolling, diff limits, threads" (2026-11-29):** a review reported that long tool calls lost their keep-alive
  connection, because the idle timer counted from the request. A test
  showed they don't: the queued `onReadyRead` after each response restarts
  the timer. The fix was reverted, and the test kept.

## References

- `src/core/httpparser.cpp`, `httptransport.cpp`, `localtransport.cpp`,
  `sonde/server.h` (`ServerLimits`)
- `tests/core/test_httpparser.cpp`, `test_limits.cpp`, `tests/fuzz/`
- [release.md](../guide/release.md), [developing.md, "Fuzzing"](../guide/developing.md#fuzzing)
