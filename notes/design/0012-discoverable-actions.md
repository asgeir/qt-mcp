# 0012: Discoverable actions

| | |
|---|---|
| **Status** | Implemented |
| **Created** | 2026-11-29 (after the fact) |
| **Updated** | 2026-11-29 |
| **Implemented in** | "Make the application's actions discoverable: list_actions and hidden-subtree notes" (2026-11-29) |
| **Updates** | [0003](0003-object-tree.md) |

## Summary

`list_actions` lists every `QAction`, and every Qt Quick Controls `Action`,
in the application, with its menu path, shortcut and state. Closed menus
are included:

```
@0x... QAction#clearAction "Clear history"  Ctrl+L  [File]
```

`object_tree` also changed: it names the hidden subtrees it leaves out
(closed menus with actions first), and class searches look inside hidden
subtrees.

## Motivation

An application's commands are usually QActions, but agents never found
them:
- A closed menu is a hidden widget, and `object_tree` skipped hidden
  subtrees, reporting only "5 hidden subtree(s) omitted".
- Even `{"className": "QAction"}` returned nothing.

Once found, actions are easy to use: `object_invoke` with `trigger`, or
`key_press` with the shortcut.

## Design

- **What's listed:** every object in the tree that is a QAction (not a
  separator) or inherits `QQuickAction`, found by class name so Gui needn't
  link Quick.
- **The menu path** comes from the action's associated objects and the menus'
  `title` properties, read by name, so Gui needn't link Widgets.
- **Left out:** a menu's own entry (`menuAction()`), and actions with neither
  text nor a shortcut.
- **The instructions** tell agents about `list_actions`, and the two ways to
  run an action: `trigger` skips the menu, while the shortcut goes through
  Qt's shortcut handling.
- **`object_tree`:**
  - it lists the hidden subtrees it skipped, with how many objects and
    actions each holds, closed menus with actions first;
  - `className` implies `visibleOnly: false`, unless given.

## Alternatives considered

- **Only telling agents in the instructions** that QActions exist: they'd
  still have to guess where. Changing the tools' output works better than
  advice.

## Implementation notes

- **Recognizing a menu's own entry by its associated objects** failed for
  menus not on a menu bar. Every `QMenu` creates its `menuAction()` as its
  own child, with the menu's title as text, so that is the rule now.
- **An untitled tool bar's toggle action**, which has no text, showed up as
  `""`, and is left out now.
- **Qt Quick:** `Action`s declared inside Items aren't in the visual tree, so
  `list_actions` follows plain QObject children too.
- **Two older tests** asserted that hidden objects never appear in
  `object_tree`'s output. Now that the note names them, the tests check
  that they aren't printed *in the tree*.

## References

- `src/gui/actiontools.cpp`, `src/core/introspectiontools.cpp` (`TreePrinter`)
- [using.md, "Menus, toolbars and shortcuts"](../guide/using.md#menus-toolbars-and-shortcuts)
- `tests/gui/test_actions.cpp`
