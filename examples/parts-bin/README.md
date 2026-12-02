# Parts Bin: porting widgets to QML while it runs

A small Qt Widgets inventory: a filterable table of parts, buttons for the
selected part, a form for a new one, and the totals. In the walkthrough
[From widgets to QML](../../notes/examples/widgets-to-qml.md), an agent writes
a Qt Quick version of its window inside the running application, bound to the
same objects, and reloads it until the two windows match.

## What is in it

- **The data lives in a model,** `Inventory` in [main.cpp](main.cpp), which
  knows nothing about widgets. So a QML window can bind to the same object
  the widgets use.
- **One rule stays in the widget code on purpose:** which parts are low on
  stock. The walkthrough shows what a port runs into because of it. Leave it
  there.
- **The finished port** is in the example's own template library,
  [.sonde/qml/](.sonde/qml/): the window `parts-bin.qml` and the component
  `components/PartColumns.qml`. `ui_open` with `{"template": "parts-bin"}`
  opens it, once you have trusted it in your checkout. The walkthrough
  explains how.
- **`installQmlTools()`** in a widgets application: the application links
  `Sonde::Quick` for `ui_open` ([CMakeLists.txt](CMakeLists.txt)).

## Running it

The folder has a [.sonde/config.json](.sonde/config.json), so `sonde` can
build and start it ([agent-loop.md](../../notes/guide/agent-loop.md)):

```bash
cd examples/parts-bin && ../../build/sonde start && cd ../..
```

It listens on the local socket `parts-bin-mcp` and on
`http://127.0.0.1:8799/mcp`. Or start it by hand, from this folder, so that
it finds its template library:

```bash
cd examples/parts-bin && SONDE_HTTP=8799 ../../build/examples/parts-bin/parts-bin
```

To write the port from scratch, as the walkthrough does, move
`.sonde/qml/` out of the way first.
