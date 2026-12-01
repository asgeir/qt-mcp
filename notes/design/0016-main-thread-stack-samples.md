# 0016: Main-thread stack samples

| | |
|---|---|
| **Status** | Draft |
| **Created** | 2026-11-29 |
| **Updated** | 2026-11-29 |
| **Updates** | [0015](0015-threaded-transport.md) (takes over its phase 6) |
| **Related** | [0013](0013-models-state-and-layout.md) (the `stalls` source) |

## Summary

When the GUI thread is blocked, [0015](0015-threaded-transport.md) lets an
agent see *that* it is blocked, and for how long. This document is about
seeing *where*: a sample of the GUI thread's call stack, taken from the
worker thread and returned by `app_status`, or as part of a stall event.

This is a draft. It records the problem and the questions to answer before
there is a design.

## Motivation

"The main thread has been blocked for 4.2 s" tells an agent there is a
freeze. "It is in `QNetworkReply::waitForReadyRead` called from
`ExportDialog::accept`" tells it the cause. Today a developer finds that by
attaching a debugger and pausing the process. An agent can't do that, and
attaching a debugger to a debug build in a container, or on a remote
machine, isn't trivial for a person either.

Goals:
- the GUI thread's stack, as function names (or addresses where there are no
  symbols), taken while it is blocked;
- Linux and macOS, the platforms Sonde is developed and tested on (0015,
  "Decisions");
- safe: taking a sample must never crash or corrupt the application, even if
  that means giving no sample.

Non-goals (to be confirmed):
- a profiler (sampling the stack continuously);
- the stacks of other threads;
- symbolizing without debug information, or downloading symbols.

## Questions to answer before a design

1. **macOS: how to read the stack.** One option is to suspend the thread
   (`thread_suspend`), read its registers (`thread_get_state`) and walk its
   frame pointers, then resume it. Frame pointers are on by default for
   arm64 on Apple platforms, but not always in optimized x86_64 builds.
   What happens when the walk meets a frame without one?
2. **Linux: how to read the stack.** Send a signal to the GUI thread
   (`pthread_kill`), and in the handler record the stack with `backtrace()`
   or a frame-pointer walk, into a pre-allocated buffer. Only
   async-signal-safe calls are allowed there, and `backtrace()` isn't
   guaranteed to be one (its first call may allocate). Which signal is free
   in applications that use signals themselves?
3. **Symbols:** `dladdr()` gives exported names only. Does it need
   `libbacktrace`, `addr2line`-style DWARF reading or `atos`? Or should it
   return addresses and module offsets, and let the agent symbolize them with
   the build's tools? The agent may have the build directory.
4. **Demangling:** `abi::__cxa_demangle` allocates, so it has to run on the
   worker, after the sample is taken.
5. **When to sample:** on request only (`app_status`), or automatically
   when a stall passes a threshold? Automatic sampling every second of a
   long stall could also show whether the thread is stuck in one place or
   making progress.
6. **Risks:** suspending a thread that holds a lock the sampler then needs,
   such as the allocator's, deadlocks. The sampler mustn't allocate or take
   locks while the target is suspended. How to test that under ASan and TSan,
   which add their own locks and signals?
7. **Opt-in:** sending signals to, or suspending, the GUI thread is
   intrusive. Should it be a separate opt-in, beyond WorkerThread mode?

## References

- [0015](0015-threaded-transport.md): the worker thread, the heartbeat and
  `app_status` that this builds on.
