#!/usr/bin/env python3
"""Builds Sonde with ThreadSanitizer and runs its tests, against a Qt built with it too
(design 0032).

    python3 tests/tsan/run.py [--image IMAGE] [--no-pull]

Runs tests/tsan/run-in-container.sh in the image (default ghcr.io/asgeir/sonde-tsan-qt:6.8.5)
with this checkout mounted: it builds build-tsan/, then runs the unit tests (each in both
threading modes) and the smoke test, also with SONDE_THREADED=1. Every process writes its
ThreadSanitizer reports to build-tsan-out/tsan.<pid>.

Exits with status 1 if a test failed or anything was reported. On GitHub Actions each report
also becomes an error annotation, naming its first frame in Sonde's code. Needs Docker, on a
host whose vm.mmap_rnd_bits is 28 or less (TSan can't map its memory around more; Docker's
seccomp profile stops it working around that itself).
"""

import argparse
import glob
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
IMAGE = "ghcr.io/asgeir/sonde-tsan-qt:6.8.5"


def summarise(path):
    """(kind, where) for each report in one of TSan's log files: the kind of report, and its
    first frame in Sonde's own code (else its first frame)."""
    reports, kind, frames = [], None, []

    def flush():
        if kind:
            ours = [f for f in frames if "/sonde/" in f and "/_deps/" not in f]
            where = (ours or frames or ["no stack"])[0]
            reports.append((kind, re.sub(r" \(BuildId: \w+\)", "", where).replace("/sonde/", "")))
    with open(path, errors="replace") as log:
        for line in log:
            warning = re.match(r"WARNING: ThreadSanitizer: (.*?)(?: \(pid=\d+\))?$", line.strip())
            if warning:
                flush()
                kind, frames = warning.group(1), []
            elif kind and re.match(r"\s+#\d+ ", line):
                frames.append(re.sub(r"^\s+#\d+ (0x[0-9a-f]+ )?", "", line.rstrip()))
    flush()
    return reports


def mmap_bits_ok():
    try:
        with open("/proc/sys/vm/mmap_rnd_bits") as f:
            return int(f.read()) <= 28
    except OSError:
        return True  # not Linux: Docker's own VM decides, and the container says if it fails


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--image", default=IMAGE)
    parser.add_argument("--no-pull", action="store_true", help="use the local image as it is")
    args = parser.parse_args()
    if not shutil.which("docker"):
        print("run.py: Docker is needed: the TSan build runs in its image (design 0032)")
        return 1
    if not mmap_bits_ok():
        print("run.py: vm.mmap_rnd_bits is above 28, so ThreadSanitizer can't start. Run:\n"
              "    sudo sysctl vm.mmap_rnd_bits=28")
        return 1
    if not args.no_pull and subprocess.run(["docker", "pull", "-q", args.image]).returncode != 0:
        return 1

    out = os.path.join(ROOT, "build-tsan-out")
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    user = [] if os.name == "nt" else ["--user", f"{os.getuid()}:{os.getgid()}"]
    status = subprocess.run(["docker", "run", "--rm", *user, "-v", f"{ROOT}:/sonde", "-v", f"{out}:/out",
                             "-e", "GITHUB_ACTIONS", args.image, "sh", "/sonde/tests/tsan/run-in-container.sh"]
                            ).returncode

    logs = sorted(glob.glob(os.path.join(out, "tsan.*")))
    reports = [(os.path.basename(log), *r) for log in logs for r in summarise(log)]
    for log, kind, where in reports:
        print(f"{log}: {kind}, at {where}")
        if os.environ.get("GITHUB_ACTIONS") == "true":
            print(f"::error title=ThreadSanitizer: {kind}::{where} (see {log} in the tsan-reports artifact)")
    if logs:
        print(f"\n{len(reports)} reports in {len(logs)} files, in {os.path.relpath(out, ROOT)}/")
    ok = status == 0 and not logs
    print("PASSED" if ok else "FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
