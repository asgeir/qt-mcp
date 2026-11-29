#!/usr/bin/env python3
"""A pretend sensor hub for the pump-monitor example.

    python3 examples/pump-monitor/hub.py [--port 9555]

Accepts one client at a time and sends it sensor packets, one JSON object per
line, in a repeating 10-second cycle:

    {"seq": 12, "ts": 1764400000123, "sensor": "pump-2", "value": 4.3}

"ts" is the time the hub sent the packet (milliseconds since the epoch), and
"seq" counts packets on the connection. A reading of more than 8.0 bar on
pump-2 is an alarm. Once a cycle the device behind the hub reports a short
pressure spike, and the hub forwards both readings (the spike and the
recovery) in the same write, as real gateways do when they batch messages.

Every packet sent is printed, so you can compare what was sent with what the
client shows.
"""

import argparse
import json
import socket
import time

# (offset in the cycle in seconds, [(sensor, value), ...]): readings sent together.
CYCLE = [
    (0.0, [("hub", 0)]),
    (1.0, [("pump-1", 5.2)]),
    (2.0, [("pump-2", 4.1)]),
    (4.0, [("pump-2", 9.6), ("pump-2", 4.3)]),  # a spike and its recovery, batched
    (6.0, [("pump-1", 5.4)]),
    (8.0, [("hub", 0)]),
]
CYCLE_SECONDS = 10.0


def serve(conn):
    seq = 0
    start = time.monotonic()
    cycle = 0
    while True:
        for offset, readings in CYCLE:
            delay = start + cycle * CYCLE_SECONDS + offset - time.monotonic()
            if delay > 0:
                time.sleep(delay)
            batch = b""
            for sensor, value in readings:
                seq += 1
                packet = {"seq": seq, "ts": int(time.time() * 1000), "sensor": sensor, "value": value}
                batch += json.dumps(packet).encode() + b"\n"
                print(f"sent #{seq} {sensor} {value}", flush=True)
            conn.sendall(batch)
        cycle += 1


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", type=int, default=9555)
    args = parser.parse_args()
    with socket.socket() as server:
        server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        server.bind(("127.0.0.1", args.port))
        server.listen(1)
        print(f"hub listening on 127.0.0.1:{args.port}", flush=True)
        while True:
            conn, _ = server.accept()
            print("client connected", flush=True)
            try:
                with conn:
                    serve(conn)
            except (BrokenPipeError, ConnectionResetError):
                print("client disconnected", flush=True)


if __name__ == "__main__":
    main()
