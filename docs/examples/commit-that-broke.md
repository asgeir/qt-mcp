# Walkthrough: the commit that broke Place order

A bug report becomes a script that checks itself, and `git bisect` uses it to
find the commit that brought the bug in, with no one at the keyboard. No AI
in this one: a person, a text editor and `sonde`.

**What it demonstrates:**

- writing a repro script from a bug report, in JavaScript, run by
  `sonde run` (design [0035](../design/0035-repro-scripts.md));
- a check that fails the script, told apart from a script that couldn't run;
- `git bisect run` building and testing each commit, and naming the one that
  broke it;
- keeping the script as the bug's regression test.

**Who it's for:** anyone who fixes bugs in a Qt application and has wished a
bug report would just run. You need Sonde built and installed
(`cmake --install build --prefix ~/sonde-install`), with the install's `bin`
directory on your `PATH`, so that `sonde` runs the installed command. You
also need git, and about ten minutes.

All outputs below are real. Process ids, ports, instance keys and timings
will be different when you run it.

## The report

> "Since the coupon feature went in, customers say 'Place order' sometimes
> does nothing. Clicking does nothing, but Ctrl+Return works." (ticket 412)

It is the bug of [The button that stopped working](invisible-overlay.md),
which finds *why* with Sonde's tools. Here the question is *when*: which
commit did it.

## The script

[examples/repro-scripts/repro.js](../../examples/repro-scripts/repro.js) is
the report, as steps:

```js
// Build and start the application, and wait until Sonde listens. It is stopped when
// the script ends, whatever happens.
start();

// The steps from the ticket.
input_text({ object: "#couponEdit", text: "SAVE10" });
input_click({ object: "#applyCoupon" });
input_click({ object: "#placeOrder" });

// The check. The application logs each order it places; sinceSequence 0 looks at
// everything since it started, not only what comes after this line.
check(event_wait({ contains: "Order placed", sinceSequence: 0, timeoutMs: 2000 }),
      "clicking Place order places the order");
```

Each of Sonde's tools is a function of the same name, taking the arguments
`sonde describe TOOL` lists, as an object. `check()` fails the script when a
wait's condition wasn't met. `start()` does what `sonde start` does, from the
project's `.sonde/config.json`.

The objects are named by their `objectName` (`#couponEdit`), which
`sonde object_tree` shows; the log line is one the application writes anyway.
Neither needs a screen: the configuration runs the application offscreen.

Next to the script, `sonde.d.ts` declares every tool, with its arguments and
description, and `jsconfig.json` points an editor at it. Open the folder in
VS Code, CLion or Qt Creator, and typing `input_cl` completes to
`input_click`, with its arguments; a misspelt one is underlined:

```
Object literal may only specify known properties, but 'objet' does not exist
in type 'InputClickArgs'. Did you mean to write 'object'?
```

`sonde types > sonde.d.ts` writes it, from the running application's tools,
its own included.

## Run it

From `examples/repro-scripts`, whose `.sonde/config.json` builds this
checkout's acme-orders:

```
$ sonde run repro.js
built in 2.2 s
started pid 20508
ready: local socket acme-orders-joke-idea-mammal, http://127.0.0.1:29277/mcp
sonde run: repro.js: check failed: clicking Place order places the order: Timed out after 2000 ms; no matching events. lastSequence=3
    at <eval> (repro.js:24:7)
$ echo $?
4
```

Exit status 4: the script ran every step, and the check failed. The bug is
there, and the script can tell.

Is the check itself right? The report says Ctrl+Return still works. In a
copy of the script, `shortcut.js`, put this line in place of the last click:

```js
input_keys({ keys: "Ctrl+Return" });
```

```
$ sonde run shortcut.js
built in 1.3 s
started pid 20744
ready: local socket acme-orders-joke-idea-mammal, http://127.0.0.1:29277/mcp
$ echo $?
0
```

The same check passes when the order is placed. So it tells the two apart.

## Find the commit

[make-history.sh](../../examples/repro-scripts/make-history.sh) makes a
throwaway repository of the form, over seven commits, the way a real project
grew:

```
$ examples/repro-scripts/make-history.sh ~/acme-history
51bf6ec Show the total in bold
55b5e94 Say Ready in the status bar when the form opens
4ef719e Explain Place order in a tooltip
100a086 Confirm an applied coupon with a message over the form
68345ef Add coupons: SAVE10 takes 10% off
14279ff Place an order with Ctrl+Return too
f48bcc5 Order form: quantity, total and Place order
```

