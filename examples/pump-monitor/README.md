# Pump Monitor: a timing bug to find

A sensor dashboard with a bug planted on purpose, and a pretend sensor hub
([hub.py](hub.py)) that feeds it. It is the application in the walkthrough
[The alarm that wouldn't clear](../../notes/examples/packet-lag.md).

> "The *Pump 2 pressure high* alarm on the monitor sometimes stays red after
> the pressure is back to normal. It seems worse when the monitor has been
> running for a while. Restarting it helps, for a bit."

A screenshot can't show this bug, and it is hard to reproduce on demand. In
the walkthrough, the agent finds it by drawing its own chart of the live data
inside the running application, with `ui_open`.

**Try it yourself first?** Start both programs, connect an agent or
`sonde`, and hunt for the cause before you read the walkthrough. Don't read
[main.cpp](main.cpp) first: it gives the answer away. Don't fix the bug in
the repository either; the walkthrough needs it.

## Running it

Start the hub. It sends a 10-second cycle of readings over TCP, one JSON
object per line, and prints every packet it sends:

```bash
python3 examples/pump-monitor/hub.py > hub.log &
```

Then the monitor. The folder has a [.sonde/config.json](.sonde/config.json),
so `sonde` can build and start it, and restart it after a change
([agent-loop.md](../../notes/guide/agent-loop.md)):

```bash
cd examples/pump-monitor && ../../build/sonde start && cd ../..
```

It listens on the local socket `pump-monitor-mcp` and on
`http://127.0.0.1:8799/mcp`. Or start it by hand:

```bash
SONDE_HTTP=8799 build/examples/pump-monitor/pump-monitor
```

Leave it running for a minute or two: the bug gets worse over time. Then give
an agent the report above, or follow the walkthrough with `sonde`.

The monitor links `Sonde::Quick` as well as `Sonde::Widgets`, so that
`ui_open` works in a widgets application ([CMakeLists.txt](CMakeLists.txt)).
