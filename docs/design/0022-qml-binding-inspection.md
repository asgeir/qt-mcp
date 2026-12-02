# 0022: Inspecting QML bindings

| | |
|---|---|
| **Status** | Implemented (steps 1 and 2a; 2b and 3 deferred) |
| **Created** | 2026-11-30 |
| **Updated** | 2026-11-30 |
| **Implemented in** | "Add signal traces and QML binding inspection" (2026-11-30) |
| **Updates** | [0004](0004-gui-integrations-and-input.md) (`GuiIntegration::appInfo()`), [0005](0005-events.md) (`LogEventSource::captureCategory()`) |
| **Related** | [0013](0013-models-state-and-layout.md) (`qml_eval`), [0005](0005-events.md) (the log source), [0011](0011-qml-windows.md), [0021](0021-signal-traces.md) (the QML profiler as part of a trace) |

## Summary

Sonde can read a QML property's value (`object_inspect`, `qml_eval`), but it
can't say *why* the property has that value. Is it bound, and to what? Was
the binding broken by an assignment? The answers live inside QtQml, behind
either its private API or its debug services. This document proposes doing
it in steps: first what public API and Qt's own logging can give, then a
property's binding and where it is declared. That second step can go
through the QML debug services, the way Qt Creator's QML inspector does,
or through an optional, version-guarded use of the private API. A proof of
concept (in step 2a) showed that the debug services say whether a property
is bound, at no measurable cost and through a protocol unchanged from Qt
6.8 to 6.12, but not where the binding is declared. Dependencies come
later, if at all.

Accepted on 2026-11-30: steps 1 and 2a, as settled under "Decisions", and
implemented the same day; see "Implementation notes" for the differences.
Step 2b and step 3 are deferred.

## Motivation

Some of the most common QML bugs are about bindings, and they are hard to
see from outside:
- **The broken binding.** `enabled: form.valid` works until some JavaScript
  does `button.enabled = false`. The assignment replaces the binding, and
  from then on the button ignores `form.valid`. The property's value looks
  plausible; only the missing binding is wrong.
- **The wrong binding.** The property is bound, but to a different object
  than the author thinks (a shadowed id, a `parent` that isn't the expected
  item, a delegate's context).
- **Binding loops.** Qt already logs these, and they reach the agent as
  log events.

Today an agent sees the file and id of a QML object (`object_inspect`), can
read the file, and can evaluate expressions (`qml_eval`). That shows what
the binding *was written as*, not whether it is still in place, or which
object it is really reading. GammaRay answers these questions with a
binding inspector built on QtQml's private headers.

Goals:
- for a property of an object declared in QML: whether it has a binding
  now, and where the binding is declared (file, line, column);
- a way to find out when, and where, a binding was broken by an
  assignment;
- no new risk for applications that don't use it: whatever needs private
  API or QML debugging is optional, and a Qt version it wasn't tested with
  turns it off rather than breaking the build.

Non-goals:
- editing bindings, or creating new ones (`qml_eval` can assign; creating
  bindings is out of scope);
- a full binding dependency graph in the first step;
- non-QML `QProperty` bindings made in C++, except where they come for free
  through `QBindable` (see step 1).

## Design

Three steps, each useful on its own. Step 1 needs no private API.

### Step 1: what public API and logging can give

- **Broken bindings, through Qt's own log.** QtQml has a logging category,
  `qt.qml.binding.removal`, that reports when an assignment removes a
  binding, with the property and where the binding was declared. It is off
  by default. A tool, or an option of the log source, would turn it on (and
  off again) with `QLoggingCategory::setFilterRules`, adding to the
  application's rules rather than replacing them. The messages then reach
  the agent as log events, which it can wait for and read like any other.
  This catches the most common binding bug without any private API.
- **`QBindable`, where the property has one.** `QMetaProperty::bindable()`
  gives a `QUntypedBindable` for properties declared with `BINDABLE`, and
  `hasBinding()` says whether one is set. Many Qt Quick properties are
  bindable in Qt 6. `object_inspect` could mark those properties "(bound)".
  This works for C++ bindings too. It doesn't give a location, and it says
  nothing about properties that aren't bindable, including every property
  declared in a QML file. Those properties aren't declared by moc: the QML
  engine adds them to the object at runtime with a meta-object of its own
  (`QQmlVMEMetaObject`), and keeps their values and bindings in its own
  structures, so they have no `QBindable`.
- **Pointing at the source.** `object_inspect` already gives the file and
  id. When a property is bound, the agent can look for `<property>:` in that
  file. That works for the simple cases, and stays the fallback when step 2
  is turned off.

### Step 2: the binding and its location

- **What it reports:** for each property of an object declared in QML,
  whether it has a binding, and the binding's file, line and column. This
  goes into `object_inspect` as a "(bound at file:line)" mark, plus a
  `qml_binding` tool that gives the details for one property: the location,
  the source line read from the file when it is available, and whether the
  binding is a plain value, a JavaScript expression or a property alias.
- **Two ways to get it,** described below. The debug services come first:
  they need no private headers, but only work when the application has QML
  debugging enabled. The private API works in any build, at the price of
  following QtQml's internals.

#### Step 2a: through the QML debug services

Qt's QML debugging infrastructure (`QQmlDebuggingEnabler`, in QtQml's
public API) runs *debug services* inside the application, which a client
talks to over a connector. Qt Creator's QML inspector and debugger are such
clients. The engine debug service (the one called `QmlDebugger`) answers
requests for an object's properties, with a `binding` field for each, and
the object's own file, line and column. It also has requests to set and
reset bindings. The proof of concept below shows what that field really
holds: whether the property is bound, but not the expression or where it is
declared.

