# Graphics scene: items that aren't QObjects

A harbour chart in a `QGraphicsView`, for trying Sonde on a Graphics View
application (design [0052](../../docs/design/0052-objects-that-arent-qobjects.md)).
Most of what a scene holds isn't a QObject; Sonde shows such items as
*stand-ins*, so every tool can find, inspect, click and change them.

## What is in it

- **Boats,** plain `QGraphicsItem`s (class `Boat`), selectable and
  focusable, each with a tooltip.
- **Labels,** one `BoatLabel` item per boat, which paints three fields:
  the boat's name, its speed and its berth. The fields aren't items at all;
  [main.cpp](main.cpp)'s `exposeLabelFields()` gives them stand-ins of
  their own (`LabelField#name`, `#speed`, `#berth`), as an application would
  for parts it paints itself. The berth can be changed through its stand-in.
- **A lighthouse,** a `QGraphicsObject` with a property, `lit`: a QObject
  already, shown as it is.
- **A title,** a `QGraphicsTextItem`, and **a search box,** a `QLineEdit`
  in a `QGraphicsProxyWidget`.
- `Sonde::nameGraphicsItemType()` names the boats' and labels' classes, so
  the tools show `Boat` and `BoatLabel` even in a build without RTTI.
- `--boats N` adds N more boats, for trying a large scene.

## Try it

```bash
cmake --build build --target sonde-graphics-scene sonde-cli
SONDE_LOCAL=graphics-scene build/examples/graphics-scene/sonde-graphics-scene &
build/sonde --local graphics-scene object_tree '{"root": "chart", "depth": 3}'
build/sonde --local graphics-scene object_inspect '{"object": "Boat[toolTip=Skadi]/BoatLabel/#speed"}'
build/sonde --local graphics-scene input_click '{"object": "Boat[toolTip=Freyja]"}'
build/sonde --local graphics-scene object_set '{"object": "Boat[toolTip=Njord]", "property": "pos", "value": {"x": 0, "y": 0}}'
```
