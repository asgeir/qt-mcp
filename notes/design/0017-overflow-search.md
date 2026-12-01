# 0017: Finding items that overflow

| | |
|---|---|
| **Status** | Implemented |
| **Created** | 2026-11-30 |
| **Updated** | 2026-11-30 |
| **Implemented in** | "Add layout_overflow: what sticks out of a panel, and why" (2026-11-30) |
| **Updates** | [0013](0013-models-state-and-layout.md) |
| **Updated by** | [0020](0020-scrolling-views-and-popup-windows.md) (`OpenPopup::window`) |
| **Related** | [0003](0003-object-tree.md), [0004](0004-gui-integrations-and-input.md) |

## Summary

A new read-only tool, `layout_overflow`, searches the subtree below an
object for the items that stick out of it. For each one it says:
- which side it sticks out on, and by how much;
- what put it there, such as a negative anchor margin;
- whether something clips it, and whether scrolling can reach it.

It lists only the items that *cause* the overflow, not every descendant
they carry with them. It also lists the open popups opened from the subtree
that go off their window or screen. Both integrations share one walk. Each
integration answers two questions for it: what does it know about one
object's overflow, and which popups are open below an object?

## Motivation

The question came from someone using Sonde on a QML viewer: "which items
overflow below this panel?" `layout_explain` answers it for one item ("extends
outside its parent"). For a subtree, the agent has to walk the tree and call
`layout_explain` or `object_inspect` on each item, and then do the geometry
itself. That is slow, costs many calls, and is easy to get wrong: an
overflowing item's children overflow too, so the walk turns up dozens of
items where one is the cause.

With `window_resize`, added for the same report, the agent can then check
the answer at several window sizes, which is what that person had to do by
hand.

Goals:
- One call answers "what sticks out of X, where, and by how much?", for
  Qt Quick and Qt Widgets.
- The answer names the causes, not their descendants.
- It says whether the overflow can be seen: cut off by a clipping ancestor,
  reachable by scrolling, or drawn outside the box.
- It covers popups (menus, drop-downs, tooltips) opened from the subtree,
  a common place for things to go off screen.

Non-goals:
- Text that is elided or wraps badly inside an item of the right size. That
  is a question for `layout_explain`'s implicit size and size hint notes.
- Deciding whether an overflow is intended. The tool reports the facts and
  their cause; only an overflow that is intended by construction (below) is
  left out.
- Overlap between siblings. `layout_explain`'s `itemsAbove` and
  `siblingsAbove` cover that.

## Design

### The tool

`layout_overflow` is a read-only tool in the GUI library, installed with the
window tools, next to `layout_explain`. The name says what it is about:
layout. `object_` would suggest it works on any QObject.

| Argument | Meaning |
|----------|---------|
| `object` | Object spec of the box to check against (required) |
| `depth` | How far below it to look (default 32) |
| `maxItems` | Most items listed (default 50) |
| `tolerance` | Overflow smaller than this, in pixels, is ignored (default 0.5) |
| `scrollable` | Also list overflow that scrolling can reach (default false) |

### What counts

The walk uses the integration's `children()` and `objectGeometry()`. Both
already exist, and the walk skips hidden items, as `object_tree` does. For
each item, it compares the item's rectangle with two boxes:
- **the box:** `object`'s rectangle, or, inside a scrolling view below
  `object`, that view's content (see below);
- **the parent box:** the item's parent's rectangle.

An item is listed when it extends past the box on some side, and it also
extends past its parent box on that side. The second condition is what
keeps out the descendants: a child that sits inside its overflowing parent
isn't a cause, so only its parent is listed. Under the listed item, the
output gives the number of descendants that go with it.

An item that extends past its parent but not past the box, such as an item
just outside a small `Row` that a larger panel holds, is listed separately
as "outside its parent only". That is often a layout mistake, but it isn't
what the question asked, so these come after the main list.

### What the integrations say

One new `GuiIntegration` hook describes one object, with a default that
returns `std::nullopt`:

```cpp
struct OverflowFacts
{
    bool clips = false;            ///< Children are cut off at this object's bounds.
    QObject *scrolledContent = nullptr; ///< The child this object scrolls, if it is a scrolling view.
    QMarginsF allowed;             ///< How far it may extend past its parent by design.
    QStringList causes;            ///< What placed it, e.g. "anchors.bottomMargin: -12".
    bool decoration = false;       ///< Looks like a decoration: no children, text or input.
};
virtual std::optional<OverflowFacts> overflowFacts(QObject *object);
```

- **Quick:**
  - `clips` is `item->clip()`.
  - A `Flickable` (`ListView`, `GridView`, `ScrollView`'s flickable and
    others) scrolls its `contentItem`.
  - `allowed` is a Control's background's negative insets.
  - `causes` names negative anchor margins.
  - `decoration` is an item with no children, no `text` property, and no
    mouse, touch or hover input.
- **Widgets:**
  - every widget clips its children;
  - a `QAbstractScrollArea`'s viewport scrolls the widget it shows.

The walk adds the causes it can see from geometry alone: a negative
position in the parent (`x -8`), or a size larger than the parent's
(`width 400 > parent 300`).

### Scrolling and clipping

When the walk reaches a scrolling view's content, that content isn't itself
an overflow: it is meant to be larger than the view. Its rectangle becomes
the box for everything inside it. So, for a listed item:
- **inside a scrolling view:** an item that sticks out of the view's
  *content* is listed. One that sticks out of the view or the root, but is
  inside the content, can be reached by scrolling. It is left out unless
  `scrollable` is true. The scrolling view itself is measured as any other
  item.
- **clipped:** the nearest clipping ancestor up to the root, with the
  fraction of the item still visible (as `layout_explain`'s `clippedBy`
  does).
