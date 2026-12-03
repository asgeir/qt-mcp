# Repro scripts: `sonde run`

A repro script is a bug report that runs: the steps, then a check. Written in
JavaScript, it is run by `sonde run`, against the application of the current
project, and exits 0 if the check passed and 4 if it failed (design
[0035](../design/0035-repro-scripts.md)). [The commit that broke Place
order](../examples/commit-that-broke.md) writes one and bisects with it.

`sonde run` finds the application the way `sonde start` does, from the
project's `.sonde/config.json` ([agent-loop.md, step
2](agent-loop.md#2-describe-the-application-to-sonde)); set that up first.

```js
// repro.js
start();
input_text({ object: "#couponEdit", text: "SAVE10" });
input_click({ object: "#applyCoupon" });
input_click({ object: "#placeOrder" });
check(event_wait({ contains: "Order placed", sinceSequence: 0, timeoutMs: 2000 }),
      "clicking Place order places the order");
```

```bash
sonde run repro.js                                # 0, or 4 if the check failed
git bisect run sonde run --bisect repro.js        # finds the commit that broke it
```

- **Each tool is a function** of the same name, taking its arguments as an
  object (what `sonde describe TOOL` lists) and returning its result: the
  tool's structured content, with `text` (what `sonde TOOL` prints) and
  `images` (the files its images were saved to). An application's own tools
  are there too. Each call returns when the tool has finished.
- **A tool that refuses throws** a `ToolError`, and so does one the
  application can't be reached for. A script may catch it; uncaught, it ends
  the script with exit status 1.
- **`check(value, message)`** fails the script, with exit status 4, if
  `value` is a result whose `met` is `false` (`state_wait` and `event_wait`
  that timed out), or is otherwise false. No `catch` stops it. It prints the
  message, the tool's answer, and the line.
- **Helpers:** `log(...)` prints a line on standard error; `sleep(ms)`
  waits, when nothing can be waited for; `args` is the script's own
  arguments (`sonde run repro.js SAVE10`); `start()`, `restart()` and
  `stop()` do what `sonde start`, `restart` and `stop` do. An application
  the script started is stopped when it ends, however it ends.
- **Nothing else:** no files, processes or network beyond the application.
  The shell or CI around `sonde run` does the rest.
- **Exit statuses:** 0 the script finished; 1 it threw; 2 a build failed;
  3 a usage or configuration error; 4 a check failed. With `--bisect`: 0, 1
  for a failed check, and 125, which `git bisect run` takes as "can't test
  this commit", for anything else.
- **In an editor:** `sonde types > sonde.d.ts` writes declarations of the
  running application's tools and the helpers. With it next to the scripts,
  and a `jsconfig.json` like the
  [example's](../../examples/repro-scripts/jsconfig.json), an editor with a
  TypeScript service completes tool names and arguments and shows their
  descriptions; `// @ts-check` at the top of a script checks it.

`sonde run` uses QuickJS ([quickjs-ng](https://github.com/quickjs-ng/quickjs)),
built into `sonde`. A build with `-DSONDE_BUILD_SCRIPTING=OFF` has no
`sonde run`.

On the command line, `sonde TOOL` exits with 4 too when a result says a
condition was not met, so a shell script can check with `state_wait` or
`event_wait`.
