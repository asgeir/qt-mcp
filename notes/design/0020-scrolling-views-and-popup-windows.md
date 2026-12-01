# 0020: Waiting for scrolling views, and popups outside screenshots

| | |
|---|---|
| **Status** | Implemented |
| **Created** | 2026-11-30 |
| **Updated** | 2026-11-30 |
| **Implemented in** | "Wait for scrolling views to stop, and name popups a screenshot misses" (2026-11-30) |
| **Updates** | [0004](0004-gui-integrations-and-input.md) (settling), [0017](0017-overflow-search.md) (`OpenPopup`) |

## Summary

Input tools now wait, after `settleMs`, until no view is still scrolling on
its own (up to 3 s), and say so if one still is. A click that lands on a
moving view says that the press only stopped it. A screenshot names the open
popups that are in a window of their own, which the image doesn't show.

## Motivation

An agent testing a Qt Quick application by hand-style clicks lost presses
three times in one session. Each followed a `input_scroll`: a Qt Quick
`Flickable` animates a wheel scroll for about half a second, longer than the
100 ms `settleMs`, and a press on a moving `Flickable` stops it instead of
reaching the control under it. The agent worked out why, but only after
retrying; a less careful one would have reported the control as broken.

The same agent took a screenshot after opening a combo box, and the list
wasn't in it: it was a popup in its own window. It had to list the windows
to find it.

Goals: input tools reply when the application is ready for the next press,
and replies explain what a client can't see. Non-goal: waiting for every
animation; only motion that changes where a press goes.

## Design

- **`GuiIntegration::movingViews(window)`** returns the views in a window
  still scrolling on their own. Every integration is asked, as for
  `openPopups()`.
  - Qt Quick: visible `Flickable`s (so `ListView`, `ScrollView`, ...) whose
    `moving` is true.
  - Qt Widgets: active `QScroller`s (kinetic scrolling). Plain widget views
    don't scroll on their own.
- **Waiting:** after `settleMs`, `finishAfterSettle()` checks every visible
  window every 16 ms until nothing moves, for at most 3 s. A wait longer than
  one check is reported ("Waited 420 ms for scrolling to stop"); a view still
  moving at the limit is named. `settleMs: 0` replies at once, as before,
  and names views still moving.
- **Clicks:** `input_click` checks before pressing whether the point is on a
  moving view, and if so says the press stopped it.
- **Popups:** `OpenPopup` gains `window`, the popup's own window if it has
  one (Widgets popups always; Quick popups with `popupType: Popup.Window`).
  `window_screenshot` lists those of the captured window, with the id to capture
  each.

## Alternatives considered

- **A longer default `settleMs`.** Every input tool would get slower, and
  flicks have no fixed length.
- **Waiting before a press instead of after a scroll.** Catches motion the
  application started itself too, but makes every click slower to check and
  harder to explain. The note on a click covers that case.
- **Including popups in the screenshot.** Compositing windows means guessing
  stacking and decorations; naming the window is exact.

## References

- `src/gui/inputtools.cpp`: `finishAfterSettle()`, `finishWhenStill()`,
  `movingViewNote()`.
- `src/quick/quickintegration.cpp`, `src/widgets/widgetsintegration.cpp`:
  `movingViews()`, `OpenPopup::window`.
- `src/gui/windowtools.cpp`: `popupWindowsNote()`.
- Tests: `FlickTest` in `tests/gui/test_quick.cpp`,
  `ScreenshotNamesPopupsInTheirOwnWindow` in `tests/gui/test_windows.cpp`.
