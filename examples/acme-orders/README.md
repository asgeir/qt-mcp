# Acme Orders: a bug to find

An order form with a bug planted on purpose. It is the application in the
walkthrough [The button that stopped working](../../notes/examples/invisible-overlay.md).

> "Since the coupon feature went in, customers say 'Place order' sometimes
> does nothing. Clicking does nothing, but Ctrl+Return works."

The bug is hard to find by reading the code or looking at the screen. It is
easy to find by asking the running application what is there. The walkthrough
shows how, step by step, with real tool output.

**Try it yourself first?** Run it, connect an agent or `sonde`, and hunt
for the cause before you read the walkthrough. Don't read [main.cpp](main.cpp)
first: it gives the answer away. Don't fix the bug in the repository either;
the walkthrough needs it.

## Running it

```bash
SONDE_HTTP=8799 build/examples/acme-orders/acme-orders
```

Add `QT_QPA_PLATFORM=offscreen` in front to keep the window off the screen;
everything still works, screenshots included. Then connect a client:

```bash
claude mcp add --transport http acme http://127.0.0.1:8799/mcp
```

Give the agent the report above and ask it to find the cause. Or use
`sonde` yourself, as the walkthrough does:

```bash
export SONDE_URL=http://127.0.0.1:8799/mcp
build/sonde tools
```

[containers.md](../../notes/guide/containers.md) runs the same application
in a container, from [the docker example](../docker/README.md).
