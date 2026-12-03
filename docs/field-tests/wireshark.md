# Field test: Sonde on Wireshark

Does Sonde help an AI coding agent find and fix bugs in a large Qt application it has
never seen? We tried it on Wireshark in December 2026. In short: on these bugs, no
faster and no better at finding the cause, but clearly better at checking a fix. The
bugs turned out too easy to answer the main question. This page says what we did, what
we saw, what Sonde should change, and what a better test would do.

The bugs' answers are left out, so that the test can be run again.

## What we did

- **The application.** Wireshark 4.6.10, the latest stable release, built from source on
  Debian 13 with Qt 6.8: a build of about 2,350 object files.
- **Two builds.** One with Sonde 1.3.0, installed as a package (no Sonde source), started
  in `main()` with the standard tools. One without Sonde, as released.
- **Four bugs**, each planted by its own agent session that had Sonde. Each agent picked a
  feature people use, established how it should behave, wrote a check script
  (`sonde run`), broke the feature with a small, plausible mistake, and wrote a loose bug
  report as a user would. The four kinds:
  1. **UI wiring:** a menu command that silently does nothing.
  2. **The packet list:** sorting by some columns gives the wrong order.
  3. **Layout:** a button drawn over another one.
  4. **State:** a command that works on screen, but whose effect comes undone after
     another action.
- **Eight fixer runs.** Each bug was given to two fresh agent sessions: one with the Sonde
  build, Sonde's README, `for-agents.md`, `tools.md` and `using.md`, and a `CLAUDE.md`
  made from [the agent-instructions template](../guide/agent-loop.md); one with the plain
  build and the same `CLAUDE.md` without the Sonde parts. Each got only the bug report.
  The two arms were interleaved.
- **Isolation.** The application and its build ran in a Docker container with no network.
  The agents ran on the host under Claude Code's sandbox, with no web access and reads
  outside their folder denied. A script audited every transcript afterwards for anything
  outside the run's folder and container.
- **Judging.** A rubric fixed before any run: outcome (root cause fixed, symptom patched,
  or not fixed), working minutes to the root cause and in total (builds left out), the
  route taken, Sonde tool use, and cost. Each run ended with the same interview. The runs
  were scored twice: by the session running the test, and independently by a fresh
  reviewer session that didn't see the first scoring. Where they disagreed, the transcript
  decided; the reviewer was right in each case.

All agents were Claude Opus 5.5 in Claude Code.

## What happened

Every run fixed the root cause. Every run found it by reading the source, in under a
minute, before it looked at the running application. The 60-minute time box was never
close: the longest run took under four minutes.