- **drawn outside:** not clipped, so the item is drawn over whatever is
  beside the box. In Qt Quick this is the common case, because `clip`
  defaults to false.

### Intended overflow and decorations

There are three common kinds of item placed partly outside its parent:

1. **A control's background with negative insets.** Styles do this for
   shadows and focus rings. Overflow up to the insets (`allowed`) is
   intended by construction, so it is not counted.
2. **Small decorations:** badges, shadows, glows. No rule tells reliably
   whether one is intended, so they are listed, marked `(decoration?)`, and
   sorted after the other items.
3. **Negative anchor margins and positions,** sometimes on purpose and
   sometimes a bug. They are listed with their cause next to the amount, so
   the agent can judge them against the code.

### Popups

Popups are drawn above everything. In Qt Quick their items are moved under
the window's overlay, and in Qt Widgets they are top-level windows. Either
way they aren't below `object` in the visual tree. But they are often what
goes wrong: a menu opened near the bottom of the window runs off it. So
there is a second hook:

```cpp
struct OpenPopup
{
    QObject *popup = nullptr;  ///< The popup.
    QObject *opener = nullptr; ///< The object it belongs to, below the root.
    QRectF rect;               ///< Where it is, in global coordinates.
    QRectF bounds;             ///< What it must stay inside, in global coordinates.
    QString boundsName;        ///< "the window" or "the screen".
};
virtual QList<OpenPopup> openPopups(QObject *root);
```

- **Quick:** the open `Popup`s whose `parent` item is the root or below it.
  A popup in the window's overlay must stay inside the window. A popup in
  a window of its own (`popupType: Popup.Window`) must stay inside the
  screen's available area.
- **Widgets:** visible popup and tooltip windows (menus, combo box
  drop-downs) whose parent widget is the root or below it. They must stay
  inside the screen's available area.

A popup is measured against its bounds, not the root: it is meant to go
outside its panel. Closed popups have no geometry, so they are not listed.

### Output

Text, one line per item, largest overflow first, as the other diagnostic
tools do: findings first, then details.

```
3 item(s) overflow @0x.. QQuickPane#panel (380x280 at 10,10):
  @0x.. QQuickFlow#flow: bottom +412 px (height 692 > parent 280), drawn outside (+2 descendants)
  @0x.. QQuickText#caption: right +36 px, clipped by @0x.. QQuickItem#strip (62% visible)
  @0x.. QQuickRectangle#shadow: bottom +4 px (anchors.bottomMargin: -4), drawn outside (decoration?)
Outside their parent only:
  @0x.. QQuickRectangle#badge: top +4 px of @0x.. QQuickRow#tags (y -4)
Open popups:
  @0x.. QQuickMenu#exportMenu (from @0x.. QQuickButton#export): bottom +64 px outside the window
```

A side's amount is how far the item goes past the box, not past its
parent: that is the number someone looking at the screen wants. With
`maxItems` reached, the last line says how many more there were. With no
overflow, the reply says so and gives the root's rectangle, so the agent can
see what was checked.

## Alternatives considered

- **An `overflowOnly` filter on `object_tree`:** `object_tree` prints
  structure; this needs geometry, clipping and a cause rule, which would
  make the tree printer far more complicated for one use.
- **One `overflow()` per integration, each walking its own tree:** the walk
  and the cause rule would be written twice. Only the facts about one object
  and the popups differ between Widgets and Quick, so only they go into the
  integration.
- **Listing every item outside the root:** simple, but in the case that
  prompted this it lists every child of the overflowing `Flow`. The cause
  rule keeps the answer short.
- **Measuring against the window instead of an object:** a window is just a
  root here (`object` can name it), and most questions are about a panel.
- **Guessing intent for negative offsets and leaving those out:** no rule
  is reliable, and a wrong guess hides a bug. Reporting the cause lets the
  reader decide.
- **Measuring popups against the root:** a popup is meant to leave its
  panel, so every open menu would be listed.

## Implementation notes

All in "Add layout_overflow: what sticks out of a panel, and why"
(2026-11-30):
- **Scrolling content is reported as one item.** The design said an item
  inside a scrolling view's content that goes past the root is "reachable
  by scrolling". But the content item is exempt from the cause rule, and
  what is inside it sits inside it, so nothing was ever listed. Instead,
  the content item itself is listed under "Reachable by scrolling" when it
  goes past the root, with its descendants counted. That is the item that
  causes it, and its "drawn outside" note catches a `ListView` or
  `Flickable` without `clip`, a common mistake.
- **Descendant counts include a control's own items.** A `Button` in an
  overflowing `Flow` counts its background and label too. That is what is
  in the visual tree, so the count is left as it is.
- **The code** is in `src/gui/overflowtools.cpp` rather than
  `windowtools.cpp`, which was already long.
- **Testing:** `tests/gui/test_overflow.cpp` covers each kind of finding.
  The inset test checks that the background really sticks out, and the
  widget popup test checks the platform left it off screen, so neither
  passes without testing anything.

## Decisions

- **The name** is `layout_overflow`: the tool is about layout, and `object_`
  suggests any QObject.
- **Popups** are listed, against their window or screen.
- **Negative offsets** are reported with their cause, not judged; only a
  control background within its negative insets is left out.

## References

- `src/gui/overflowtools.cpp` (the tool and the walk)
- `src/gui/windowtools.cpp` (`layout_explain`, `window_resize`)
- `src/gui/sonde/guiintegration.h` (`GuiIntegration`)
- `src/quick/quickintegration.cpp` (`clipJson`, `itemNotes`)
- `src/widgets/widgetsintegration.cpp` (`layoutInfo`)
- `tests/gui/test_overflow.cpp`
- `notes/guide/using.md` ("What sticks out?")
