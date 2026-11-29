# Design documents

Why QtMcp is designed the way it is. Each document has a permanent number, a
status, and links to the documents it updates, or that update it. Once
implemented, it also records what changed while it was being implemented.
[0001](0001-design-documents.md) explains how they work, and when to write
one.

The [guides](../guide/using.md) describe how things work *now*. These
documents explain *why*, and keep the alternatives and the history. Before
changing a design, read its document, and write a new one that updates or
supersedes it.

| No. | Title | Status | Implemented in |
|-----|-------|--------|----------------|
| [0001](0001-design-documents.md) | Design documents | Active | |
| [0002](0002-core-server.md) | The core server | Implemented | 3b78a01 |
| [0003](0003-object-tree.md) | The object tree and object specs | Implemented | 3b78a01 |
| [0004](0004-gui-integrations-and-input.md) | GUI integrations, screenshots and input | Implemented | 3b78a01 |
| [0005](0005-events.md) | Events | Implemented | 3b78a01 |
| [0006](0006-containers.md) | Applications in containers | Implemented | 0c99e70 |
| [0007](0007-limits-hardening-fuzzing.md) | Limits, hardened parsing, fuzzing and release builds | Implemented | ab7bd2f |
| [0008](0008-input-delivery-reports.md) | Input delivery reports | Implemented | 6192054 |
| [0009](0009-signal-watches.md) | Signal watches | Implemented | 6192054 |
| [0010](0010-agent-loop.md) | The agent loop: qtmcp-run and bridge --reconnect | Implemented | 6192054 |
| [0011](0011-qml-windows.md) | Windows the agent writes in QML | Implemented | bb5b55f |
| [0012](0012-discoverable-actions.md) | Discoverable actions | Implemented | 1422a9e |
| [0013](0013-models-state-and-layout.md) | Models, waiting, state diffs, QML evaluation and layout | Implemented | 43c076a |
| [0014](0014-code-style-and-hooks.md) | Code style, git hooks and the development environment | Implemented | 27305c9, 652c24d |
| [0015](0015-threaded-transport.md) | Answering while the main thread is blocked | Accepted (phases 1 to 3 implemented) | |
| [0016](0016-main-thread-stack-samples.md) | Main-thread stack samples | Draft | |

"Implemented in" gives the main commit; each document lists its later
fixes. Documents 0002 to 0014 were written after the fact (see 0001).

To add one: take the next number, copy the header and sections described in
[0001](0001-design-documents.md), add a row here, and add the reverse links
to the documents yours updates or supersedes.
