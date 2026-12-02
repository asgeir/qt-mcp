# Quick demo: Sonde in a Qt Quick application

The smallest useful Qt Quick application with Sonde in it: the Qt Quick
counterpart of [the widgets demo](../widgets/README.md).

## What it shows

- **The lines to add** for Qt Quick, in [main.cpp](main.cpp). The
  application calls `installQuickIntegration()` before it creates its QML
  engine, then `installStandardTools()`, and `installQmlTools()` for the
  QML-only tools: `qml_eval`, `qml_binding`, `ui_open` and `ui_close`.
- **Something to try them on,** in [Main.qml](Main.qml):
  - a name field, a Shout switch, a volume slider and a Greet button;
  - the greeting is a label, and the window counts greetings in its `count`
    property;
  - every item has an `objectName`, so tools can find it by name;
  - `console.info` and `console.warn` calls go to the log, where
    `event_read` reads them.

## Running it

```bash
build/examples/quick/sonde-quick-demo     # HTTP on 127.0.0.1:8766, local socket "sonde-quick-demo"
SONDE_HTTP=8790 build/examples/quick/sonde-quick-demo   # the SONDE_* variables override both
QT_QPA_PLATFORM=offscreen build/examples/quick/sonde-quick-demo
```

Then connect a client, as for the widgets demo, or try a QML tool from the
command line:

```bash
export SONDE_URL=http://127.0.0.1:8766/mcp
build/sonde qml_eval '{"object": "mainWindow", "expression": "count + 1"}'
build/sonde qml_binding '{"object": "greetingLabel"}'
```

[using.md](../../notes/guide/using.md) explains the tools, and
[the packet-lag walkthrough](../../notes/examples/packet-lag.md) shows what
`ui_open` can do.
