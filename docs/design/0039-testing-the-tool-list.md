# 0039: Testing how well the tool list works

| | |
|---|---|
| **Status** | Implemented |
| **Implemented in** | "Build the tool-list test" (2026-12-03); "Adopt the short tool list" (2026-12-03) |
| **Created** | 2026-12-03 |
| **Updated** | 2026-12-03 |
| **Related** | [0027](0027-tool-names-and-token-cost.md) (names and the budget), [0040](0040-what-the-model-sees.md) (found by the first run), [0037](0037-reading-big-applications.md) (raised the budget, asked for this), [0029](0029-randomised-tests.md) (tests in containers) |

## Summary

Every session pays for Sonde's tool list: 38 tools, 29,357 bytes, about
7,300 tokens, sent with every request. Design 0037 raised its budget to
29,500 bytes, on the understanding that a test would show whether the list
earns its cost. This document proposes that test: small tasks on Sonde's
example applications, each with a known answer, given to fresh agents that
have **only Sonde's tools**, on several models and several versions of the
list, and scored automatically.

## Motivation

The maintainer's concerns, when the budget was raised (2026-12-03):
- the list goes with every request, so its size is a cost on every turn;
- a longer list may confuse less capable models;
- we don't know how many of the tools are really used.

What we know now:
- **Sizes** (compact JSON, from `test_catalogue`): from `window_list`'s
  310 bytes to `ui_open`'s 1,699. The ten largest are 41% of the list:
  `ui_open`, `model_read`, `input_drag`, `event_read`, `state_wait`,
  `event_wait`, `signal_trace_start`, `ui_template_save`, `input_click`,
  `layout_overflow`.
- **Use, in the Wireshark field test** (four runs with Sonde): 11 of the
  38 tools were called, 69 calls in all, mostly `input_click` (18),
  `window_screenshot` (12), `model_read` (10) and `object_tree` (8). But
  every run found its bug in the source first, so the tools were used to
  check fixes. That says little about whether an agent finds the right tool
  when the tools are all it has.

Nothing tells us yet whether a tool goes unused because no task needed it,
because the agent didn't find it, or because its description misled.

**Goals:**
- For each kind of question an agent asks Sonde, find out whether agents
  pick a tool that answers it, use it correctly, and get the answer.
- Compare models, including less capable ones, on the same tasks.
- Compare versions of the list, so a cut is made on evidence: shorter
  descriptions, or fewer tools.
- Repeatable: run again after a change to the list, or before a release.

**Non-goals:**
- Whether Sonde helps fix bugs. That is the field tests' question.
- Comparing Sonde with other tools.

## Design

### 1. Tasks with known answers

About a dozen tasks on the example applications (`acme-orders`,
`pump-monitor`, `parts-bin`, `ticket-triage`), each a question or an action
with an answer a script can check. Together they cover the tool groups:

| Kind | Example task (to be written against the real examples) | The tool that answers it | Checked by |
|---|---|---|---|
| What is shown | "How many sensors does the table list, and which reads highest?" | `model_read` | the answer's numbers |
| Find and act | "Apply the coupon SAVE10 and place the order." | `input_text`, `input_click` | the application's state afterwards |
| Why it looks wrong | "Why is the Notes label cut off?" | `layout_explain`, `layout_overflow` | the answer names the cause |
| What happened | "What did the application log when the order failed?" | `event_read` | the answer quotes the line |
| Waiting | "Start a reading and report the value once it settles." | `state_wait`, `event_wait` | the value |
| Signals | "Which signal fires when the pump stops?" | `signal_watch`, `signal_trace_start` | the signal's name |
| Menus | "Clear the history using the application's own command." | `action_list`, `object_invoke` | the state afterwards |
| Changes | "What changes when you tick 'Express'?" | `state_snapshot`, `state_diff` | the answer lists them |
| QML state | "What is the gauge's current value, and is it bound?" | `qml_eval`, `qml_binding` | the answer |
| A view of its own | "Show the pressure over time." | `ui_open` with an instrument | a window is open |

Some tasks use the examples' planted bugs, which stay as they are
(AGENTS.md). Each task has a prompt, a set-up, a check, and the route a
skilled user would take, kept beside it.

### 2. Agents with only Sonde's tools

Each run is a fresh, headless Claude Code session (`claude -p`):
- in an empty folder, with no source, no CLAUDE.md and no memory, so the
  tool list and the server's instructions are all it has;
- with Sonde as its only MCP server (`--strict-mcp-config`), through
  `sonde-bridge` to the application, and no built-in tools that run code
  or read files;
