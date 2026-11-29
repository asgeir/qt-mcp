# 0002: The core server

| | |
|---|---|
| **Status** | Implemented |
| **Created** | 2026-11-29 (after the fact) |
| **Updated** | 2026-11-29 |
| **Implemented in** | "Add QtMcp: an embeddable MCP server for Qt 6.8+ applications" (2026-11-29), with fixes in "Convert gadgets to and from JSON, and refuse unknown tool arguments" (2026-11-29), "Fix code review findings: UB on client input, lifetimes, complexity" (2026-11-29), "Harden the server for release use, fuzz it, and document release builds" (2026-11-29) |
| **Updated by** | [0007](0007-limits-hardening-fuzzing.md) (limits, parser split), [0010](0010-agent-loop.md) (`qtmcp-bridge --reconnect`), [0015](0015-threaded-transport.md) (thread-safe ToolCall, catalog) |
| **Related** | [0003](0003-object-tree.md), [0005](0005-events.md) |

## Summary

`QtMcp::Server` is an MCP server that lives inside a Qt application.
- It speaks JSON-RPC 2.0 over two transports: MCP's Streamable HTTP, on a
  hand-written HTTP/1.1 server, and newline-delimited JSON on a local
  socket. A small `qtmcp-bridge` program connects the local socket to stdio.
- Tools, resources and event sources are registered at run time.
- Everything runs on the thread that owns the server.

## Motivation

The goal was a drop-in debugging aid for Qt 6.8 applications. An AI agent,
or any MCP client, should be able to look at and drive a running
application.

The core may depend only on QtCore and QtNetwork, using `QJsonDocument`,
`QTcpServer` and `QLocalSocket`, so it can be added to any application,
GUI or not.

Non-goals:
- being a general web server, or a hardened service facing the internet;
- prompts and completions (other parts of MCP).

## Design

- **Library split:**
  - `QtMcp::Core`: the server, transports, registries, events and the
    object tree. Needs only QtCore and QtNetwork.
  - `QtMcp::Gui`, `QtMcp::Widgets`, `QtMcp::Quick`: the tools that need a
    GUI ([0004](0004-gui-integrations-and-input.md)).
  - Static by default, so there is nothing extra to ship.
- **Transports:**
  - **HTTP:** a hand-written HTTP/1.1 server with keep-alive and pipelining.
    POST carries JSON-RPC, with a JSON response; GET opens a server-sent
    events stream for notifications; DELETE ends a session. Sessions come
    from the `Mcp-Session-Id` header. Requests from browser pages on other
    origins are refused, which guards against DNS rebinding. A bearer token
    is optional. It listens on localhost by default.
  - **Local socket:** one message per line, one session per connection,
    restricted to the current user (`UserAccessOption`). A stale socket file
    is replaced, but a live server is never taken over.
  - **`qtmcp-bridge`:** stdin and stdout to the local socket, for clients
    that only start stdio servers. `--wait` retries until the application
    is up.
- **Dispatch** (`ServerPrivate::handleMessage`):
  - A request (an `id` and no `result` or `error`) always gets exactly one
    response, even when it is invalid. A cancelled request gets none, as
    MCP asks.
  - Protocol versions 2025-11-25, 2025-06-18, 2025-03-26 and 2024-11-05 are
    negotiated, and the server is lenient: requests before `initialize`
    work.
  - `tools/list_changed` and `resources/list_changed` are coalesced.
- **Tools:**
  - A `ToolDefinition` has a JSON Schema for its arguments. The server
    checks types, enums and required arguments, and refuses unknown ones,
    before the handler runs.
  - Synchronous tools return a `ToolResult`. Asynchronous tools get a
    `ToolCall` handle, with `finish()`, progress reporting, cancellation,
    and a `context()` QObject that lives exactly as long as the call.
  - A call whose every handle is dropped answers with an error, so a client
    never hangs.
- **Lifetime:** sessions are `shared_ptr`s, and calls only hold `weak_ptr`s
  to them, so a call can outlive its session without dangling. A call
  outliving its server is safe too.
- **One thread:** all of it runs on the server's thread. No locks are
  needed, and tool handlers may touch GUI objects.
  [0015](0015-threaded-transport.md) relaxes this in a controlled way.

## Alternatives considered

- **QtHttpServer:** an extra Qt module, against the "QtCore and QtNetwork
  only" requirement. MCP needs only a small part of HTTP.
- **A separate process**, attaching with a debugger or injecting a library:
  far more fragile, and it couldn't see Qt's object model as easily as
  in-process code.
- **WebSockets:** not an MCP transport.

## Implementation notes

- **"Convert gadgets to and from JSON, and refuse unknown tool arguments" (2026-11-29)** (contributed outside these sessions): gadgets, such as
  `QGeoCoordinate`, convert to and from JSON objects of their properties;
  unknown tool arguments are refused, so a misspelt argument isn't silently
  ignored.
- **"Fix code review findings: UB on client input, lifetimes, complexity" (2026-11-29)**, from the first code review:
  - JSON numbers out of an integer type's range were cast to it, which is
    undefined behaviour. Every such conversion is now range-checked.
  - A chunk size near `LLONG_MAX` overflowed the size check and crashed the
    application with `bad_alloc` from a single request.
  - `~Server` emitted `sessionEnded` while being destroyed, because its
    `QSignalBlocker` was created too late.
  - A failed re-listen destroyed the working listener: the replacement is
    now built first.
  - Timestamps moved to 64 bits.
- **"Add project documentation under notes/ and fix qtmcp-bridge --wait" (2026-11-29):** `qtmcp-bridge --wait myapp` treated `myapp` as the value of
  `--wait`. The bridge also returned status 0 on a connection failure.
- **"Harden the server for release use, fuzz it, and document release builds" (2026-11-29):** a fuzzer found that a message with an `id`, a `method` *and*
  a `result` crashed the application. The transports treated it as a
  response and passed no reply function, but dispatch treated it as a
  request. Both now classify messages with the same function,
  `JsonRpc::expectsResponse`.
- **Earlier:** a message with an `id` but no `method` got no reply at all,
  because the "is it a request" helper also required a `method`.

## References

- `src/core/server.cpp`, `server_p.h`, `httptransport.cpp`,
  `localtransport.cpp`, `tools/bridge/main.cpp`
- [architecture.md](../guide/architecture.md), [using.md](../guide/using.md)
- `tests/core/test_server.cpp`, `test_http.cpp`, `test_local.cpp`,
  `test_toolcall.cpp`
