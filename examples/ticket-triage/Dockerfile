# A disposable container for the ticket-triage agent (examples/ticket-triage/README.md).
#
# The agent reads tickets that outsiders wrote, then edits, builds and runs code
# with no one approving each step. A ticket can carry instructions aimed at the
# agent (prompt injection), so the agent gets nothing here worth stealing or
# breaking: a copy of the application's source, Sonde, and Claude Code. The only
# things that leave are the ticket store (a mounted directory) and its network
# traffic. Start a new container for each batch, and throw it away after.
#
#   docker build -f examples/ticket-triage/Dockerfile -t sonde-ticket-triage .
#   mkdir -p triage-store
#   docker run --rm -e ANTHROPIC_API_KEY -v "$PWD/triage-store:/tickets" \
#       --label sonde.app=chores sonde-ticket-triage --once

FROM debian:trixie

RUN apt-get update && apt-get install -y --no-install-recommends \
        cmake ninja-build g++ git ca-certificates python3 nodejs npm \
        qt6-base-dev fontconfig fonts-dejavu-core \
    && rm -rf /var/lib/apt/lists/*

# Claude Code, which triage.py runs as `claude -p`.
ARG CLAUDE_CODE_VERSION=latest
RUN npm install -g "@anthropic-ai/claude-code@${CLAUDE_CODE_VERSION}" && npm cache clean --force

# An ordinary user: Sonde's local socket only accepts the application's own user.
RUN useradd --create-home --uid 1000 app && mkdir /tickets && chown app:app /tickets
USER app
WORKDIR /home/app

# Sonde, installed as an application would use it: the libraries, sonde and sonde-bridge.
COPY --chown=app:app . /home/app/sonde-src
RUN cmake -S sonde-src -B sonde-build -G Ninja -DCMAKE_BUILD_TYPE=Debug \
        -DSONDE_BUILD_EXAMPLES=OFF -DSONDE_BUILD_TESTS=OFF -DSONDE_BUILD_QUICK=OFF \
        -DCMAKE_INSTALL_PREFIX=/home/app/sonde \
    && cmake --build sonde-build && cmake --install sonde-build \
    && mkdir -p triage \
    && cp -R sonde-src/examples/ticket-triage/agent sonde-src/examples/ticket-triage/tickets triage/ \
    && cp -R sonde-src/examples/ticket-triage/app chores \
    && rm -rf sonde-src sonde-build

ENV LANG=C.UTF-8 \
    PATH="/home/app/sonde/bin:${PATH}" \
    CMAKE_PREFIX_PATH=/home/app/sonde \
    QT_QPA_PLATFORM=offscreen

# The application's repository, as the agent finds it: one commit, nothing else.
RUN git config --global user.name "Triage agent" \
    && git config --global user.email "triage-agent@example.invalid" \
    && git -C chores init -q -b main && git -C chores add -A && git -C chores commit -qm "Chores" \
    && cmake -S chores -B chores/build -G Ninja && cmake --build chores/build

VOLUME /tickets
ENTRYPOINT ["python3", "/home/app/triage/agent/triage.py", \
            "--repo", "/home/app/chores", "--store", "/tickets"]