- with a turn limit, and its transcript kept (`--output-format
  stream-json`).

The application runs offscreen, on the host or in a container. Nothing
needs isolating from the agent: there is nothing to find but the tools.

### 3. What is measured, for each run

- **Outcome:** the check passed or not.
- **Route:** which tools were called, in order; whether the expected tool
  was among them; calls that failed with an argument error.
- **Cost:** turns, and input and output tokens, from the transcript.

### 4. Versions of the list to compare

A version is a build option or an environment variable that changes only
the catalogue, so the same build serves every version:
- **A, today's list.**
- **B, short descriptions:** each tool's description cut to its first
  sentence, and its arguments' to a few words, about half the size.
- **C, a core subset:** only the tools the tasks show are needed most,
  about 15, with the others available as a group to turn on.
- **D, Simplified Technical English** (decision 3): B's size, rewritten to
  ASD-STE100's writing rules. Only if B shows that wording matters.

### 5. The report

A table, task by model by version, of pass rate, tools used and tokens,
written to `docs/field-tests/tool-list.md` without the transcripts, and the
raw results kept in the private folder, as for the Wireshark test.

### 6. Acting on it

Rules fixed before the first run, so the result decides:
- A version that is smaller and passes as many tasks on every model is
  adopted, and the budget comes down to its size.
- A tool no task needed, on any model, is a candidate for a group that is
  off by default.
- A tool an agent should have used and didn't, or misused, gets its
  description rewritten, and that task is run again.

## Decisions as proposed

1. **Agents with only Sonde's tools,** as above. Recommendation: yes. The
   test is of the list, so the agent mustn't be able to answer from the
   source. The cost: it doesn't show how an agent chooses between Sonde and
   reading code. The field tests cover that.
2. **The models.** Recommendation: Opus 5.5, Sonnet 5.5 and Haiku 5.5.
   Haiku is the "less capable model" the concern is about, and an agent
   loop may well run on it.
3. **The versions.** Recommendation: A and B first, C only if A and B show
   tools nobody needs. B is cheap to build (a cut per description); C needs
   tool groups to be turned on by the client, which is a design question of
   its own.
4. **The scale, and whose account pays.** Recommendation: a pilot first,
   12 tasks x 3 models x version A x 1 run = 36 runs, to check the tasks and
   the harness; then 12 x 3 x 2 versions x 3 runs = 216. The runs use the
   Claude Code account signed in on this machine, as the field test did; at
   roughly 20,000 to 60,000 tokens a run, the full set is about 5 to 13
   million tokens, most of them cached tool list.
5. **Where it lives.** Recommendation: the tasks, checks and runner in the
   repository (`tests/tool-list/`), so the test can be run again by anyone;
   transcripts and raw results in the private folder. The runner is never
   part of `check.py` or CI: it costs tokens and needs a signed-in client.

## Implementation notes

The harness, in "Build the tool-list test" (2026-12-03):

- **`tests/tool-list/`** holds `tasks.py`, `run.py` and a README. Version B
  is `SONDE_SHORT_DESCRIPTIONS=1` in the application's environment, read by
  the server when it starts (`ServerPrivate::shortDescriptions`), and tested
  by `ShortDescriptions.VersionBOfTheListCutsEveryDescription`.
- **B is 27% smaller, not half.** The list is 29,357 bytes: tool
  descriptions 34%, argument descriptions 31%, and the rest names, titles,
  annotations and schema structure, which no change of wording touches. A
  first sentence per tool and a few words per argument (each cut before its
  first parenthesis, colon or semicolon) give 21,448 bytes.
- **13 tasks, not 12,** for 26 runs: the Chores application's open count
  was worth having beside the other twelve.
- **pump-monitor isn't used:** it needs its hub running, and its values
  depend on timing. The notebook has none of Sonde's standard tools.
- **No `--bare`:** it would skip CLAUDE.md files and memory, but it only
  accepts an API key, and the runs use the signed-in subscription. So the
  workspace is a folder with no CLAUDE.md above it. A user-level CLAUDE.md
  still loads; it is the same for A and B.
- **No turn limit:** this version of `claude` has no `--max-turns`, so a run
  has a time limit instead (`--timeout`, 600 s).
- **`--dry-run`** runs each task's known route instead of a model, and first
  checks that the task's check fails when nothing was done. All 26 passed.
- **Found while writing the routes:** `input_click` on the widgets demo's
  Shout check box, given only the object, clicks the middle of the widget.
  That is past the end of its label, where `QCheckBox` ignores a click, so
  the box stays unticked. The delivery report shows it (the press is passed
  on to the parent), but an agent may not read it that way. The `greet`
  task's route clicks near the box's left edge; whether agents fall into
  this is one thing the runs will show. They did, both of them, so
  "Click a check box's box and label, not its centre" (2026-12-03) fixed it,
  and the route clicks by object again.

