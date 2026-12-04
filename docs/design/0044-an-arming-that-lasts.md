# 0044: An arming that lasts

| | |
|---|---|
| **Status** | Implemented |
| **Implemented in** | "Make an arming last until it runs out" (2026-12-04) |
| **Created** | 2026-12-04 |
| **Updated** | 2026-12-04 |
| **Updates** | [0016](0016-main-thread-stack-samples.md) (arming sampling for an expected stall) |

## Summary

`app_stall_arm` samples the main thread closely during the *next* stall
only. On a busy machine, and on Windows above all, the stall source's timer
is often a few tens of milliseconds late, and that counts as a stall: it
takes the arming before the agent's action does, and the freeze the agent
wanted is sampled at the default pace. This design makes an arming cover
every stall until it runs out, so nothing that happens between arming and
acting can take it.

## Motivation

**What happened.** On Windows CI, `ManySamplesWhileTheThreadAllocates`
armed with `thresholdMs` 20, let the event loop run for 250 ms, then blocked
for 1.5 s. One tick in those 250 ms came more than 20 ms late. The sampler
sampled it, the source reported it, and the arming ended with it. The
1.5 s block got one sample instead of about 140. With a 150 ms block put in
before the real one, the test fails the same way on macOS. The test now
arms again right before its block ("Arm the stack-sample tests right before
the block", 2026-12-04), but that only hides the problem from the test: it
no longer tests what `app_stall_arm` does.

**Agents meet it too.** The loop design 0016 gives an agent is: arm, act,
`event_wait` on `stalls`. Between the arming and the stall there are at
least two tool calls, a click, and whatever the application does in
reply. Any tick late by more than `thresholdMs` in that time takes the
arming:
- **Windows** timers are coarse (15.6 ms by default), and the tick is
  measured against 100 ms, so 20 to 40 ms late is ordinary under load.
- **Short stalls on the way** to the freeze: the click itself, a dialog
  opening, a layout, are all real stalls of 50 to 150 ms, above the
  default `thresholdMs` of 100, and each would take the arming.

The agent then reads a stall of one or two samples, of something that
isn't the freeze, and the freeze itself arrives with the default pace: a
sample at 300 ms, then one a second. Nothing tells it the arming was
spent.

**Goals:**
- An arming covers the freeze it was armed for, whatever comes first.
- The tool test can arm through the tool and block, with nothing to work
  around.

**Non-goals:**
- Changing how a stall is measured or sampled.
- Arming from C++ (left out by 0016, still left out).

## Design

### An arming covers every stall until it runs out

While armed, every stall of `thresholdMs` or more is sampled with the
arming's `intervalMs`, up to `maxSamples` for each stall, and reported (as
now, an armed stall below the source's threshold is reported too). The
arming ends after `forMs`, or when it is replaced by another call; a stall
no longer ends it. A stall in progress when the arming runs out keeps the
armed pace until it ends.

### A shorter default for `forMs`

`forMs` defaults to 10 s instead of 60 s (still at most 60 s): the freeze
an agent arms for follows its action within seconds, and for as long as an
arming lasts, every stall from 100 ms is reported and sampled ten times a
second. An agent waiting for something slower passes a longer `forMs`.

### What the agent reads

- The tool's description: "…sample its stack often, and from shorter
  stalls, during the stalls of the next few seconds."
- Its reply: "Armed: stalls of 100 ms or more in the next 10.0 s are
  sampled every 100 ms, up to 50 samples each. Act now, then event_wait on
  source 'stalls'."
- `forMs`'s schema text: "How long it lasts. Default 10000, at most 60000."
- tools.md's "A closer look at an expected freeze" says the same, and that
  short stalls on the way are reported too, so the agent looks for the
  longest.

### Tests

- `ArmingSamplesAStallBelowTheThreshold` arms through the tool again, and
  blocks, with no arming of its own.
- New: two stalls in one arming are both sampled at the armed pace.
- New: after `forMs`, stalls are sampled with the defaults again.
- `ManySamplesWhileTheThreadAllocates` keeps arming the sampler directly:
  it tests the sampler's pace, not the tool.

### Compatibility

The tool and its arguments stay. What changes: an arming no longer ends
with the first stall, and lasts 10 s by default. An agent that armed,
acted and waited gets the same stall, sampled as it asked, and possibly
short stalls before it. The changelog lists it under "Changed".

## Implementation notes

- **A stall that began while armed** keeps the arming's settings until it
  ends: the sampler compares the arming's end with when the stall's tick
  was due, not only with the time now. The reporting threshold does the
  same for the stall that just ended, so a stall that outlasts its arming
  is still reported.
- **Nothing ends an arming early** inside the sampler any more:
  `takeStall()` no longer clears it.
- **What the agent reads:** the title is "Sample stalls closely"; the
  description ends "for a few seconds" (shorter than proposed, to keep the
  tool list within its 22,800 bytes); `forMs` reads "How long. Default
  10000." `examples/repro-scripts/sonde.d.ts` was written again with
  `sonde types`.
- **The test of the race:** `AnArmingCoversEveryStallUntilItRunsOut` arms
  through the tool, then blocks twice and checks both blocks are sampled,
  then waits out `forMs` and checks a short block isn't reported. With an
  arming ended by its first stall, as before, it fails on the second block.

## Decisions as proposed

1. **What an arming covers.** Settled; see below.
2. **`forMs`'s default.** Settled; see below.
3. **Ending an arming early.** Settled; see below.
4. **Short stalls on the way.** Settled; see below.

The options as proposed, with the recommendation first:

1. **What an arming covers:** every stall until `forMs` runs out.
   *Alternatives:* the next stall of at least some floor above timer
   jitter, such as 50 ms (still taken by a real short stall on the way, such
   as the click's own); or the longest stall within `forMs`, sampled
   closely throughout and the rest dropped (the sampler can't know which
   stall will be the longest while sampling, so it would sample them all
   anyway, and only the report would differ).
2. **`forMs`'s default:** 10 s, at most 60 s as now. *Alternative:* keep
   60 s, which means a minute of every stall from 100 ms reported and
   closely sampled after each arming.
3. **Ending an arming early:** not offered; another call replaces it, and
   it runs out on its own. *Alternative:* `forMs: 0` ends it, one more rule
   in the schema for little use.
4. **Short stalls on the way:** reported, as every armed stall is now.
   *Alternative:* report a stall below the source's threshold only if it
   has a sample, which drops some of the noise but makes what is reported
   depend on the sampler thread's timing.

## Decisions

All four settled as recommended (2026-12-04).

1. **What an arming covers:** every stall until `forMs` runs out.
2. **`forMs`'s default:** 10 s, at most 60 s as now.
3. **Ending an arming early:** not offered; another call replaces it, and
   it runs out on its own.
4. **Short stalls on the way:** reported, as every armed stall is now.

## Alternatives considered

- **Fix the test only.** Done already as a stopgap, but it leaves agents
  with the same race, and the tool test testing less than its name says.
- **Measure stalls with a finer timer.** The tick is already a
  `Qt::PreciseTimer`; Windows' default resolution is the system's, and
  raising it with `timeBeginPeriod` changes the whole application's power
  use. And real short stalls on the way would still take the arming.

## References

- [0016](0016-main-thread-stack-samples.md), "Arming sampling for an
  expected stall".
- The CI failure: run 47322689340, Windows, 2026-12-04.
