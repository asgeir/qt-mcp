# Repro scripts: a bug report that runs

A repro script for [acme-orders](../acme-orders/)' bug: the steps
from the report, then a check, in JavaScript, run by `sonde run` (design
[0035](../../docs/design/0035-repro-scripts.md)). It exits 0 if the order
is placed and 4 if it isn't, so it works as a regression test, and with
`git bisect run` it finds the commit that brought the bug in. The
walkthrough [The commit that broke Place order](../../docs/examples/commit-that-broke.md)
does both, with real output. No AI in this one.

## What is in it

- **[repro.js](repro.js):** the script, commented line by line.
- **[stress.js](stress.js):** a stress test of the same form: 300 orders
  checked for freezes, warnings and rounds that get slower, or random
  actions from a seed, checked against the form's rules
  ([Stress-testing the UI](../../docs/guide/repro-scripts.md#stress-testing-the-ui)).
  `sonde run stress.js monkey 200 4` finds the bug at the ninth action.
- **[sonde.d.ts](sonde.d.ts) and [jsconfig.json](jsconfig.json):** what an
  editor completes and checks the script from. `sonde types` wrote
  `sonde.d.ts` from acme-orders' tools.
- **[.sonde/config.json](.sonde/config.json):** builds and runs this
  checkout's acme-orders, offscreen.
- **[make-history.sh](make-history.sh)** and [history/](history/): a
  throwaway git repository of a small order form, over seven commits, one of
  which brings the bug in. Something to bisect. The commits are
  `git format-patch` files, with fixed authors and dates, so the hashes are
  the same everywhere.

## Running it

After building Sonde (`cmake --build build`), from this folder:

```bash
../../build/sonde run repro.js; echo $?
```

It builds acme-orders, starts it, takes the steps, and prints why the check
failed; the exit status is 4. acme-orders keeps its bug on purpose, for the
walkthroughs, so this script fails here.

To bisect, make the history and run it there, against an installed Sonde
(`cmake --install build --prefix ~/sonde-install`, its `bin/` on your `PATH`):

```bash
./make-history.sh ~/acme-history
cd ~/acme-history
export CMAKE_PREFIX_PATH=~/sonde-install
git bisect start HEAD 68345ef
git bisect run sonde run --bisect /path/to/examples/repro-scripts/repro.js
git bisect reset
```

`make-history.sh` and the bisect need a Unix shell. `repro.js` runs
anywhere `sonde` does.
