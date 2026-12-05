#!/usr/bin/env python3
"""Makes a session for the website's session player from a SONDE_TRACE trace (design 0056).

    python3 tools/session.py TRACE.jsonl CAPTIONS.json OUT-DIR [--scrub PREFIX]...

Reads the trace's tool calls, each with its reply, in order, and writes OUT-DIR/session.json:
{"steps": [{"say", "call", "args", "reply", "image"}]}, with the screenshots copied beside
it. CAPTIONS.json maps a tool call's number (1 for the first) to what is said before it.
Each --scrub PREFIX is replaced by "..." wherever it appears, so a path on the machine that
ran the session, such as the home folder, isn't published. Uses only the standard library.
"""

import argparse
import json
import pathlib
import shutil
import sys


def reply_text(result):
    """What a client shows of a tools/call result: its text blocks, or its error."""
    texts = [b.get("text", "") for b in result.get("content", []) if b.get("type") == "text"]
    return "\n".join(texts).rstrip()


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("trace", type=pathlib.Path)
    parser.add_argument("captions", type=pathlib.Path)
    parser.add_argument("out", type=pathlib.Path)
    parser.add_argument("--scrub", action="append", default=[], help="text to replace by ...")
    args = parser.parse_args()

    captions = json.loads(args.captions.read_text(encoding="utf-8"))
    # Each reply answers the latest request before it with the same session and id: a client
    # may use an id again once it has its answer (the sonde command starts each call at 1).
    calls, waiting = [], {}
    for line in args.trace.read_text(encoding="utf-8").splitlines():
        entry = json.loads(line)
        message = entry["message"]
        key = (entry["session"], json.dumps(message.get("id")))
        if entry["kind"] == "request" and "id" in message:
            call = {"params": message.get("params", {}), "result": {}}
            if message.get("method") == "tools/call":
                calls.append(call)
            waiting[key] = call
        elif entry["kind"] == "reply" and key in waiting:
            waiting.pop(key)["result"] = message.get("result", {})

    args.out.mkdir(parents=True, exist_ok=True)
    steps = []
    for n, call in enumerate(calls, 1):
        params, result = call["params"], call["result"]
        step = {"call": params["name"], "args": params.get("arguments", {}), "reply": reply_text(result)}
        if str(n) in captions:
            step = {"say": captions[str(n)], **step}
        for block in result.get("content", []):
            if block.get("type") == "image" and "file" in block:
                source = args.trace.parent / block["file"]
                name = f"{n}{source.suffix}"
                shutil.copyfile(source, args.out / name)
                step["image"] = name
        steps.append(step)
    unused = sorted(set(captions) - {str(n) for n in range(1, len(calls) + 1)})
    if unused:
        sys.exit(f"session.py: captions for calls that aren't there: {', '.join(unused)}")

    text = json.dumps({"steps": steps}, indent=1, ensure_ascii=False)
    for prefix in args.scrub:
        text = text.replace(json.dumps(prefix)[1:-1], "...")
    (args.out / "session.json").write_text(text + "\n", encoding="utf-8")
    print(f"session.py: {len(steps)} steps, {sum('image' in s for s in steps)} images, in {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
