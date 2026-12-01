# Notebook: an automation interface for a release build

A small note-taking application that lets AI assistants use it over MCP, done
the way [release.md](../../notes/guide/release.md) says a shipped application
should. Copy from it. The other examples show Sonde in debug builds, with the
built-in tools that let an agent do anything the application can; this one
has none of that.

| What release.md asks | Where it is |
|----------------------|-------------|
| Link `Sonde::Core` only, no built-in tools, no `listenFromEnvironment()` | [CMakeLists.txt](CMakeLists.txt), [automation.cpp](automation.cpp) |
| A few narrow tools that go through the application's own code | `note_list`, `note_read`, `note_append`, `note_delete` in [automation.cpp](automation.cpp), through [NotesStore](notesstore.h)'s undo stack |
| Check arguments in the handler, not only in the schema | `note_append`'s length checks |
| Confirm what destroys data | `note_delete` is asynchronous and waits for the user's answer |
| Off by default, turned on by the user | Settings > Let AI Assistants Use This Notebook, remembered with `QSettings` ([main.cpp](main.cpp)) |
| Visible while on | The status bar, and Settings > Connected Assistants..., with Disconnect |
| Ask before a client gets in | `setSessionApproval()` in [automation.cpp](automation.cpp), and the dialog in [main.cpp](main.cpp) (design [0033](../../notes/design/0033-approving-clients.md)) |
| A local socket only this user can open | `listenLocal()`, which restricts the socket to its user |
| Limits chosen for the API | `limits()` in [automation.cpp](automation.cpp) |
| Tests | [tests/notebook/test_notebook.cpp](../../tests/notebook/test_notebook.cpp): refused clients, declined and agreed deletions, undo, disconnecting |

## How it is split

- **`notebook-core`** ([notesstore.h](notesstore.h), [automation.h](automation.h)):
  the notes and the automation interface, without the window. Whatever asks
  the user is an `Asker`: dialogs in the application, a script in the tests.
- **`notebook`** ([main.cpp](main.cpp)): the window, the setting, the status
  bar, and the dialogs.

## Trying it

Build it with Sonde (it is built with the other examples), run
`build/examples/notebook/notebook`, and turn the interface on in the Settings
menu. The status bar's tooltip names the socket. Point an MCP client at it,
for example Claude Code through `sonde-bridge`:

```bash
claude mcp add notebook -- build/tools/bridge/sonde-bridge notebook-$USER
```

When the assistant connects, Notebook asks whether to let it in, and says
which program it runs in. Ask the assistant to add to a note, then use
Edit > Undo; ask it to delete one, and Notebook asks you first.
