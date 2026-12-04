# 0045: Smaller screenshots by default

| | |
|---|---|
| **Status** | Implemented |
| **Implemented in** | "Make screenshots smaller by default" (2026-12-04) |
| **Created** | 2026-12-04 |
| **Updated** | 2026-12-04 |
| **Related** | [0027](0027-tool-names-and-token-cost.md) (token cost), [0039](0039-testing-the-tool-list.md) (the tool-list budget), [Wireshark field test](../field-tests/wireshark.md) |

## Summary

`window_screenshot` scales an image down only when its longest edge is over
1568 pixels. That is the most an image can cost a model, so the default saves
nothing, and agents rarely ask for less. This design makes the default 1024
pixels, and has the reply say how to get more detail when the image was
scaled down. An agent that takes the default pays about half as much for a
large window. An agent that needs detail asks for it, in one call.

## Motivation

**Screenshots are most of what Sonde sends.** In the Wireshark field test,
one run's screenshots were about 205,000 of Sonde's 212,000 characters of
output. Agents take a screenshot to look before they act, and again to check.
Most of those looks don't need every pixel.

**What a model pays for is pixels.** Claude counts an image as about
width × height / 750 tokens, and scales anything with an edge over 1568
pixels down to that first. A smaller file doesn't help: JPEG and a lower
quality make the transfer smaller, not the image's token count.

| Window (logical pixels) | Today (1568) | At 1024 |
|---|---|---|
| 800 × 600 | 640 | 640 (not scaled) |
| 1280 × 800 | 1,365 | 874 |
| 1600 × 1000 | 2,049 (scaled to 1568) | 874 |
| 1920 × 1080 | 1,844 (scaled to 1568) | 786 |

Small windows, like most of the examples, don't change. A large application
window costs about half.

**What agents ask for.** In the Wireshark field test, whose main window is
large, agents passed `maxSize` in 9 of 13 screenshots, always 800 to 1000.
In the tool-list test, on the small example applications, they took the
default in 53 of 60. So agents already want less than 1568 on a large
window, and take the default on a small one, where 1024 changes nothing. A
1024 default gives the large-window case what agents chose for themselves,
without the call needing to say so. The 1024 pixels are logical pixels, as
now: on a high-DPI screen the image is still scaled down from more device
pixels than that.

**Goals:**
- A cheaper screenshot when the agent doesn't ask for more.
- Detail one call away, and the agent told how, when it might need it.

**Non-goals:**
- Changing the image format, or cropping on the agent's behalf.
- Other clients' limits: a client that allows more than 1568 pixels still
  gets them by asking.

## Design

### The default `maxSize` is 1024

The longest edge of the image is at most 1024 logical pixels unless
`maxSize` says otherwise. `maxSize` keeps its range (64 to 8192), and an
explicit value behaves as now.

### The reply says how to get more, when scaled

When the image was scaled down, the reply's text adds one sentence after the
coordinate mapping:

> Scaled to 64%: pass maxSize (up to 1568), or object to crop, for detail.

When it wasn't scaled, the reply is as now. The hint costs about 20 tokens,
only in the replies where it applies, and an agent reads it at the moment it
is looking at a smaller image.

### What stays

- The schema's text for `maxSize` ("Longest edge.") and the tool's
  description don't change, so the tool list stays within its budget. The
  reply carries the default and the hint instead.
- PNG stays the default format.
- Pixel coordinates: a scaled image's reply already says how to turn image
  pixels into window coordinates. Most clicks use `object` and need none.

### Guides

- tools.md's screenshot paragraph: the new default, the hint, and that
  `object` crops to one object at full size for detail.
- The changelog, under "Changed".
- Walkthroughs: only invisible-overlay shows a screenshot's reply, of a
  360 × 300 window, which doesn't change.

### Tests

- A window over 1024 logical pixels wide gives a 1024-pixel image and the
  hint; with `maxSize` 1568, the full size and no hint.
- A window under 1024 gives its own size, with no hint.

## Implementation notes

- **When the hint shows:** when the image was scaled down and `maxSize` is
  under 1568, whether it was the default or passed. Asking for 1568 or more
  is asking for detail, so a hint to ask for more would be wrong there. The
  percentage is of logical size, rounded.
- **Tests:** `ScreenshotOfALargeWindowIsSmallerByDefault` shows a 1280 × 640
  window: by default the image is 1024 × 512 with the hint, and with
  `maxSize` 1568 it is 1280 × 640 without it. `ScreenshotOfWindow` checks a
  small window has no hint.
- **Unchanged:** the schema, the description and the tool list's size;
  `sonde.d.ts` has no defaults in it, so it was not written again.

## Decisions as proposed

1. **The default.** Settled; see below.
2. **The hint.** Settled; see below.
3. **The schema and description.** Settled; see below.
4. **The format.** Settled; see below.

The options as proposed, with the recommendation first:

1. **The default:** 1024 logical pixels. *Alternatives:* 1280, which saves
   less (a 1600-pixel window costs 1,365 tokens instead of 874); or 768,
   where small text, such as a table's, starts to blur.
2. **The hint:** in the reply, only when the image was scaled down.
   *Alternatives:* in every reply (costs tokens where it doesn't apply); in
   the schema or description only (costs bytes in the tool list, which is
   at its budget, and is read once, long before it matters).
3. **The schema and description:** unchanged. *Alternative:* name the
   default in `maxSize`'s schema text ("Longest edge, default 1024."), about
   15 bytes over the budget, so words cut elsewhere or the budget raised.
4. **The format:** PNG stays the default. *Alternative:* JPEG by default,
   which makes transfers smaller but not the model's cost, and blurs text.

## Decisions

All four settled as recommended (2026-12-04).

1. **The default:** 1024 logical pixels.
2. **The hint:** in the reply, only when the image was scaled down.
3. **The schema and description:** unchanged.
4. **The format:** PNG stays the default.

## Alternatives considered

- **Keep 1568, and leave the size to agents.** They already ask for less on
  a large window, but each such call has to say so, and an agent that
  doesn't think of it pays full price. Guidance in the guides would cost
  tokens in every session instead of saving them.
- **Crop to what changed.** A smaller image of the part that matters is
  better still, but knowing what matters is the agent's call: `object`
  already crops.

## References

- Claude's image sizes and token counts: Anthropic's vision documentation,
  "Evaluate image size".
- The Wireshark field test's findings (private), finding 12: screenshots
  were most of Sonde's output. The counts of `maxSize` come from that
  test's 8 transcripts and the tool-list test's 81 (both private).
