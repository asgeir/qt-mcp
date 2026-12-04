# 0050: The nearest ancestor in a spec

| | |
|---|---|
| **Status** | Implemented |
| **Implemented in** | "Find the nearest ancestor with ^ and [property] in a spec" (2026-12-04) |
| **Created** | 2026-12-04 |
| **Updated** | 2026-12-04 |
| **Related** | [0037](0037-reading-big-applications.md) (object specs: `*=`, notes on several matches) |

## Summary

An object spec finds objects by searching down from the windows, and a path
searches down from each match. Nothing searches up. This design adds two
things to a spec:
- **An upward step:** a path part that starts with `^` names the nearest
  ancestor of the previous match that fits it: `#altitudeLabel/^[coordinate]`.
- **A property test without a value:** `[coordinate]` matches an object that
  has a readable `coordinate` whose value isn't null.

Every tool that takes a spec gets both, as do `state_record`'s and
`ui_open`'s `objects`.

## Motivation

**Finding what an object belongs to.** In the QML viewer test (private,
2026-12-03), the agent needed the map position of the aircraft a label
belonged to. The position was on an item four levels up. In `qml_eval` it
walked `parent.parent.parent`; in `state_record` it wrote the path out the
same way. Each time it had to find out how many levels, and the count
breaks when the QML changes. What it wanted to say is "the nearest item
above this label that has a `coordinate`".

**Other cases of the same shape:**
- The delegate a cell's widget is in, which holds the row's data.
- The dialog a button is in, or the panel that is disabled.
- The item that has the property a binding reads, such as `model`.

**The other direction is there already.** The Graphics View report asked
for "the editor in the item whose callsign is X". A path already does that
for QObjects, `[callsign=ICE123]/FreeTextEditor`, but the guide doesn't
show it. This design adds that example to the guide.

**Goals:**
- Name the nearest ancestor with a property, or of a class, from an object
  the agent has.
- The same in every tool, with no new tool and no new argument.

**Non-goals:**
- Siblings, or the nth ancestor (`..`, a count): both break when the tree
  changes.
- Objects that aren't QObjects (Graphics View items): the later Graphics
  View design.

## Design

### `^`: the nearest ancestor that fits

In a path, a part that starts with `^` searches up instead of down: from
the previous match's parent, through its parents, to the top, it takes the
first object that fits the rest of the part.

```
#altitudeLabel/^[coordinate]          the nearest item above the label with a coordinate
QPushButton[text=OK]/^QDialog         the dialog the OK button is in
#cell/^[model]/QLabel#title           a label below the nearest ancestor with a model
```

- "Parent" is the parent the tree shows (`object_tree`): a Qt Quick item's
  visual parent, otherwise its QObject parent. That is what the agent sees,
  and what `parent` means in QML.
- `^` can't start a spec: there is nothing to go up from.
- The search starts at the parent, so `^QLabel` from a QLabel finds the
  next QLabel up, not itself.

### `[property]`: has the property

`[name]` without `=` matches an object that has a readable property
`name` (declared or dynamic, QML properties included) whose value isn't
null or undefined. It combines like the other parts: `QQuickItem[model]`,
`^[coordinate]`. `[name=value]` and `[name*=value]` don't change.

### What the agent reads

- The server's instructions, which explain specs once for every tool, get
  one line: "`/^X`: the nearest ancestor that fits X; `[p]`: has property
  p." The tool list doesn't change.
- tools.md's spec table gets three rows: `^`, `[property]`, and a downward
  path through a property value (`[callsign=ICE123]/FreeTextEditor`).
- An error names the part that failed and where it started:
  "No ancestor of @0x... QLabel#altitudeLabel matches '^[coordinate]'".

### Tests

- `^Class`, `^#name` and `^[property]` find the nearest ancestor, skipping
  closer ones that don't fit.
- `^` follows a Qt Quick item's visual parent, not its QObject parent.
- `^` at the start of a spec is an error; so is no ancestor matching.
- `[property]` matches a declared, a dynamic and a QML property, and not a
  property whose value is null.
- In `state_record`'s `objects` and in `object_inspect`.

## Implementation notes

- **A path can start with an id,** `@0x.../^[coordinate]`: an agent often
  has an object's id, from `object_at` or `object_tree`, and wants what it
  belongs to. Before, an id was accepted only as a whole spec.
- **Null** is a null variant or pointer, or a QML `var` holding JavaScript's
  `null` or `undefined`. A `var` that was never set comes back from
  `QObject::property()` as no value at all, so it doesn't match either.
- **No note on several matches** for a `^` part: the nearest is one object.
- **Tests:** `FindTheNearestAncestor` (QObject parents, ids, errors) and
  `NearestAncestorFollowsTheVisualParent` (a Text shown under another item
  than its owner, a `var` left unset, through `object_inspect`).

## Decisions as proposed

1. **How to say "up".** Settled; see below.
2. **Which parent.** Settled; see below.
3. **`[property]` without a value.** Settled; see below.
4. **Where it is explained.** Settled; see below.

The options as proposed, with the recommendation first:

1. **How to say "up":** a path part that starts with `^`. *Alternatives:*
   a word, `closest(...)` (longer, and a second syntax inside specs); `..`
   steps to a parent (needs the count, which is what breaks); a tool of its
   own (bytes in the tool list, and the other tools still couldn't use it).
2. **Which parent:** the tree's, a Qt Quick item's visual parent first.
   *Alternative:* always the QObject parent (in QML that is often the
   component's root or the engine's objects, not what is shown around it).
3. **`[property]` without a value:** has a readable property whose value
   isn't null. *Alternatives:* has it at all, null or not (a QML property
   declared on every delegate but set on one would match them all); or no
   new test, with `^` taking only classes and names (the viewer's case
   needs a property).
4. **Where it is explained:** one line in the server's instructions, and
   tools.md. *Alternative:* in the descriptions of the tools that take a
   spec (bytes in the tool list, at its budget).

## Decisions

All four settled as recommended (2026-12-04).

1. **How to say "up":** a path part that starts with `^`.
2. **Which parent:** the tree's, a Qt Quick item's visual parent first.
3. **`[property]` without a value:** has a readable property whose value
   isn't null.
4. **Where it is explained:** one line in the server's instructions, and
   tools.md.

## Alternatives considered

- **An `ancestors` list in `object_inspect`.** It shows them, but the agent
  still can't name one in the next call without copying its id, which
  changes from run to run.
- **`qml_eval` only.** It already reaches any item in QML, but not widgets,
  and `state_record`, `ui_open` and the input tools take specs, not
  JavaScript.

## References

- The QML viewer test's notes, finding 4 (private, 2026-12-03).
- The Graphics View report, item 8 (private, 2026-12-04).
