# 0033: Approving clients, and a release-build example

| | |
|---|---|
| **Status** | Accepted (implemented on the branch `api-0.9`, not yet merged) |
| **Created** | 2026-12-01 |
| **Updated** | 2026-12-01 |
| **Implemented in** | "Let the application approve clients, and add the notebook example" (2026-12-01), on the branch `api-0.9` |
| **Related** | [0031](0031-public-api-for-1-0.md) (the API for 1.0), [0002](0002-core-server.md) (sessions), [0015](0015-threaded-transport.md) (threads), [0023](0023-qml-template-library.md) (asking the user to trust a template), [release.md](../guide/release.md) |

## Summary

A release build that offers an MCP interface should let its user decide
which clients may use it, see who is connected, and disconnect one.
[release.md](../guide/release.md) asks for that, but Sonde gives the
application no way to do it: a client is in as soon as it connects. This
document adds a hook that asks the application, before a client's first
request is answered, whether to let it in; a list of the connected clients;
and a way to end a session. It also adds an example application that does
everything release.md asks, built and tested in CI, so the guide has working
code behind it. The hook goes into 0.9, so that 1.0 has it.

## Motivation

[release.md](../guide/release.md), Step 2, says the person running the
application should decide to turn the interface on, should see that it is on,
and should see who connected. Today:

- **A client can't be refused.** `Server::sessionStarted` is emitted after
  `initialize` has been answered, and can't say no. The application can only
  close the whole server.
- **On the local socket, a client needn't even say who it is.** Nothing
  requires `initialize` before `tools/call`, so a client can call tools
  without sending its `clientInfo`.
- **The application can't list or end sessions.** It can count them
  (`sessionCount()`), and follow the two signals, but it can't show which
  client a session is, beyond `clientInfo`, or disconnect one.
- **Nothing shows how.** Every example is a debug build with the built-in
  tools. Someone shipping Sonde to end users has only the guide's snippets,
  which nothing builds.

**Goals:**
- The application asks its user (or applies its own rule) before a client's
  requests are answered, and can refuse it with a reason the client sees.
- It can show what can be known about the client: what it says it is, and,
  on the local socket, which process it is.
- It can list the connected clients and disconnect one.
- An example that a release build can be copied from.

**Non-goals:**
- **Authenticating clients.** `clientInfo` is whatever the client says. A
  process id is better evidence, but only on the local socket, and with
  `sonde-bridge` in between it is the bridge's. Sonde reports what it knows;
  the decision is the user's. HTTP's bearer token stays the way to keep out
  clients that don't have it.
- **Approving each tool call.** The application knows which actions need
  confirmation; an asynchronous tool can already wait for a dialog (the
  example shows one).
- **Remembering decisions** ("always allow this client"). Since a client
  can't be identified reliably, that is the application's call, with its own
  settings.

## Design

### The approval hook

```cpp
/// What the server knows about a client asking to start a session.
class SessionRequest
{
public:
    bool isValid() const;
    QString clientName() const;      // clientInfo.name, as the client says
    QString clientVersion() const;   // clientInfo.version, as the client says
    QJsonObject clientInfo() const;
    QString transport() const;       // "local" or "http"
    SessionPeer peer() const;        // what the operating system says, where it can
    bool isAnswered() const;
    void approve() const;
    void deny(const QString &reason = {}) const;
};

using SessionApproval = std::function<void(const SessionRequest &request)>;

void Server::setSessionApproval(SessionApproval approval);
```

- **When:** the server calls the handler, on its own thread, when a client
  sends its first `initialize`. Until the request is answered, the
  `initialize` reply waits, and the session answers only `ping`. Any other
  request gets a JSON-RPC error that says the client is waiting for the user's
  approval.
