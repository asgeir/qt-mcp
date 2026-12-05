# 0055: Recording a bug in a QA build

| | |
|---|---|
| **Status** | Implemented |
| **Implemented in** | "Let testers record bugs in QA builds" (2026-12-05) |
| **Created** | 2026-12-05 |
| **Updated** | 2026-12-05 |
| **Related** | [0049](0049-show-me-recording-the-users-turn.md) (show me), [0048](0048-handing-control-between-user-and-agent.md) (the hand-over panel), [0035](0035-repro-scripts.md) (repro scripts and `sonde record`) |

## Summary

A tester who finds a bug in a QA build writes down the steps, and the
developer often can't reproduce them. This design lets the tester record
them instead, in the application, with no agent and no terminal: the
application offers "Record a bug", the hand-over panel says it is
recording, and "Stop and save" writes a repro script, with what the tester
says went wrong, the build it was found in, and a screenshot of how it
ended. A developer, or an agent such as the ticket-triage example, replays
it with `sonde run` against a debug build of the same version. A QA build
records, but doesn't listen: it has no remote control port.

## Motivation

**Bug reports lose the step that matters.** The same problem 0049 solves
for an agent and its user: which field had focus, the double-click, the
order of two clicks. A tester's report is where it costs most, because the
developer reads it days later, on another machine.

**Today it needs a debug build and a terminal.** `sonde record` runs in a
terminal, against an application whose server listens, from a project
checkout with `.sonde/config.json`. Testers have none of these. 0049's
panel records too, but only when an agent asks.

**The pieces exist.** The recorder works on what a person does (spontaneous
input), names objects as the tools do, leaves out passwords and the panel.
The panel exists for Qt Widgets and Qt Quick and says when it records. The
script writer exists, in the `sonde` command.

**Goals:**
- A tester records a bug in a QA build: start, do it, stop, and a script is
  saved, with what they say went wrong.
- The script replays with `sonde run` against a debug build of the same
  source.
- A QA build has no server listening: recording adds no remote control.
- The tester always knows they are being recorded, and nothing leaves
  their machine unless the application sends it.

**Non-goals:**
- Sending the recording anywhere: the application decides (attach it to
  its bug reporter, or leave it in a folder).
- Video or a screenshot of every step.
- Recording in builds for customers. The guide says why not, and what to
  weigh if an application does it anyway.

## Design

### What a QA build contains

The application links `Sonde::Gui` and its toolkit's integration
(`Sonde::Widgets` or `Sonde::Quick`), which the recorder needs to name
objects, creates a `Server` that **never listens**, and adds a bug
recorder. No tools are registered, so nothing could call one even if
something listened.

```cpp
#include <sonde/bugrecorder.h>        // Sonde::Gui
#include <sonde/logeventsource.h>
#include <sonde/widgetsintegration.h>

Sonde::Server sonde;                   // never listens in a QA build
sonde.addEventSource(new Sonde::LogEventSource);   // log lines in the script
Sonde::installWidgetsIntegration();
Sonde::BugRecorder bugs(sonde);

QAction *record = helpMenu->addAction(QObject::tr("Record a bug..."));
QObject::connect(record, &QAction::triggered, [&] { bugs.start(window.windowHandle()); });
```

### The tester's side

`start(window)` shows the hand-over panel in that window, in a recording
mode, and starts the recorder:

- The light is red with a white dot; the heading is "Recording a bug".
  Under it: "Your clicks, keys and typing are recorded. Passwords aren't.
  Nothing is sent anywhere."
- A field: "What went wrong?" The tester can type in it at any time; the
  panel's own input is never recorded (as since 0048).
- **Stop and save** stops the recorder and saves; the panel then says where
  the recording went, with "Show the folder", and closes when dismissed.
- **Discard** throws the recording away.

The panel can be moved to another corner and folded, as an agent's panel
can. The application can start and stop recording itself too
(`start()`, `stop()`, `discard()`), for a shortcut, a command-line option,
or a panel of its own.

### What is saved

A folder per recording, in a directory the application chooses (by
default `QStandardPaths::AppDataLocation` + `/bug-recordings`), named by the
time, such as `2026-12-05-1405`:

