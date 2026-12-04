# 0046: Feedback when asked

| | |
|---|---|
| **Status** | Implemented |
| **Implemented in** | "Add a feedback guide for when the user asks" (2026-12-04) |
| **Created** | 2026-12-04 |
| **Updated** | 2026-12-04 |
| **Related** | [Wireshark field test](../field-tests/wireshark.md), [tool-list test](../field-tests/tool-list.md) |

## Summary

An agent that has used Sonde on a real application knows things nobody else
does: which reply settled a question, which round was wasted, which tool it
wished for. This design adds a guide page of standard questions for a
usability report, and one sentence in the agent instructions template that
points to it **only when the user asks for feedback**. The agent never
offers, suggests or asks for feedback itself. The report goes to the user,
without the application's code, names or data unless the user agrees, and
the user decides whether to send it on.

## Motivation

**Unprompted reports are good, but rare and uneven.** A user asked an agent
for feedback after it debugged a Graphics View application with Sonde
(2026-12-04). Its report was useful because it was concrete: the reply that
settled "did the key reach the editor?", the three rounds spent guessing at
focus, the 25 KB `app_status` reply, the misleading error that turned out to
be a bug ("Find a widget in a graphics scene in its view's window",
2026-12-04). Follow-up questions made it more useful still: which frames it
actually used, which item fields it needed, what differed when the window
was inactive. Asked up front, those questions would have been answered in
the first report.

**The field tests ask the same kind of questions,** but only of runs we set
up ourselves. Reports from real applications show what the field tests
can't: Graphics View, applications run in containers, harnesses that fix
their MCP servers at startup.

**Agents must not pester their users.** A user runs an agent to get their
own work done. An instruction that makes agents offer feedback, end a task
with "would you like to send feedback on Sonde?", or remind the user of it,
would cost the user's attention and tokens for Sonde's benefit. Sonde
would be the cause of that, and it would be right to remove it from a
project for it. So everything here starts with the user.

**Goals:**
- When a user asks their agent for feedback on Sonde, the agent knows what
  to answer, in a shape that can be compared with other reports.
- Nothing in it makes an agent bring feedback up on its own.
- Nothing private leaves the user's hands without them choosing to send it.

**Non-goals:**
- Collecting reports automatically, or any telemetry.
- Feedback in the server's instructions, or in any tool's reply.

## Design

### The page: `docs/guide/feedback.md`

A short page addressed to the agent, starting with when it applies:

> Use this page only when your user asks you for feedback on Sonde. Don't
> offer it, suggest it or ask for it yourself, during a task or at its end.

Then the questions, each answered with what happened in this session, not
in general:

1. **What you were doing,** in two or three sentences: the task, the kind
   of application (Widgets, Quick, Graphics View, ...), and how you
   connected (MCP tools, `sonde` command, container).
2. **Verdict:** what Sonde let you observe that you would otherwise have
   guessed, and where you still had to guess.
3. **What helped most,** with the reply that helped, pasted or quoted.
4. **What hindered,** roughly in order of cost in rounds or tokens: a reply
   that misled you, a question no tool answered, a tool you wished for.
5. **Errors and large replies:** any error that seemed wrong and any reply
   much larger than what you used, with the call that gave it.
6. **Real use:** where the application behaved differently under Sonde
   than for a person at the screen (window activation, focus, hover,
   timing), and how you found out.
7. **Tools you didn't use,** and whether one of them would have helped.
8. **Setup:** platform, Qt version, Sonde version, build system, and what
   was awkward in adding or connecting Sonde.

Then what to leave out, and where the report goes:

> Leave out the application's source code, class and object names, file
> paths and data, unless your user agrees; describe them in general terms
> ("a custom item in a graphics scene"). Give the report to your user, as a
> file or in your reply. Don't post it, open an issue, or send it anywhere
> yourself: your user decides whether to send it, and where.

The page ends with where a user can send a report: the project's issues
on GitHub.

### The sentence in the template

`templates/agent-instructions.md` gets one sentence at its end:

> If I ask you for feedback on Sonde, answer the questions in
> <the published feedback.md>. Don't bring it up yourself.

It is conditional on the user's request and says so twice, in "if I ask"
and in "don't bring it up". It costs about 40 tokens in each session that
reads the project's `CLAUDE.md`. A user who doesn't want it deletes it, as
with any line in the template.

### For people

`using.md` gets a short paragraph: to send feedback, ask your agent for it
after a session where it used Sonde ("write feedback on Sonde, following
its feedback guide"), read the report, and send what you want to share.

### What stays

- The server's instructions and the tool replies don't mention feedback.
- for-agents.md says nothing new; it already points to the template.

## Implementation notes

- **The page's address for agents:** the template links to the raw Markdown
  on GitHub's master branch, as `llms.txt` does for its pages, so an agent
  reads it as text.
- **Also listed:** in the documentation index, and in `llms.txt` under
  "Optional", described as "only when your user asks you for feedback on
  Sonde".
- **For people:** `using.md` has a "Sending feedback" section, with the
  sentence to say to the agent.

## Decisions as proposed

1. **Where the questions live.** Settled; see below.
2. **How an agent finds the page.** Settled; see below.
3. **What the report leaves out, and where it goes.** Settled; see below.
4. **The questions.** Settled; see below.
5. **A GitHub issue form.** Settled; see below.

The options as proposed, with the recommendation first:

1. **Where the questions live:** a guide page of their own, linked from the
   template. *Alternatives:* the questions in the template itself (every
   session pays for about 300 tokens it almost never uses); the server's
   instructions (every session of every client pays, and it puts feedback
   in front of the agent where it might bring it up).
2. **How an agent finds the page:** one sentence in the template, which
   applies only when the user asks and tells the agent not to bring it up.
   *Alternative:* nothing in the template, and users tell the agent where
   the page is (no cost, nothing an agent could misread as an invitation,
   but an agent asked "send feedback on this tool" won't know the page
   exists).
3. **What the report leaves out, and where it goes:** no code, names, paths
   or data without the user's agreement; to the user only, never posted by
   the agent. *Alternative:* let the agent open a GitHub issue when the
   user asks (convenient, but it publishes under the user's account, and
   the user should read it first anyway).
4. **The questions:** the eight above, asked about this session.
   *Alternatives:* fewer, open questions ("what helped, what didn't"), which
   give uneven answers; or a long form, which agents fill with
   generalities.
5. **A GitHub issue form with the same questions:** not now. *Alternative:*
   add one, so reports that arrive have the same fields. Worth it once
   reports start arriving.

## Decisions

All five settled as recommended (2026-12-04).

1. **Where the questions live:** a guide page of their own, linked from the
   template.
2. **How an agent finds the page:** one sentence in the template, which
   applies only when the user asks and tells the agent not to bring it up.
3. **What the report leaves out, and where it goes:** no code, names, paths
   or data without the user's agreement; to the user only, never posted by
   the agent.
4. **The questions:** the eight above, asked about this session.
5. **A GitHub issue form:** not now.

## Alternatives considered

- **Ask for feedback at the end of a session.** Rejected: that is the
  pestering this design is there to prevent.
- **Telemetry.** Rejected: Sonde runs inside other people's applications,
  often on private code; it sends nothing anywhere on its own.

## References

- The Graphics View report and its follow-up answers (private, 2026-12-04).