Its `.sonde/config.json` builds with CMake against the installed Sonde, so
tell CMake where that is:

```bash
cd ~/acme-history
export CMAKE_PREFIX_PATH=~/sonde-install
```

The newest commit is bad. The report says the bug came after coupons, so
take the coupon commit, `68345ef`, as good. (If you aren't sure, check out
that commit and run the script there first.) So:

```
$ git bisect start HEAD 68345ef
Bisecting: 1 revision left to test after this (roughly 1 step)
[4ef719e51a7268670aacc6dbc6143248e4cb1ef2] Explain Place order in a tooltip
$ git bisect run sonde run --bisect /path/to/repro.js
running 'sonde' 'run' '--bisect' 'repro.js'
built in 1.3 s
started pid 20584
ready: local socket acme-orders-joke-idea-mammal, http://127.0.0.1:29277/mcp
sonde run: repro.js: check failed: clicking Place order places the order: Timed out after 2000 ms; no matching events. lastSequence=3
    at <eval> (repro.js:24:7)
Bisecting: 0 revisions left to test after this (roughly 0 steps)
[100a086bb2b94252f4e11b06fef731ddc6b9a16c] Confirm an applied coupon with a message over the form
running 'sonde' 'run' '--bisect' 'repro.js'
built in 1.3 s
started pid 20656
ready: local socket acme-orders-joke-idea-mammal, http://127.0.0.1:29277/mcp
sonde run: repro.js: check failed: clicking Place order places the order: Timed out after 2000 ms; no matching events. lastSequence=3
    at <eval> (repro.js:24:7)
100a086bb2b94252f4e11b06fef731ddc6b9a16c is the first bad commit
commit 100a086bb2b94252f4e11b06fef731ddc6b9a16c
Author: Acme Developer <dev@acme.example>
Date:   Thu Mar 12 16:22:00 2026 +0000

    Confirm an applied coupon with a message over the form

 main.cpp | 16 +++++++++++++++-
 1 file changed, 15 insertions(+), 1 deletion(-)
bisect found first bad commit
$ git bisect reset
```

For each commit, git checked it out, and `sonde run` built it, started it,
took the steps, checked, and stopped it. It took ten seconds.

`--bisect` makes `sonde run` answer as `git bisect run` expects: 0 when the
check passed, 1 when it failed, and 125, "can't test this one, skip it",
for anything else. Without it, a commit where the script couldn't do its
steps would be called bad. The first commit has no coupon field, for
instance:

```
$ git checkout -q f48bcc5
$ sonde run --bisect repro.js
built in 1.2 s
started pid 20813
ready: local socket acme-orders-joke-idea-mammal, http://127.0.0.1:29277/mcp
sonde run: repro.js: ToolError: input_text: No object matches '#couponEdit'
    at <eval> (repro.js:18:1)
$ echo $?
125
```

A step that can't be done throws, which ends the script with status 1; a
build that fails ends it with status 2. `--bisect` turns both into 125.

## What the commit did

```
$ git show 100a086
...
+        // A confirmation that floats over the form for a moment.
+        m_toast = new QLabel(central);
...
+        m_toast->setText(QStringLiteral("Coupon %1 applied!").arg(code));
+        m_toast->setGeometry(m_placeOrder->geometry().adjusted(-8, -8, 8, 8));
+        m_toast->raise();
+        m_toast->show();
+        QTimer::singleShot(1500, m_toast, [this] { m_toast->clear(); });
```

Fifteen lines, one of which is the bug. [The button that stopped
working](invisible-overlay.md) shows how Sonde's tools point at which one, in
the running application.

## Keep the script

Once the bug is fixed, the same script exits 0, and it stays that way only
while the bug stays fixed. Keep it with the project's tests, and run it in
CI. `sonde run` exits 0, or not, like any test:

```bash
sonde run tests/repro/ticket-412.js
```

A ticket can carry its script too. Whoever picks it up runs it first, and
knows at once whether the bug is still there on their build.

## What next

- [repro-scripts.md](../guide/repro-scripts.md) has everything a
  script can do: the helpers, what a call returns, and the exit statuses.
- [The button that stopped working](invisible-overlay.md) finds the cause of
  this bug, with Sonde's tools, step by step.