- **Sonde would be the client, in the same process.** It opens a local
  socket and asks the debug connector to connect to it
  (`QQmlDebuggingEnabler::connectToLocalDebugger`), or it starts the
  connector with only the services it needs (`setServices`,
  `startDebugConnector`). It then speaks the debug protocol itself: the
  client classes in `QtQmlDebug` are private, and Sonde would only need a
  few requests.
- **Why it can be more stable than the private API:** Qt Creator talks to
  applications built with many Qt versions, so the protocol has to stay
  compatible in a way that private classes don't. The packet format and
  messages aren't documented, though, so this has to be checked against
  6.8 and the newest Qt like the private API would be.
- **What it asks of the application:**
  - Qt built with the `qml_debug` feature (the default), and the debug
    plugins deployed: `qmldbg_server`, `qmldbg_local` and
    `qmldbg_debugger`. The application doesn't need `QT_QML_DEBUG`:
    Sonde can call `QQmlDebuggingEnabler::enableDebugging()` itself, as the
    proof of concept does.
  - The services have to be running before the QML engine is created, so
    Sonde's server has to be set up first, or the application has to be
    started with `-qmljsdebugger=...`.
  - Qt prints a warning that QML debugging is enabled, and the services
    accept anyone who can reach the connector. Sonde only uses a local
    connector it opened itself; the access is no wider than what
    `qml_eval` already gives.
- **What it costs:** nothing measurable with the engine service alone. The
  JavaScript debugger service switches off the JIT, and the disk cache of
  compiled QML, so Sonde would start only the engine service. See the
  measurements below.
- **The same infrastructure offers more:**
  - the JavaScript debugger service gives breakpoints and stacks, which
    could answer *where* a binding was broken (open question 3);
  - the QML profiler service records binding evaluations and signal
    handler runs with their locations, a QML-side counterpart to
    [0021](0021-signal-traces.md)'s signal traces.

#### Proof of concept (2026-11-30)

A small program, outside the repository, that is its own in-process
client: it opens a local socket with `QQmlDebugConnection`, calls
`enableDebugging()`, `setServices({"QmlDebugger"})` and
`connectToLocalDebugger()`, loads a QML file, and queries the engine service
with `QQmlEngineDebugClient`. Those two client classes are private (in
`QtQmlDebug`), which was quicker for the experiment; Sonde would speak the
protocol itself. Run with Qt 6.12 on macOS (arm64) and with Debian's Qt
6.8.2 on Linux (arm64, in the Docker image), with the same results.