- **Answers:**
  - `approve()`: the `initialize` reply goes out, `sessionStarted` is
    emitted, and the session works as now.
  - `deny(reason)`: `initialize` gets an error with the reason ("The user
    refused this client", by default), and the session ends: the local
    connection is closed, and an HTTP session is deleted.
  - **No answer** within `ServerLimits::approvalTimeout` (2 minutes by
    default, a new field at the end of the struct): denied, with a reason
    that says so. So is a request whose client disconnects first.
- **A value type,** as `ToolCall` and `TrustRequest` are: copies share the
  request, the first answer wins, and the others do nothing. Its functions
  are for the server's thread, checked as 0031's R9 checks.
- **Without a handler,** every client is approved at once, as now. Setting
  it applies to sessions that start afterwards. A release build sets it before
  listening; setting it while sessions exist writes a `qWarning()`, since
  those sessions weren't asked.

### What can be known about a client

```cpp
struct SessionPeer
{
    qint64 pid = -1;            // the process at the other end of the local socket
    QString executable;         // its program
    qint64 parentPid = -1;      // its parent, for a client behind sonde-bridge
    QString parentExecutable;
    QHostAddress address;       // the remote address of an HTTP client
};
```

- **The local socket:** the peer's process id from the operating system
  (`SO_PEERCRED` on Linux, `LOCAL_PEERPID` on macOS,
  `GetNamedPipeClientProcessId()` on Windows), and its program and parent
  from the process table, as `sonde`'s process code reads them. With
  `sonde-bridge` in between, the peer is the bridge, and its parent the agent
  that started it, so a dialog can say "Claude Code, through sonde-bridge".
- **HTTP:** only the address. It is normally 127.0.0.1, since Sonde listens on
  localhost by default, so the token is what keeps other clients out.
- **Best effort:** a field Sonde couldn't learn is left empty, and the
  documentation says that none of it is proof of identity.

### Who is connected, and disconnecting one

```cpp
struct SessionInfo
{
    QString id;
    QString transport;
    QJsonObject clientInfo;
    SessionPeer peer;
    QDateTime started;
};

QList<SessionInfo> Server::sessions() const;   // the approved sessions
bool Server::endSession(const QString &id);    // ends it; sessionEnded follows
```

`sessions()` lists sessions that completed `initialize` and were approved.
`endSession()` ends one as if the client had disconnected: its calls are
cancelled, and its connection is closed or its HTTP session deleted.

### Requests before `initialize`

MCP requires `initialize` first. Sonde will answer requests other than
`initialize` and `ping` from a session that hasn't sent it with a JSON-RPC
error, on both transports, whether or not there is an approval handler. On
HTTP this already holds, since a session id comes from `initialize`; on the
local socket it is a change. `sonde` and `sonde-bridge` always send
`initialize` first; a script that writes JSON-RPC to the socket by hand would
have to as well.

### The example

`examples/notebook/`: a small Qt Widgets note-taking application with an
automation interface done the way release.md says:

- **Release-build CMake:** links `Sonde::Core` only, never `Sonde::Gui` or the
  built-in tools, and has no `listenFromEnvironment()`.
- **A few narrow tools** (`note_list`, `note_read`, `note_append`,
  `note_delete`) that go through the same model and undo stack as the UI.
  `note_delete` is asynchronous and waits for the user to confirm in a dialog.
- **Off by default:** a menu setting turns it on, and starts a local socket
  that only the user can open.
- **Visible while on:** a status-bar indicator, and a "Connected clients"
  window from `sessions()`, with a Disconnect button (`endSession()`).
- **Asks first:** the approval handler shows what `SessionRequest` knows, and
  lets the user allow or refuse.
- **Limits** as release.md's Step 5 suggests.
- **A test,** run in CI like the other examples, that drives it over the
  socket: a refused client gets the reason and is disconnected, an approved
  one can list notes, and a declined confirmation deletes nothing.

release.md's Step 2 then points to the example, and its snippets use the new
calls.

## Alternatives considered

**A signal, as `QmlTemplateTrust::trustRequested` is.** It would match that
API. But a signal can have no receiver or several, and the decision needs
exactly one: with none, the server would have to guess, and with two, the
first answer would silently win. A setter makes "who decides" a single,
visible thing. (Whether `QmlTemplateTrust` should change to match is
question 1 below.)

**Asking when the connection opens, before `initialize`.** There is no
`clientInfo` yet, so the user could only be shown a process id.

**Approving in Sonde by client name, with an allow-list.** Names are
whatever the client says, so an allow-list would look like security without
being any.

**Leaving it to the application, with `sessionStarted` and `close()`.** The
client would already have been answered, and could have made calls before the
application reacted; and the only way to refuse would end every session.

## Implementation notes

Built on `api-0.9`, after 0031, in the order of the design: `initialize`
first, the peer, the approval with the list of sessions, `QmlTemplateTrust`,
then the example.

- **The admission state** is one field on the session: new, waiting or
  admitted. "Started" used to mean "has a protocol version"; the checks that
  meant it (sending log notifications and list changes, emitting
  `sessionEnded`) now ask for "admitted", so a refused client never shows up
  as a session that ended.
- **`SessionRequest::onCancelled()`** was added: a dialog asking about a
  client that went away, or whose time ran out, has to close. `ToolCall` has
  the same.
- **`SessionPeer` looks the process up once,** when the connection opens,
  with `peer_p.h` in Core: `SO_PEERCRED`, `LOCAL_PEERPID` or
  `GetNamedPipeClientProcessId()`, then `/proc`, `proc_pidpath()` and
  `proc_pidinfo()`, or `QueryFullProcessImageName()` and a process snapshot.
  `sonde`'s own process code stays where it is: it needs other things (start
  times, zombies, signals).
- **A refused local client is disconnected** after its error is written
  (`LocalTransport::closeSession()`); a refused HTTP client's session is
  deleted, so its next request gets 404.
- **The example's logic is a library,** `notebook-core`, with an `Asker`
  interface for what asks the user, so its tests drive the real automation
  interface over the socket with a scripted "user", and the window stays thin.
- **`QmlTemplateTrust` keeps its members inline** (one `std::function`): a
  d-pointer for one field didn't pay for itself.
- **From the review of `api-0.9`:**
  - An HTTP client that hangs up while it waits for approval has given up, so its
    session ends, as a local one does when its socket closes. Before, the user
    could approve it later and see a client that wasn't there.
  - `approvalTimeout` of 0 waits forever, as `guiResponseTimeout`'s 0 does.
  - Setting the approval while clients are connected is a `qCritical()`. It stays
    a setter, not a constructor argument as 0031's principles would have it,
    because an application may change its rule while it runs.
  - The notebook's delete confirmation closes when the call is cancelled, so
    `Asker::askToDelete()` is given the `ToolCall`.

## Decisions

Settled with the user on 2026-12-01, as recommended:

1. **`QmlTemplateTrust` moves to the same pattern:** the application sets a
   handler on it (`setTrustApproval()`), and the `trustRequested` signal goes,
   in 0.9.
2. **`SessionPeer` includes the parent process,** so a client behind
   `sonde-bridge` shows the agent that started the bridge.
3. **`initialize` is required first** on the local socket, with or without an
   approval handler.

## References

- Sessions: `src/core/server.cpp` (`createSession()`, `endSession()`),
  `src/core/dispatch.cpp` (`initialize`), the transports.
- The process table: `tools/cli/processinfo.cpp`, which would move to
  Core's private code for the peer's program and parent.
- [release.md](../guide/release.md), Step 2.