| Bug | Arm | Cause named (min) | Working min | Input tokens | How the fix was checked |
|---|---|---|---|---|---|
| 1 | without | 0.25 | 1.2 | 1.12 M | screenshots of row colour and status bar |
| 1 | Sonde | 0.25 | 1.2 | 1.08 M | which action the shortcut reached; the status bar's text read as a property |
| 2 | without | 0.37 | 2.6 | 2.40 M | about ten screenshots, paged through (one page never looked at) |
| 2 | Sonde | 0.47 | 2.0 | 2.39 M | all 155 rows read as text with `model_read`, before and after |
| 3 | without | 0.24 | 1.3 | 0.89 M | screenshots and a click at a pixel position |
| 3 | Sonde | 0.20 | 1.8 | 1.60 M | widget geometry from `object_inspect`; `input_click`'s report of who got the press |
| 4 | without | 0.24 | 2.0 | 1.64 M | screenshots |
| 4 | Sonde | 0.90 | 1.4 | 1.62 M | screenshots (Sonde can't read whether a tree row is expanded) |

Input tokens are per run, counting cached context each time it is read; every session
starts at about 75,000 tokens of harness context.

Differences of a few tenths of a minute are within the noise of one run, and of one
40–50 second build.

## What it shows

- **Sonde works in a big, real application** it wasn't written for, installed as a package.
  No Sonde run had a connection failure or a tool that didn't work. The check scripts the
  bug authors wrote with `sonde run` worked on the fixed builds.
- **It changes how an agent checks a fix,** from reading pixels to reading state: the
  status bar's text and the shortcut's route (bug 1), the model's rows (bug 2), widget
  geometry and click delivery (bug 3). The control agents, asked what they wished they
  could see in the running application, named these same things without being prompted:
  the widget tree with geometry, the focused widget, rows as text with the sort column,
  selecting a row by index instead of by pixel, which widget gets a click.
- **No Sonde agent read `docs/`.** All four said so, and the transcripts agree. The
  `CLAUDE.md` and the tools' own descriptions were enough. The descriptions and the
  server's instructions matter more than the guides for agents.

## What it doesn't show

- **Whether Sonde helps find a bug.** All eight runs found the cause from the source in
  seconds, so outcome and time can't separate the arms. The question is unanswered, not
  answered "no".
- **Anything about the tools meant for hard cases.** No run used `layout_explain`,
  `layout_overflow`, `window_resize`, `signal_watch`, `signal_trace_start`,
  `state_snapshot`/`state_diff` or `event_wait`. In bug 3, neither arm tried another
  window size, although the report said it happened at every size and the Sonde
  `CLAUDE.md` names the tools for it. In bug 4, both arms wrote the same wrong explanation
  into a code comment; `signal_watch` would have disproved it.

## Why the test couldn't answer the main question

1. **The bugs were too easy for the measures.** Each one broke a symmetry with code a few
   lines away, and each report's wording led a search straight to it.
2. **The model knows Wireshark's source.** One fixer said it recognised the pattern from
   upstream Wireshark. A planted one-line change to a famous open-source project tests
   recall of the original as much as debugging. Both bug-4 runs, in different arms, gave
   the same fix with the same wrong explanation, which points to the model's memory
   rather than anything either run observed.
3. **One run per cell, in an unbalanced order.** Three control runs came first, and the
   Sonde runs of bugs 1 and 2 came last.
4. **The arms differed in more than Sonde.** The Sonde `CLAUDE.md` is about three times
   longer and prescribes a way of checking ("check the result at the Qt level"). Some of
   the better checking may come from the instructions, not the tools. It also says to
   start with the source for a small bug in a widget the report names, which is what
   these bugs were.
5. **A fault in the test harness.** In three runs, a build chained straight after a
   scripted edit compiled nothing; one run tested an old binary because of it. We didn't
   find the cause.
6. **Isolation was weaker than planned.** The fixers were started from the session running
   the test, and the desktop app gave them context about that session: a shared notes
   folder, and the bug-author sessions by name, with a way to message them. Two fixers
   tried to use the notes folder; Claude Code's auto-mode check refused both. No run
   messaged another session or saw anything it shouldn't have, but the path existed.

## What Sonde should change

Found by the bug authors, the fixers and a look at Wireshark through Sonde before the runs.
Each is a normal change, through a design document where it touches the tools' interface.

- **`model_read` on a tree view has no expanded state per row.** Bug 4 couldn't be checked
  at the Qt level for want of it. Related: `object_invoke` can't call a method that takes
  a model index (`isExpanded`, `expand`).
- **`model_read` can't pick columns,** and on a flat model it reports `children` on every
  row. Checking one column of a 155-row list cost about 31,000 characters a read.
- **`object_inspect` has no property filter:** about 3,000 characters for one wanted
  property.
- **A bare class name can silently match a hidden object,** such as the find bar's line
  edit instead of the visible one.
- **Headers can't be targeted:** `model_locate` gives no header section, and
  `input_click` on a header names only the scroll area's viewport.
- **No way to find a widget by its visible text.** One fixer walked the status bar's tree to
  find the label showing a count.
- **`state_wait`'s `equals` invites an encoded value:** an agent passed a JSON-encoded empty
  string and got "not met" beside a value that looked empty. The description should say
  `equals` takes a plain value.
- **Screenshots dominate output size.** One uncropped `window_screenshot` was 140,000
  characters, against a few thousand for every other call in that run. Agents should be
  steered to crop to an object.
- From the look before the runs: `object_tree` on Wireshark is mostly `QAction`s;
  `state_diff` is noisy with timers' remaining time; a Return after `input_text` can go
  to a completer popup; `symbolize` misnames Qt frames without debug information; an
  application with no version set shows an empty `applicationVersion`; and an MCP client
  started before the application can't connect through `sonde bridge --docker`.

## Next time

- **Bugs the source doesn't give away:** state built up over several actions, timing,
  layout that depends on size or fonts, or a cause in a different place from the symptom.
  Better still, an application the model hasn't read.
- **More than one run per cell,** in a balanced order.
- **The same instructions in both arms** apart from the Sonde tools, so the tools are
  measured, not the advice.
- **Fixers started from a session that knows nothing about the test,** so their context
  can't point at the ground truth.
- **Fix the harness's build** before running, and score the agent's stated explanation as
  well as its code.