The QML file had bound and literal properties of three kinds: declared in
QML (`property int doubled: count * 2`), C++ properties that aren't
bindable (`QQuickItem::enabled`, `opacity`), and a C++ property that is
(`QQuickItem::width`). A function then broke some of the bindings by
assigning to them.

| Question | Result |
|----------|--------|
| Does the service report bindings? | Yes, for properties declared in QML and for C++ properties that aren't bindable: `binding` is non-empty while the property is bound, and empty after an assignment broke it. That is the broken-binding bug, found. |
| What does `binding` hold? | Always the text `function() { [native code] }`. Qt 6 compiles bindings and doesn't keep their source, so `QQmlBinding::expression()` returns that fixed text (in 6.8 and 6.12). No expression and no binding location. |
| Bindable C++ properties? | Not seen by the service: `box.width: root.width / 2` reports no binding. `QUntypedBindable::hasBinding()` (step 1) sees it, and sees it go when it is broken. Together the two cover every property in the test. |
| Locations | The file, line and column of each *object*, which `object_inspect` today doesn't have (only the file). Not of each binding. |
| Engine created before the connector? | The service doesn't know it: `LIST_ENGINES` answers with no engines. The connector has to be started before the first `QQmlEngine`. Sonde's guide and examples already create the server before the engine, so `installQuickIntegration()` could start it. |
| Time to connect | About 10 ms in process (850 ms on the very first run, while macOS loaded the plugins). Answers to queries come back within a millisecond for this small tree. |
| Cost, engine service | None. A JavaScript loop: 107 ms with the JIT on Linux, with and without the service connected. |
| Cost, JavaScript debugger | With the V4 debugger attached the same loop took 336 ms, the speed of the forced interpreter. The engine also skips the disk cache of compiled QML while a debugger is attached (`qv4engine.cpp`). On macOS arm64 Qt has no JIT, so there was nothing to lose there. |
| Protocol, 6.8 against 6.12 | The engine service's messages and encoding are the same; only internal code changed. The connection handshake is the same (protocol version 1). |
| Size of a client of our own | The handshake (`QDeclarativeDebugServer`, the list of services, the `QDataStream` version), the length-prefixed packets, and three requests (`LIST_ENGINES`, `LIST_OBJECTS`, `FETCH_OBJECT`) and their answers. Qt's own client for all of it is under 1000 lines, most of which Sonde wouldn't need. |

What this means for step 2a:
- It answers "is this property bound right now?", together with step 1's
  `QBindable` check, through a protocol that has been stable from 6.8 to
  6.12, at no measurable cost. That is the main goal.
- It doesn't give a binding's expression or location. The object's location
  narrows the search in the file to the object's own lines, and that is as
  far as 2a goes. Where the binding is declared still needs step 2b, or the
  profiler service, whose binding events carry a location (untested).
- **Mapping objects.** The service names objects by its own debug ids, and
  Sonde by pointer. The service's object tree follows `QObject::children()`
  in order, from each engine's root contexts, so Sonde can find an object by
  its path of child indexes from the root object. That works in process, but
  isn't what the protocol was designed for, and needs a test of its own.

#### Step 2b: through private API (deferred)

- **Where it comes from:** `QQmlPropertyPrivate::binding()` gives the
  binding of a property, as a `QQmlAbstractBinding`, and `QQmlBinding` has
  the location of its expression. Qt 6's bindings on `QProperty`-backed
  properties are a different class, `QQmlPropertyBinding`. Both have to be
  handled.
- **Kept apart:**
  - it is a separate target, `Sonde::QuickBindings`, linking
    `Qt6::QmlPrivate`, with a build option, `SONDE_BUILD_QML_BINDINGS`,
    defaulting to on only for Qt versions it has been tested with;
  - every use of private API is in one source file, behind a small internal
    interface, so the rest of Sonde never includes a private header;
  - `object_inspect` and `qml_binding` work without it, by falling back to
    step 2a when QML debugging is enabled, and to step 1 otherwise.
