# 0004: GUI integrations, screenshots and input

| | |
|---|---|
| **Status** | Implemented |
| **Created** | 2026-11-29 (after the fact) |
| **Updated** | 2026-11-30 |
| **Implemented in** | "Add QtMcp: an embeddable MCP server for Qt 6.8+ applications" (2026-11-29); fixes in "Fix code review findings: UB on client input, lifetimes, complexity" (2026-11-29) |
| **Updated by** | [0008](0008-input-delivery-reports.md) (delivery reports), [0011](0011-qml-windows.md) (agent windows are never the default target), [0013](0013-models-state-and-layout.md) (model, cell and layout hooks; non-native dialogs), [0020](0020-scrolling-views-and-popup-windows.md) (waiting for scrolling views), [0022](0022-qml-binding-inspection.md) (`appInfo()`) |
| **Related** | [0003](0003-object-tree.md) |

## Summary

The GUI tools (window list, screenshots, hit-testing and mouse and keyboard
input) work with Qt Widgets, Qt Quick, and plain `QWindow`s. They do it
through `GuiIntegration`, a set of hooks each toolkit implements. Input is
injected through the same entry points QtTest uses, so the application
processes it as real input.

## Motivation

The agent should be able to *see* the application and *use* it as a person
would, with results it can trust. Input must behave like real input, with
double clicks, enter and leave, modal blocking, popups closing on outside
clicks, and shortcuts. Screenshots must match what the application drew.

Non-goals:
- native drag and drop (`QDrag::exec()` runs its own platform loop);
- native file and colour dialogs, which live outside Qt (but see
  [0013](0013-models-state-and-layout.md));
- input to other processes.

## Design

- **`GuiIntegration`:** virtual hooks with "not handled" defaults:
  - `grabWindow`, `objectGeometry` and `objectForWindow`;
  - `children` (the visual tree) and `objectAt` (hit-testing).

  Integrations are asked in order, until one handles a request. Widgets
  and Quick each register one.
- **Screenshots** are rendered by the application itself, with
  `QWidget::grab()` and `QQuickWindow::grabWindow()`. So they work for
  covered windows and need no screen-recording permission. They come at
  logical resolution, so a pixel in the image is a pixel in window
  coordinates. Without an integration, `QScreen::grabWindow()` is the
  fallback.
- **Coordinates** are window coordinates in logical pixels. Tools also accept
  an `object` instead, meaning its centre, or a point relative to it.
- **Input:**
  - `qt_handleMouseEvent` and `qt_handleKeyEvent`, the QPA entry points
    QtTest uses, so events go through `QGuiApplication`'s full processing.
  - Wheel events use `QWheelEvent` and `sendEvent`, because
    `qt_handleWheelEvent` doesn't exist in every supported Qt version.
  - A synthetic, increasing event clock jumps past the double-click
    interval after each click, so two tool calls never merge into a double
    click.
- **Settling:** each input tool waits `settleMs` (100 ms by default) before
  replying, so the reply can describe the state after the application
  reacted. [0020](0020-scrolling-views-and-popup-windows.md) adds a wait for
  views still scrolling.
- **Qt Quick keyboard input** needs an active window, so keyboard tools
  activate the target window first and wait up to 500 ms.

## Alternatives considered

- **`QCoreApplication::sendEvent()` for mouse and keys:** it skips most of
  QGuiApplication's processing. Shortcuts wouldn't fire, and double clicks
  and popups would behave differently.
- **OS-level input** (CGEvent, XTest): it needs permissions, moves the real
  pointer, and doesn't work offscreen or in containers.
- **Screen capture:** it needs permissions and can't see covered windows.

## Implementation notes

- **"Fix code review findings: UB on client input, lifetimes, complexity" (2026-11-29):** a window that closed during the settle delay crashed the
  reply code, which still dereferenced it. Replies now use `QPointer`, and
  cope with the window being gone.
- **The tests found** that Qt Quick drops keys sent to an inactive window,
  while Widgets accepts them. Hence the activation step.
- **The tests also showed** that only the indicator and label of a
  `QCheckBox` react to clicks. The guide says to click near the left edge.
- **Later additions:**
  - delivery reports, saying which objects actually received the input
    ([0008](0008-input-delivery-reports.md));
  - model and layout hooks, and `SONDE_NON_NATIVE_DIALOGS`
    ([0013](0013-models-state-and-layout.md));
  - agent-made windows that never become the default target of these
    tools ([0011](0011-qml-windows.md)).

## References

- `src/gui/sonde/guiintegration.h`, `guiintegration.cpp`,
  `windowtools.cpp`, `inputtools.cpp`, `src/widgets/`, `src/quick/`
- [using.md, "Coordinates and screenshots"](../guide/using.md#coordinates-and-screenshots)
- `tests/gui/`