- **`repro.js`**, the script, as `sonde record` writes it, and with a
  header:

  ```js
  // Recorded in Acme Orders 2.4.1 (QA build) on 2026-12-05 14:05 by "Record a bug".
  // What went wrong: "The total stays at 0.00 after the coupon".
  // Qt 6.8.3, Sonde 1.8.0, macOS 15.2, screen 1512 x 982 at 2x; "Acme Orders" was 900 x 640.
  // Started from where the tester was, not from a fresh start: start() is left out.
  input_click({ object: "#couponEdit" });
  ...
  // TODO: check what should be true now. The application logged, after the last step:
  // check(event_wait({ contains: "coupon SAVE10 rejected", sinceSequence: 0, timeoutMs: 2000 }));
  ```

- **`end.png`**, a screenshot of the window as the recording stopped,
  without the panel, at logical resolution, at most 1024 pixels on the long
  edge.
- **`recording.json`**: the steps and the build information as data, for a
  bug reporter or a tool that reads them.

### What the application knows

The steps say what the tester did, not where they started: the exercise
file that was loaded, the simulation's time, the account, the server the
build talks to. The application knows, so the recorder asks it. A context
provider is called when recording starts, and again when it stops:

```cpp
bugs.setContextProvider([&](Sonde::BugRecorder::Moment when) {
    Sonde::BugContext context;
    context.values = {
        { "exercise", sim.exerciseName() },
        { "simulationTime", sim.time().toString(Qt::ISODateWithMs) },
    };
    if (when == Sonde::BugRecorder::Moment::Start)
        context.files = { sim.exercisePath() };    // copied into the recording's folder
    return context;
});
```

- **Values** go into the script's header, one line each, at the start and
  at the end, and into `recording.json` as `context.start` and
  `context.end`:

  ```js
  // At the start: exercise "Harbour approach 3", simulationTime "00:12:41.200".
  // At the end:   exercise "Harbour approach 3", simulationTime "00:14:02.950".
  ```

- **Files** are copied into the recording's folder, under `files/`, and
  the header names them, so the developer has the exercise file too.
- The provider runs on the GUI thread, before the first step and after the
  last, so what it reads is the state the steps start from and end in. If
  it fails or returns nothing, the recording goes on without it.

### Handing it to the application

`saved(path, recording)` is emitted with the folder and the data, so an
application with its own bug reporter attaches the files, or opens its
report form with them filled in. An application that sets
`setSaveHandler()` takes the recording instead of the folder being written,
and the panel says what the handler returns ("Attached to a new report").

### What is in Core, and what in Gui

