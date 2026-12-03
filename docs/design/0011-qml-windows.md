# 0011: Windows the agent writes in QML

| | |
|---|---|
| **Status** | Implemented |
| **Created** | 2026-11-29 (after the fact) |
| **Updated** | 2026-11-29 |
| **Implemented in** | "Add ui_open_qml / ui_close and the packet-lag walkthrough" (2026-11-29); fixes in "Fix review findings: stale pids, TableView scrolling, diff limits, threads" (2026-11-29) |
| **Updates** | [0004](0004-gui-integrations-and-input.md) |
| **Updated by** | [0023](0023-qml-template-library.md) |
| **Related** | [0005](0005-events.md), [0009](0009-signal-watches.md), [0013](0013-models-state-and-layout.md) (`qml_eval`, installed together) |

## Summary

`ui_open` lets the agent open a window of its own inside the
application, written in QML and bound to live application objects. For
example, it can plot how old each network packet is when the application
handles it. `ui_close` closes one. They're installed with
`installQmlTools()`, from `Sonde::Quick`, which works in Widgets
applications too.

## Motivation

Some bugs are in *how data changes over time*: timing, ordering, a value
drifting. A screenshot shows one moment, and a log of hundreds of events
hides the pattern. A small live visualization next to the real UI shows it
at a glance, and the agent can screenshot its own visualization. The
[packet-lag walkthrough](../examples/packet-lag.md) is the example.

## Design

- **`objects: {name: spec}`** makes application objects context properties,
  so the QML binds to their properties, reacts to their signals, or shows
  their models. An object that is destroyed becomes `null`.
- **`sonde`:** always present. `onEvent(e)` receives every Sonde event
  ([0005](0005-events.md)).
- **An engine of Sonde's own,** not the application's, so the windows'
  lifetime doesn't depend on it. The application's QML modules can still be
  imported.
- **Polite windows:**
  - an `Item` root is wrapped in a window;
  - the window doesn't take focus;
  - its transient parent is the application's window, so it never keeps
    the application running;
  - `window_list` marks it, and it is never the default target of the
    other tools.
- **Errors** come back with line and column, and creation warnings too.
  `replace` swaps the QML, keeping the old window if the new QML has errors.
  At most 16 windows.
- **It runs client code,** with the same power as `object_invoke`. Debug
  builds only.

## Alternatives considered

- **`.ui` files through QUiLoader:** layout, but no bindings or logic, so no
  good for live data.
- **Visualizing outside the application,** from data the tools read:
  better for after-the-fact analysis, but not for live or fast-changing
  data, or for a picture beside the real UI.
- **The application's own engine:** in the tests it was destroyed before the
  server. Objects created in an engine that is gone crash when they are
  deleted.

## Implementation notes

- **On the offscreen platform the new window took focus** despite the flag,
  so the next `input_keys` went to it. Focus is now handed back to the
  application's window, and agent windows are never the default target.
- **Many widget properties have no NOTIFY signal** (`QLabel::text`,
  `QPushButton::text`), so bindings to them never update. The tests found
  it; the guide says to use a `Timer` for those.
- **Recording the walkthrough,** the agent passed a window's *title* to
  `replace`, as the other window tools allow, and it failed. `replace` and
  `ui_close` now accept ids, titles and objectNames.
- **"Fix review findings: stale pids, TableView scrolling, diff limits, threads" (2026-11-29)**, from the review:
  - A window whose QML refused to close (`close.accepted = false`) was
    deleted anyway. It is now kept.
  - Event sources added after a window opened never reached its `sonde`
    object. They are now picked up within a second.

## References

- `src/quick/qmlwindowtools.cpp`, `sonde/qmlwindowtools.h`, `sonde/qmltools.h`
- [using.md, "Windows the agent writes in QML"](../guide/qml-windows.md#windows-the-agent-writes-in-qml),
  [packet-lag.md](../examples/packet-lag.md)
- `tests/gui/test_qmlwindows.cpp`, `examples/pump-monitor/`