- **The runs** (2026-12-03), reported in
  [docs/field-tests/tool-list.md](../field-tests/tool-list.md). The first found
  that Claude Code shows the model a result's structured content, not its text,
  which hid half of many tools' answers: design
  [0040](0040-what-the-model-sees.md) fixed it. The second, after 0040: A passed
  12 of 13 tasks, B all 13, with 10% fewer tokens.
- **B adopted,** by the first rule of "Acting on it". Not as
  `SONDE_SHORT_DESCRIPTIONS` at publish time, which cut every tool, an
  application's own included, and which `sonde describe` would have shown too:
  Sonde's own descriptions are rewritten in the source to B's text, checked
  against the list B published. Four sentences B cut are kept (decision 6).
  The switch is gone (decision 7), and the budget is 22,000 bytes, from
  29,500. The list is 21,785 bytes. In "Adopt the short tool list"
  (2026-12-03).
- **No Opus or Sonnet runs:** B failed nothing; A's one failure, a misread
  table, B read correctly.

## Decisions

Settled one at a time, in the order above, on 2026-12-03.

1. **Only Sonde's tools:** accepted. The question is whether the list is
   bloated and whether it explains itself well enough; access to the code
   would only add a confounding factor (2026-12-03).
2. **The models:** Opus 5.5, Sonnet 5.5 and Haiku 5.5 (2026-12-03).
3. **The versions:** A and B first. C only if A and B show tools no task
   needs. And a fourth, conditional one, raised by the maintainer:
   **D, a rewrite in the style of ASD-STE100** (Simplified Technical
   English), at about B's size: short sentences, one instruction each,
   active voice, one meaning per word, and Sonde's terms (object spec, cell,
   binding, delivery report) used consistently, as the project's technical
   words. D runs only if B shows that wording matters, such as B failing
   on Haiku where A passes; it asks whether clearer text at B's size gets
   the passes back. B stays a mechanical cut, so that length and style are
   not changed at once (2026-12-03).
4. **The scale:** small, for a hobby project's budget and the maintainer's
   time. The plan above (a 36-run pilot, then 216 runs on three models) was
   about 5 to 13 million tokens, and each run's workspace might have needed
   trusting by hand. Instead: **12 tasks x Haiku 5.5 x versions A and B x
   1 run = 24 runs**, under a million tokens, mostly the cached tool list.
   No separate pilot: the first runs show a broken task or harness, which
   is fixed before going on. Opus or Sonnet run only the tasks Haiku fails,
   to tell a weak description from a weak model. With one run per cell, only
   clear patterns are acted on: a tool never found, a description misread
   every time, or B doing as well as A throughout. Every run uses the same
   empty folder, trusted once, and the account signed in on this machine.
   This changes decision 2: Haiku is the model tested; Opus and Sonnet only
   explain its failures (2026-12-03).
5. **Where it lives:** the tasks, their checks, the skilled routes and the
   runner in the repository, `tests/tool-list/`; transcripts and raw
   results in the maintainer's private folder; a short report in
   `docs/field-tests/tool-list.md`. Never part of `check.py` or CI: it runs
   only when someone starts it by hand (2026-12-03).

6. **Keep four sentences B cut:** `action_list`'s "read the text before
   triggering anything that deletes, quits or overwrites", `ui_template_save`'s
   "trusted in this checkout only" and "save when the user asks for something
   reusable", and when to use `app_status`. They are rules, not detail, and no
   task tested them; about 300 bytes (2026-12-03).
7. **Remove `SONDE_SHORT_DESCRIPTIONS`:** it was never released, and it cut
   applications' tools too. A future variant of the list gets a switch of its
   own (2026-12-03).

## Alternatives considered

- **Asking a model to review the descriptions.** Cheap, but it measures
  what a model thinks of a text, not what an agent does with it.
- **Counting tool use in real sessions.** The honest measure, but there are
  few, and they don't show what an agent failed to find.
- **The Messages API with an API key.** It would allow exact control and
  token accounting, but the maintainer doesn't use a personal key on this
  machine, and Claude Code is the client Sonde is mostly used with.

## References

- `tests/gui/test_catalogue.cpp` (sizes, the budget)
- [docs/field-tests/wireshark.md](../field-tests/wireshark.md)
- [tools.md](../guide/tools.md), "Groups, and what they cost"