- **Testing:** the build and tests run against Qt 6.8 (the oldest version
  Sonde supports) and the newest Qt release, in CI and in the Docker
  image. When a new Qt release breaks the private API, the option defaults
  to off for that version until it is fixed, so applications that update Qt
  don't break.

### Step 3 (later): dependencies

Which properties a binding read the last time it was evaluated, so the
agent can follow a chain ("`enabled` depends on `form.valid`, which depends
on `nameField.text` and `emailField.acceptableInput`"). Qt records them
during evaluation (`QQmlJavaScriptExpression`'s guards, and
`QPropertyBindingPrivate`'s dependencies for `QProperty` bindings). This is
the deepest and least stable part of the private API, so it waits until
step 2 has been used for a while and shows it is worth the cost.

## Alternatives considered

- **Private API without an option, in `Sonde::Quick`:** simpler, but every
  application that uses the Quick integration would depend on QtQml's
  private headers. A Qt update could then break their builds, which is the
  integration problem the strict-warnings work was meant to prevent.
- **Parsing the QML files** (with `QmlDom`, or `qmllint`'s tools) to find
  bindings: this gives what the file says, which the agent can already
  read. It can't tell whether the binding is still in place, and that is
  the main question.
- **Only the public API and the log (step 1 alone):** this catches broken
  bindings when the agent turned the logging on *before* the assignment
  happened. It can't answer "is this property bound right now?" about
  something that happened earlier. Step 1 is worth doing first because it
  is cheap; it doesn't replace step 2.
- **Wrapping `qml_eval`:** evaluating a property's binding expression again
  would show what it *would* be, not whether it is bound.

## Decisions

Settled on 2026-11-30, after the proof of concept.

1. **Step 2a, not 2b.** Step 2a, with step 1, answers "is it bound now?"
   through a protocol that was unchanged from 6.8 to 6.12, at no measurable
   cost. Step 2b is deferred, not dropped: whether a binding's location is
   worth the private API is decided after watching agents use 2a with the
   object's location, the file and the log messages (decision 3). Its open
   questions (the exact private classes, and whether it gets a target of its
   own) wait until then.
2. **QML debugging is on by default in `Sonde::Quick`.**
   - `installQuickIntegration()` turns it on, without Qt's "QML debugging is
     enabled" warning (`enableDebugging(false)`), and starts only the engine
     service, connected to a local socket Sonde opened itself. The
     application doesn't change; it already creates the server before its
     QML engine (see the guide).
   - If the application was started with `-qmljsdebugger` (Qt Creator's QML
     debugger), Sonde steps aside, since a process has one debug connector.
     Binding inspection is then unavailable, and `app_info` says why.
   - An environment variable turns it off (its name is chosen when it is
     built, following the other `SONDE_` variables).
   - A Qt built without the `qml_debug` feature, or without the debug
     plugins, gets step 1 only, and `app_info` says so.
   - It all lives in `Sonde::Quick`. **Sonde stays usable in QtCore-only
     applications:** `Sonde::Core` gains no dependency on QtQml or QtQuick.
     The client speaks the protocol over `QLocalSocket` from QtNetwork,
     which Core already uses, and is built only into the Quick integration.
3. **`qt.qml.binding.removal` is on whenever Sonde is active, and its
   messages stay with Sonde.**
   - The mechanism is general and in `Sonde::Core`: the log source gets a
     way to turn on a logging category *for Sonde only*. It adds the filter
     rule, records the category's messages as events, and passes them on to
     the application's previous message handler only if the application's
     own rules had already enabled that category. The console output stays
     as it was. Core knows nothing about QML: it is just a category name.
   - `Sonde::Quick` uses it for `qt.qml.binding.removal`. A QtCore-only
     application doesn't install the Quick integration, so nothing changes
     for it.
   - Adding the rule must keep the application's own rules (from
     `QT_LOGGING_RULES`, `qtlogging.ini` and `setFilterRules`), not replace
     them. Qt can't read the current rules back, so it isn't a rule: a
     category filter (`QLoggingCategory::installFilter`) enables the
     category, and passes every other category on to the previous filter.
     Before enabling it, the filter asks the previous filter, which says
     whether the application's own rules had enabled it; that decides
     whether its messages reach the application's handler.

## Implementation notes

"Add signal traces and QML binding inspection" (2026-11-30):

- **No "(bound at file:line)" in `object_inspect` for QML properties.**
  `object_inspect` is a synchronous tool, and the debug service answers on
  the main thread, later. So `object_inspect` marks only `BINDABLE`
  properties `(bound)` (step 1), and points to `qml_binding`, an
  asynchronous tool, for the rest. `qml_binding` lists the bound properties
  (from the service and `QBindable` together), gives the object's file, line
  and column, and with `property` answers for one. It doesn't say whether a
  binding is a plain value, an expression or an alias: the service doesn't
  tell them apart.
- **Mapping objects** (the open question): the proof of concept fetched the
  whole tree recursively from the root, so it didn't show that
  `LIST_OBJECTS` lists only the *roots of component instances*, not every
  object QML created. The lookup that works: find the nearest ancestor that
  is a component root (the context object of its own context) and that the
  listing names unambiguously by `objectName`, QML id and file; where
  instances look the same (delegates), compare their simple property
  values, or go one root up. Then walk down with non-recursive
  `FETCH_OBJECT`s, by position among each object's children as the service
  counts them (`QObject::children()` without `QQmlContext`s), checking each
  step's `objectName`. A recursive fetch is avoided because it makes the
  service create deferred objects. Ids found are cached per object.
- **Before Qt 6.12, delegates are out of reach.** Qt 6.8 to 6.11's
  `LIST_OBJECTS` lists only components created in an engine's root
  context; "QtQml: Collect objects from all contexts for debugger" (Qt
  6.12.0) changed that. A `Repeater`'s delegates are created in child
  contexts and have no QObject parent, so with older Qt they can't be found;
  `qml_binding` then covers `BINDABLE` properties only and says why. Found by
  running the tests against Qt 6.8 in the Docker image; on 6.12 they all
  passed.
- **Queries made during the handshake wait for it**, so a `qml_binding` call
  right after startup doesn't fail.
- **Qt prints `QML Debugger: Connecting to socket ...`** once at startup, with
  `qDebug()`, from the connector's thread. Without a message handler
  installed before Sonde starts the connector, it can't be kept out of the
  console.
- **`app_info`** reports `qmlBindingInspection` through a new hook,
  `GuiIntegration::appInfo()` (every integration is asked).
- **`SONDE_QML_DEBUG`** turns it off with `0`, `off`, `false` or `no`.
- **`captureCategory()`** (decision 3): the filter turns captured categories
  on only while a `LogEventSource` is active, and re-applies itself when one
  starts or stops, by installing itself again (Qt has no other way). The
  flags it reads are atomics, because it can run while the thread holds the
  log handler's mutex. Writing its test exposed an older test that cut the
  log handler out of Qt's chain (see [reviewing.md](../guide/reviewing.md#problems-we-have-actually-hit)).

## Open questions

1. *(Settled; see "Implementation notes".)*

## References

- `src/quick/qmldebugclient_p.h`, `qmldebugclient.cpp`: the client and the lookup
- `src/quick/qmlbindingtools.cpp`: `qml_binding`
- `src/quick/quickintegration.cpp`: starting it, capturing
  `qt.qml.binding.removal`, `appInfo()`; `qmlSourceLines`, the QML file and id
  in `object_inspect`
- `src/core/introspectiontools.cpp`: the `(bound)` mark
- `src/core/logeventsource.cpp`: `captureCategory()` ([0005](0005-events.md))
- `tests/gui/test_bindings.cpp`, `tests/core/test_events.cpp`
  (`CapturesCategoriesForItselfOnly`), `tests/core/test_introspection.cpp`
  (`InspectMarksBindings`)
- [using.md, "Is it still bound?"](../guide/using.md#is-it-still-bound-qml_binding),
  [architecture.md, "The QML debug client"](../guide/architecture.md#the-qml-debug-client-qmldebugclientcpp)
- [using.md, "QML state: `qml_eval`"](../guide/using.md#qml-state-qml_eval)
