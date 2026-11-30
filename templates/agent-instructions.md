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
- **Talk to it through the `myapp` MCP tools.** They are connected through
  `qtmcp-run bridge` (`qtmcp-bridge --reconnect` on this checkout's socket),
  so they survive restarts. Each tool describes
  itself; read the descriptions, because there is usually a tool that checks
  what you want without asking me. A call that fails with "closed the
  connection before answering" was cut off by a restart; send it again.
- **Only if those tools aren't connected,** use
  `python3 third_party/qt-mcp/tools/mcpcall.py <tool> '<json>'`. It finds
  this checkout's copy by itself (`qtmcp-run endpoint` shows where). Run
  `mcpcall.py describe` first to read every tool's description and
  arguments. Screenshots are saved as PNG files you can open.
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
   lines, `signal_watch` before acting to confirm a signal fired,
   `signal_trace` before acting (and `signal_trace_stop` after) to see
   everything that fired, `qml_binding` when a QML property stopped
   following its binding, and
   `state_snapshot` / `state_diff` to see everything an action changed.
   To watch something live, look at `qml_templates` for a saved window
   before writing a new one with `ui_open_qml`. When I ask for something
   reusable, save it with `qml_template_save`, with a description. If a
   template is refused as untrusted, show me the command the reply gives;
   don't run it yourself.
   `mouse_click` reports which objects received the press; read it. Wait
   with `wait_until` or `events_wait`, never with `sleep`.
4. Check layout changes yourself: `window_resize` to try other window sizes,
   `layout_overflow` to see what sticks out of a panel or window, and
   `state_snapshot` before an action and `state_diff` after it to see
   whether anything moved (changed `x`, `y`, `width` or `height`).
5. Say what you verified and how. If something could not be checked, say so,
   and say which tool was missing.

Each checkout (each git worktree) has its own socket and port, so agents in
other worktrees don't get in your way. `app_info` gives the `executable` you
are talking to: if it isn't in this checkout, stop and tell me.

If `qtmcp-run` reports that something else is already listening, it says
what. If it is this checkout's build, I am probably running it from my IDE,
perhaps in the debugger. Don't stop it; ask me. If tool calls time out, the application may be paused at a
breakpoint.
