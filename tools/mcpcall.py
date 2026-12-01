#!/usr/bin/env python3
"""mcpcall.py: the name before Sonde 0.5 of `sonde tools`, `sonde describe` and `sonde call`
(design 0028), kept until 0.6.

    mcpcall.py list              is  sonde tools
    mcpcall.py describe [TOOL]   is  sonde describe [TOOL]
    mcpcall.py TOOL ['JSON']     is  sonde call TOOL ['JSON']
    mcpcall.py reset             is  sonde session --reset

The options (--url, --token, --image) are the same, before the command.
"""

import os
import subprocess
import sys


def main():
    args = sys.argv[1:]
    options = []
    while len(args) >= 2 and args[0] in ("--url", "--token", "--image"):
        options += args[:2]
        args = args[2:]
    if not args:
        sys.exit(__doc__)
    command = {"list": ["tools"], "describe": ["describe"], "reset": ["session", "--reset"]}.get(args[0])
    sonde_args = [*command, *args[1:]] if command else ["call", *args]
    print(f"note: mcpcall.py is now `sonde`; run `sonde {' '.join(sonde_args[:2])}` instead (the old name "
          "works until Sonde 0.6)", file=sys.stderr)
    full = [sys.executable, os.path.join(os.path.dirname(os.path.realpath(__file__)), "sonde"), *options,
            *sonde_args]
    if os.name == "posix":
        os.execv(full[0], full)
    sys.exit(subprocess.run(full).returncode)


if __name__ == "__main__":
    main()
