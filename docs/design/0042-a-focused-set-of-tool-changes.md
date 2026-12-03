# 0042: A focused set of tool changes

| | |
|---|---|
| **Status** | Implemented |
| **Implemented in** | "Add state_record: how properties changed over time" and the merges of 0042-qml, 0042-layout and 0042-core (2026-12-03) |
| **Created** | 2026-12-03 |
| **Updated** | 2026-12-03 |
| **Related** | [0016](0016-main-thread-stack-samples.md) (stalls), [0017](0017-overflow-search.md) (layout_overflow), [0023](0023-qml-template-library.md) (ui_open's engine), [0027](0027-tool-names-and-token-cost.md) (the budget), [0034](0034-instruments.md) (instruments), [0039](0039-testing-the-tool-list.md) (the tool-list test) |

## Summary

Sonde was tried privately on a multithreaded Qt Quick application: moving
items, overlay labels, and background work on a thread pool. The
application's details stay private; this document has only what it showed
about Sonde. Sonde found its way around, but at each step one of its
promises fell short, or a question took a hand-written probe or hundreds of
calls. The answer is a small set: five fixes to what the tools already
promise, one new tool for watching things change over time, and two
extensions. The tool list grows by one tool.

## Motivation

What the private test showed, in Sonde's terms:

1. **An object reachable only through a property can't be read.** The
   application's main model was a `QObject *` property of its controller,
   with no parent. `object_inspect` shows the property's value as an id,
   but every tool then answers "No live object with id …": lookup by id
   only accepts objects in the object tree.
2. **`qml_eval` doesn't see a file's imports.** Its description says
   "imports are in scope", but an expression naming a singleton the file
   imports fails with "is not defined". It evaluates a `QQmlExpression` in
   the object's context, and a context holds ids and context properties,
   not the file's imports.
3. **A `ui_open` window doesn't see the application's singletons.** A name
   registered with `qmlRegisterSingletonInstance` resolves there to an empty
   type wrapper: `ui_open` uses an engine of its own (design 0023's trust
   guard is on it). Passing the object through `objects` works, but nothing
   says so.
4. **A JavaScript array in a QML `property var` reads as `{}`.**
   `object_inspect` shows it empty; `qml_eval` reads it.
5. **`layout_explain` missed text drawn over text.** Two labels, each in an
   item of its own, overlapped by 28 pixels; `itemsAbove` was empty for
   both, because it compared later siblings only.
6. **A signal trace spent its budget on one signal.** A clock's
   `timeChanged` fired 1,807 times in a minute and used all 500 recorded
   events in the first seconds; the rarer signals that mattered were
   counted but not recorded. `exclude` exists, but an agent learns that
   after the budget is gone.
7. **Stutter is a matter of time, and Sonde sees moments.** The test's
   stutter was motion: an item's drawn position froze for 100 ms when the
   application paused its clock to plan, and once jumped 1.6 m when a new
   plan took over. The main thread was never blocked, so stall detection
   saw nothing. Measuring it took a hand-written QML window, opened with
   `ui_open`, that recorded the position on every change and looked for
   steps out of line.
8. **Background work is invisible.** The planning ran through
   `QtConcurrent::run` on the global thread pool, with no QObject on a
   worker thread. Nothing in Sonde said whether work was running.
9. **Finding every overlap took 187 calls.** There is no tool for "which
   texts under this root overlap"; the sweep was one `layout_explain` per
   text, each a process and an HTTP session of its own.

**Goals:**
- Each tool keeps the promise its description makes.
- The questions above take one call, not a probe or a sweep.
- The list grows by one tool, within a raised budget, and every change is
  an addition (1.x).

**Non-goals:**
- The worker-thread design itself: stack samples of other threads, objects
  on other threads. Decision 8 is only its first, cheapest part.
- Hot-reloading an application's own QML.

## Design

### Fixes (no new arguments)

1. **Lookup by id follows `QObject *` properties.** When an id isn't in the
   object tree, the lookup walks, from the tree, the values of readable
   `QObject *` properties (and lists of them), with a visited set and a
   depth limit, and accepts the id if one of them is that object. Every
   object reached is one the application handed out through a property,
   so no arbitrary pointer is ever dereferenced; the guarantee of today's
   lookup stands. Only the fallback pays for the walk.
2. **`qml_eval` sees the file's imports.** When an expression fails with a
   `ReferenceError` for a name, `qml_eval` evaluates it again in a small
   component compiled with the object's file's `import` lines (read from
   its source URL, which Sonde already reports) and created in the object's
   context, so ids and context properties still resolve. Needs a spike
   (decision 3). If it can't be done well, the description stops promising
   imports.
3. **`ui_open` says how to reach the application's objects.** Its
   description and the guide say to pass them through `objects`; and when
   a template's QML fails on a name that is an application singleton's, the
   error says so.
4. **JavaScript values read as what they hold.** `variantToJson()` unwraps a
   `QJSValue` (array, object, number, string), as `qml_eval` already does.
5. **`layout_explain` sees what is drawn over an item from anywhere**
   (implemented with this design's draft, `GuiTest.QuickItemsDrawnOverFrom
   AnotherSubtreeAreListed`): later siblings as before, and every visible
   item with contents in the subtrees painted after the item or any of its
   ancestors, at most 10. The widgets side (`siblingsAbove`) compares later
   siblings only too; a widget can be covered by a later sibling of one of
   its ancestors, so it gets the same walk (decision 11).
6. **A trace keeps the rarer signals.** Each signal of a trace records at
   most 100 emissions as events, out of the 500, so one frequent signal
   can't use them all; the summary still counts every emission, and says
   which signals reached their cap.

### New: `state_record`

Watches properties for a while and reports how they changed, with the
hitches and jumps flagged. One call replaces the hand-written probe.

```json
{"objects": {"plane": "#marker"}, "series": ["plane.coordinate.latitude", "plane.coordinate.longitude"],
 "durationMs": 5000}
```

- **What it records:** each change of each series (a property path, as the
  instruments' `series` take), with its time, on the main thread; or, with
  `intervalMs`, a sample at that interval.
- **What it returns:** per series, the number of changes, the median
  interval and step, and the outliers: **hitches** (an interval over three
  times the median) and **jumps** (a step over four times the median, for
  numbers; series that are pairs, such as latitude and longitude, can be
  joined into one distance, decision 7). The samples themselves, capped,
  for the agent to look at. `$message` says what was found first.
- **An asynchronous tool,** like `state_wait`: it answers when the duration
  ends, at most 60 s.

### Extensions

7. **`app_status` says whether background work is running:** the global
   thread pool's active and maximum thread counts. An application with
   pools of its own can't be seen this way; that is the worker-thread
   design's question.
8. **`layout_overflow` lists overlapping texts** with a new argument,
   `overlaps: true`: under the root, the pairs of visible text items
   (`QQuickText`, `QLabel` and the like) that are drawn over each other,
   with how much they overlap. Text over text is the overlap that is a bug;
   a background under its text is not, so other items are left out.

### Presentation (the guides)

- For "check every X", use a repro script (`sonde run`): one process, one
  session, a loop. The test's sweep was 187 separate commands.
- With an application that works in the background, a command can be
  refused while it is busy: read its status after each one, or wait on its
  "busy" property with `state_wait`.

### Cost

One tool, about 700 bytes: the budget goes from 22,000 to 22,800 bytes.
The descriptions of `qml_eval`, `ui_open`, `app_status`, `layout_overflow`
and `signal_trace_start` change by a few words each.

## Implementation notes

On branch focused-tools (2026-12-03), in parts merged together.

- **Fix 2 was misdiagnosed.** A QML context does carry its file's imports:
  an object declared in a file sees the singletons that file imports. What
  failed was the root of a type written in QML: `qmlContext()` gives the
  context of the file that declares it, so the type's own file's ids and
  imports are out of reach. So no component is compiled from import lines;
  `qml_eval` retries, on a `ReferenceError`, in the type's own file context,
  found through its descendants' contexts (public API only). A root with
  nothing declared in its file keeps the original error. An expression
  with side effects before its `ReferenceError` runs twice.
- **Fix 1:** the fallback walks properties holding objects (pointers,
  `QVariant`s and lists of them) breadth-first, three levels deep, within
  the existing search limit; `QQmlListProperty` isn't opened (Core doesn't
  link QtQml).
- **Fix 4:** a private hook, `src/core/jsvalues_p.h`, set by the Quick
  library, unwraps a `QJSValue` for `variantToJson()`, so Core still
  doesn't link QtQml. A function reads as `"<function>"`.
- **Fix 6:** per (object, signal) row; each summary row gains `recorded`
  and `capped`.
- **Decision 8:** `QThreadPool::globalInstance()` is first called on the
  application's thread before the worker thread starts, so the pool is
  never created as a child from the worker.
- **Decision 9:** a private resolver, `src/gui/showntext_p.h`, says where an
  object draws text; no public hook.
- **Decision 11:** clipping is applied: a widget's rectangle is cut to what
  its ancestors show, and candidates to theirs.
- **The budget:** the merged list came to 22,889 bytes; `state_record`'s
  description was shortened to bring it under 22,800.
- **Checked against the private test application**, it found a bug in
  `state_record`: it listened to the change signal of a path's first
  property only, so a path from a label up to the item that moves
  (`label.parent.….coordinate`) saw one change in a minute. It now listens
  at every step of the path (`GuiTest.StateRecordFollowsAPathThroughItems`).
  Then one call per item found the hitch at a replan that had taken a
  hand-written probe. The same check showed `layout_overflow`'s overlaps
  finding four pairs where one had been seen, `app_status` seeing the
  thread pool busy during a plan, and the trace keeping the rare signals.
  It also showed that the test application's `qml_eval` failures had been
  on objects declared in other files (Qt's own among them), where the names
  rightly aren't in scope; the new error message says what is.
- **Found on the way:** `state_wait`'s `contains` had been cut to "Until
  the property." by the short descriptions (repaired), and a recorder test
  refused any tool named with "record" (narrowed to the recorder's own
  methods).

## Decisions as proposed

1. **The scope:** all of it, one branch, the fixes first. Settled; see below.
2. **Lookup through properties (fix 1):** the id fallback. Settled; see below.
3. **`qml_eval` and imports (fix 2):** a spike first. Settled; see below.
4. **The trace's per-signal cap (fix 6):** 100 of 500. Settled; see below.
5. **`state_record` as a tool, or an instrument:** a tool. Settled; see below.
6. **Its name:** `state_record`. Settled; see below.
7. **Joined series:** a `join` argument. Settled; see below.
8. **Background work in `app_status`:** the global pool. Settled; see below.
9. **Overlapping texts:** an option of `layout_overflow`. Settled; see below.
10. **The budget:** 22,800 bytes. Settled; see below.
11. **Widgets too (fix 5):** the same walk. Settled; see below.

## Decisions

Settled one at a time, in the order above.

1. **The scope:** all of it, on one branch, the fixes first: they are small,
   each has its own test, and the guides change once (2026-12-03).
2. **Lookup through properties:** when an id isn't in the object tree, Sonde
   looks for it among the values of `QObject *` properties of objects in the
   tree, with a visited set and a depth limit; no arbitrary pointer is
   dereferenced. No path syntax in specs for now; 1.x can add one
   (2026-12-03).
3. **`qml_eval` and imports:** a spike first, of retrying a failed name in a
   component compiled with the file's own `import` lines, in the object's
   context; it must handle relative imports and files whose source can't
   be read. If it doesn't hold up, the description stops promising imports
   and the guide points to `ui_open`'s `objects` (2026-12-03).
4. **The trace's per-signal cap:** each signal records at most 100 of a trace's
   500 events; the summary counts every emission and names the signals that
   reached their cap. A warning when tracing starts would come after the
   events were lost (2026-12-03).
5. **`state_record` is a tool:** an agent needs the numbers and the flags in its
   reply; an instrument draws for a person, and stays available for that
   (2026-12-03).
6. **The name:** `state_record`, in the `state` group beside `state_wait` and
   `state_snapshot`, which also watch properties. `state_watch` would be
   confused with `signal_watch` (2026-12-03).
7. **Joined series:** `"join": [[a, b], ...]` treats a pair as one series
   whose steps are distances: metres on the ground for a coordinate's
   latitude and longitude, a straight-line step otherwise; hitches and jumps
   are judged on it. Separately, a diagonal jump can hide in two ordinary
   steps, as the test's did (2026-12-03).
8. **Background work in `app_status`:** the global thread pool's active and
   maximum thread counts, as the first step of the worker-thread design;
   pools an application makes itself are left to that design (2026-12-03).
9. **Overlapping texts:** `layout_overflow` with `overlaps: true` lists the pairs
   of visible texts under the root drawn over each other, and how much; other
   items are left out, as a background under its text is no bug. An option,
   not a tool: the same walk, and one tool fewer (2026-12-03).
10. **The budget:** 22,800 bytes, from 22,000, for `state_record` (about 700) and
    the new arguments; still a fifth below the 29,357 of before the short
    descriptions (2026-12-03).
11. **Widgets too:** `layout_explain` on a widget also walks the later siblings of
    its ancestors and reports what covers it, in `siblingsAbove` (the name
    stays, 1.x; its description says it holds more than siblings), so both
    integrations answer alike (2026-12-03).

## Alternatives considered

- **Use the application's engine for `ui_open`:** its singletons would then
  resolve, but design 0023's URL guard would apply to the application's
  own QML, and a template could change the application's engine.
- **A path syntax for specs** (`viewer.aircraft`): see decision 2.
- **More stall machinery for stutter:** the stutter here wasn't a blocked
  thread; a recording of what changed, and when, is what showed it.

## References

- `src/core/objecttree.cpp` (lookup by id, `variantToJson()`)
- `src/quick/qmltools.cpp` (`qml_eval`), `src/quick/qmlwindowtools.cpp`
  (`ui_open`'s engine), `src/quick/quickintegration.cpp` (`itemsAbove()`)
- `src/core/signaltrace.cpp` (`kMaxRecorded`), `src/core/server.cpp`
  (`app_status`), `src/gui/overflowtools.cpp` (`layout_overflow`)
