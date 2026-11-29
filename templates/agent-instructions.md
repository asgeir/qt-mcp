<!-- Paste this into your project's CLAUDE.md or AGENTS.md, and adjust the
     paths, names and port. It tells an AI coding agent how to run your
     application and check its own work in it. -->

## Running and checking the application

The application embeds a QtMcp server in debug builds, so you can look at it
and drive it while it runs. Use this to check your changes in the running
application before saying they work.

- **Build and (re)start:** `python3 third_party/qt-mcp/tools/qtmcp-run restart`.
  It builds, replaces the copy it started before, and waits until the
  application is ready. On a build error it prints the end of the build
  output and exits with status 2. Run it after every change you want to try.
- **Talk to it:** `python3 third_party/qt-mcp/tools/mcpcall.py <tool> '<json>'`
  with `QTMCP_URL=http://127.0.0.1:8765/mcp`. `mcpcall.py list` lists the
  tools; each one describes itself. A new session is started by itself after
  a restart. Screenshots are saved as PNG files you can open.
- **Or as MCP tools:** if the `myapp` MCP server is connected (through
  `qtmcp-bridge --reconnect`), its tools work the same and survive restarts.
  A call that fails with "closed the connection before answering" was cut off
  by a restart; send it again.
- **Its output:** `python3 third_party/qt-mcp/tools/qtmcp-run log -n 100`.
  `events_read` and `events_wait` give you the same Qt log, filterable.
- **Stop it** when you are done: `qtmcp-run stop`.

How to check a change:

1. Reproduce the problem first, with the tools, and note exactly what you saw.
2. Make the change, `qtmcp-run restart`, and repeat the same steps.
3. Check the result at the Qt level, not only on screen (`object_layout`
   explains a widget that is cut off or covered, `list_actions` lists the
   menu commands): `object_inspect`
   for state, `model_read` for tables and lists, `events_wait` for log
   lines, `signal_watch` before acting to confirm a signal fired, and
   `state_snapshot` / `state_diff` to see everything an action changed.
   `mouse_click` reports which objects received the press; read it. Wait
   with `wait_until` or `events_wait`, never with `sleep`.
4. Say what you verified and how. If something could not be checked, say so.

If `qtmcp-run` reports that something else is already listening, I am
probably running the application from my IDE, perhaps in the debugger. Don't
stop it; ask me. If tool calls time out, the application may be paused at a
breakpoint.
