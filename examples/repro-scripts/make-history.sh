#!/bin/sh
# Makes a throwaway git repository of a small order form, over seven commits, one of
# which breaks "Place order": something for repro.js to bisect (design 0035).
#
#   examples/repro-scripts/make-history.sh [DIR]
#
# DIR (default: a new temporary directory) must not be a git repository yet. The
# commits come from history/*.patch, with fixed authors and dates, so their hashes are
# the same everywhere. Each builds against an installed Sonde: set CMAKE_PREFIX_PATH to
# its prefix (and Qt's) before `sonde start` or `sonde run`.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
dir=${1:-$(mktemp -d "${TMPDIR:-/tmp}/acme-orders-history.XXXXXX")}
mkdir -p "$dir"
cd "$dir"
if [ -e .git ]; then
    echo "make-history.sh: $dir is a git repository already" >&2
    exit 1
fi

git init -q -b main
GIT_COMMITTER_NAME="Acme Developer" GIT_COMMITTER_EMAIL="dev@acme.example" \
    git -c commit.gpgsign=false -c core.autocrlf=false \
    am -q --committer-date-is-author-date "$here"/history/*.patch
git log --oneline
echo "$dir"
