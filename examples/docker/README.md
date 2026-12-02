# Docker: Sonde in a development container

A [Dockerfile](Dockerfile) for a development container: Debian 13, with the
Qt 6.8 it packages, which is Sonde's minimum version. It builds Sonde, its
tests and the examples, runs the unit tests, and then starts
[acme-orders](../acme-orders/README.md) with the MCP server on a local socket.
An agent outside the container talks to it through `sonde-bridge`, run with
`docker exec`.

```bash
docker build -f examples/docker/Dockerfile -t sonde-dev .
docker run -d --name acme --label sonde.app=acme-orders sonde-dev
claude mcp add acme -- docker exec -i acme sonde-bridge --wait acme-orders-mcp
```

Build it from the repository root: it copies the whole checkout in.

[containers.md](../../notes/guide/containers.md) explains the rest. It covers
why the local socket works through `docker exec` and how to use your own
application's image instead. It also covers screenshots without a display,
and finding the container by its label.
