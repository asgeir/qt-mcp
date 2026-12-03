# Widgets demo: Sonde in a Qt Widgets application

The smallest useful Qt Widgets application with Sonde in it. Read it to see
what adding Sonde takes, and run it to try the tools on something simple
before pointing them at your own application.

## What it shows

- **The lines to add,** between the `the drop-in part` markers in
  [main.cpp](main.cpp): a `Sonde::Server`, `installWidgetsIntegration()`,
  `installStandardTools()`, and listening. It listens where the `SONDE_*`
  environment variables say, or else where its own options say.
- **Agent-made QML windows in a widgets application.** When Sonde was built
  with Qt Quick, the demo also links `Sonde::Quick` and calls
  `installQmlTools()`, so `ui_open` works ([CMakeLists.txt](CMakeLists.txt)).
- **Something to try each tool on:** a form with a name field, a colour
  combo box, a volume slider and a Shout check box. The Greet button adds to
  a history list. A File menu has Clear history (Ctrl+L). Every widget has an
  `objectName`, so tools can find it by name. The demo also logs to the
  `demo.*` categories, which `event_read` can show:
  - each greeting;
  - colour changes, at debug level;
  - a warning when the volume goes above 90.

## Running it

```bash
build/examples/widgets/sonde-widgets-demo     # HTTP on 127.0.0.1:8765, local socket "sonde-widgets-demo"
build/examples/widgets/sonde-widgets-demo --port 0 --local my-demo   # local socket only
QT_QPA_PLATFORM=offscreen build/examples/widgets/sonde-widgets-demo  # no window on screen
```

Connect a client, for example Claude Code:

```bash
claude mcp add --transport http widgets-demo http://127.0.0.1:8765/mcp
```

Or try it from the command line with `sonde`, built at `build/sonde`:

```bash
export SONDE_URL=http://127.0.0.1:8765/mcp
build/sonde object_tree
build/sonde input_text '{"object": "nameEdit", "text": "Ada"}'
build/sonde input_click '{"object": "greetButton"}'
build/sonde object_inspect '{"object": "greetingLabel"}'
build/sonde tools                  # every tool, with a line each
```

[tools.md](../../docs/guide/tools.md) explains the tools, and
[using.md](../../docs/guide/using.md#step-4-connect-a-client) the other ways
to connect.