Only recording a person's input needs windows. The rest is in
`Sonde::Core`, so a recorder of other steps can be added later on the same
base (see [Alternatives considered](#alternatives-considered)):

- **`Sonde::Core`** (`<sonde/reproscript.h>`):
  - the script writer, `Sonde::reproScript(recording, options)`, moved
    from the `sonde` command, which uses it; the two write the same lines
    for the same steps, and the header is the only difference;
  - the saved format: the folder, `repro.js`, `recording.json`, the header;
  - the context provider and `BugContext` (decision 8);
  - `BugRecording`, the base that saves a finished recording, calls the
    context provider and the save handler, and emits `saved()`.
- **`Sonde::Gui`** (`<sonde/bugrecorder.h>`): `BugRecorder`, a
  `BugRecording` that records a person's input with the recorder, shows the
  panel, and takes the end screenshot.

An application writes against `BugRecorder` as above; the split changes
nothing it calls.

### One recorder

It is the recorder `sonde record` and `app_handover "show"` use, one per
server; a recording started one way refuses the others, saying why. In a
debug build that also has the tools, "Record a bug" works too, and an
agent can then replay the script itself.

### Release guidance

release.md gets a section, **"Recording bugs in QA builds"**:

- A third build switch, for QA builds: `Sonde::Gui` and the integration,
  `BugRecorder`, no `listen...()`, no tools. The debug tools stay out, as in
  a release build.
- What a recording holds: everything typed except into password fields,
  window titles, object names and the texts the specs use, the log lines
  after the last step, and a screenshot. Treat a recording like a bug
  report with a screenshot: it may hold customer data a tester typed.
- It is written only when the tester presses "Stop and save", and only to
  the folder or the handler; Sonde never sends it.
- Not for builds that reach customers: they didn't agree to it, and the
  panel is the only notice. An application that does it anyway asks first,
  each time.

### What the agent reads

Nothing changes in the tool list or the server's instructions: a QA build
has no tools, and a debug build's agent replays the script with
`sonde run` as before.

### Guides

- release.md: the section above.
- repro-scripts.md: "Recordings from testers": what arrives, and replaying
  it (start the application in the same state, or add the steps that get
  there).
- extending.md or using.md: `BugRecorder` and its options.
- features.md and the changelog.

### Tests

- A form with a `BugRecorder` on a server that doesn't listen: `start()`
  shows the panel recording; a person's clicks and typing (spontaneous
  events) and the note are saved as `repro.js`, `end.png` and
  `recording.json`; the script's lines equal `sonde record`'s for the same
  steps.
- The server has no listening transport and no tools throughout.
- "Discard" writes nothing; `setSaveHandler()` gets the recording and no
  folder is written.
- A context provider is called at the start and at the stop; its values are
  in the header and in `recording.json`, and its files in `files/`.
- A recording refuses `sonde/recordStart` and `app_handover "show"`, and
  the other way round.
- The same in a Qt Quick window.

## Implementation notes

- **"No tools" is two tools.** Every `Server` registers `event_read` and
  `event_wait`, which read its own event buffer. A QA build has those and
  nothing else, and nothing listens, so nothing can call them; the test
  checks exactly that, and release.md says so.
- **One panel, two modes.** `HandoverState` has a bug mode, and gives the
  panel its heading, its note about recording, its field's prompt and its
  two buttons' texts; the buttons call `primary()` and `secondary()`. The
  Widgets and Quick panels draw those, so neither knows about modes. In the
  bug mode, `app_handover` is refused while a bug is recorded, and the
  acting tools are held as during the user's turn. "Discard" leaves the
  panel saying "Bug recording discarded", with "Close".
- **The recorder has an owner** (`sonde record`, `app_handover` "show", or
  a bug recorder), and each refuses the others with the reason. A QA build
  has no input tools, so `BugRecorder` installs the recorder on its own.
- **Log lines after the last step were missing** when recording stopped
  right after a step, before the event loop ran: `LogEventSource` queues
  each message on the main thread rather than record inside Qt's message
  handler. The recorder now delivers that source's queued calls when it
  stops, which only record into the buffer. It fixes `sonde record` and
  "show" too, where a stop sent at once could miss them.
- **The header** begins "Recorded in Acme Orders 2.4.1 on ... with Sonde's
  bug recorder.": Sonde can't tell a QA build from another, so it doesn't
  say "QA build".
- **The tester's note** is the panel's field, which in the bug mode asks
  "What went wrong?"; the panel's own input stays out of the steps, as
  since 0048.
- **Tests** share `tests/gui/person.h`, the person at the mouse and
  keyboard, with the recording tests.

## Decisions as proposed

1. **What a QA build contains.** Settled; see below.
2. **The API.** Settled, with a change; see below.
3. **How the tester starts and stops.** Settled; see below.
4. **Where the recording goes.** Settled; see below.
5. **What a recording holds.** Settled; see below.
6. **The script writer.** Settled; see below.
7. **Builds for customers.** Settled; see below.
8. **The application's own context.** Settled; see below. (Added
   2026-12-05, after the user's suggestion: the exercise file, the
   simulation's time stamp.)

The options, with the recommendation first:

1. **What a QA build contains:** a `Server` that never listens, with only
   a bug recorder: the recorder reads the server's event buffer for the
   log lines, and with no tools and no transport there is nothing to reach.
   *Alternatives:* a recorder that needs no `Server` (a second home for the
   event buffer, and two recorders to keep alike); or a QA build that also
   listens, so an agent can replay on the tester's machine (a remote
   control port in a build that leaves the developers' hands).
2. **The API:** a `BugRecorder` class in `Sonde::Gui`
   (`<sonde/bugrecorder.h>`): `start(window)`, `stop()`, `discard()`,
   `setDirectory()`, `setSaveHandler()`, `setContextProvider()` (decision 8),
   and `saved()`. *Alternative:*
   free functions on the server (`Sonde::recordBug(server, window)`: no
   object to hold options and connect to).
3. **How the tester starts and stops:** the application offers it (a menu
   item, a shortcut), and the hand-over panel, in a recording mode, shows
   it and has "Stop and save" and "Discard", with a field for what went
   wrong. *Alternatives:* no panel, the application's own UI only (every
   application builds the same thing, and the tester may not see that
   they are recorded); or a shortcut Sonde installs (Sonde would assume a
   key the application may use).
4. **Where the recording goes:** a folder per recording, in a directory
   the application chooses, with a signal and a save handler for its own
   bug reporter. *Alternatives:* a save dialog each time (a choice the
   tester doesn't need, and `QFileDialog` is Widgets only); or the
   clipboard (loses the screenshot).
5. **What a recording holds:** the script with a header (the build, the
   screen and window sizes, the tester's note), a screenshot of the end,
   and the data as JSON. *Alternatives:* the script alone (the developer
   asks which version and what went wrong, as now); or a screenshot of
   every step (bigger, and more of whatever was on screen).
6. **The script writer:** moved into the library, public, and used by
   `sonde record`. *Alternative:* a second copy in the library (two writers
   that drift; a script from a tester and one from `sonde record` would
   differ).
7. **Builds for customers:** release.md advises against it, and says what
   to do if an application does it anyway (ask each time, say what is
   recorded). *Alternative:* `BugRecorder` refuses in a build without a
   QA switch (Sonde can't tell a QA build from a release build, and the
   application decides what it ships).

8. **The application's own context:** a provider, called at the start and
   at the stop, that returns values (for the header and the JSON) and files
   (copied into the folder). *Alternatives:* called at the start only (the
   state the steps begin from; but the end, such as the simulation time
   when it went wrong, is often what the developer needs to find in a log);
   values set once with `setContext()` (stale by the time recording starts);
   or values only, no files (the developer then asks for the exercise file,
   as now).

## Decisions

All eight settled as recommended (2026-12-05); decision 2 with a change, below.

1. **What a QA build contains:** a `Server` that never listens, with only
   a bug recorder.
2. **The API:** a `BugRecorder` class in `Sonde::Gui`, settled with a
   change (2026-12-05): what isn't about windows (the script writer, the
   saved format, the context provider and saving) is in `Sonde::Core`, as a
   base `BugRecorder` builds on, so other recorders can be added later,
   such as one for applications without a GUI. The API an application
   calls is the same.
3. **How the tester starts and stops:** the application offers it; the
   panel, in a recording mode, has "Stop and save" and "Discard", and a
   field for what went wrong.
4. **Where the recording goes:** a folder per recording, in a directory
   the application chooses, with a signal and a save handler.
5. **What a recording holds:** the script with a header, a screenshot of
   the end, and the data as JSON.
6. **The script writer:** moved into the library (`Sonde::Core`), public,
   and used by `sonde record`.
7. **Builds for customers:** release.md advises against it, and says what
   to do if an application does it anyway.
8. **The application's own context:** a provider, called at the start and
   at the stop, that returns values and files.

## Alternatives considered

- **A recorder for applications without a GUI.** A command-line
  application or a service has no clicks or keys to record. What can be
  recorded there is the tool calls its server receives, its own tools or
  the built-in ones, which are already steps in the script's form and
  replay with `sonde run`. That records what a client did, not what a
  tester did, so it is left for a design of its own; the parts it would
  share are in `Sonde::Core` for it.

- **Recording video.** Shows everything, but can't be replayed or
  checked, and holds more of the screen than the steps need.
- **A separate recorder program.** It would see the application only
  from outside, through accessibility or screen pixels, and could name
  nothing the way the tools do.

## References

- The discussion that led to it (2026-12-04): "I'm thinking this could also
  be useful for QA builds", after 0049.
- [examples/ticket-triage](../../examples/ticket-triage/): an agent that
  reproduces bug tickets from their text; a recording attached to a ticket
  would give it the steps.
