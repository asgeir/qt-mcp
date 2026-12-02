<!-- Thanks! CONTRIBUTING.md has the rules; reviewing.md is what a review checks. -->

## What this changes, and why

## Checklist

- [ ] `mise run check` passes (format, build, tests, smoke tests, clang-tidy, Doxygen, links)
- [ ] The sanitizers, if this touches parsing, number conversion or object lifetimes
- [ ] A design document, if this changes the architecture or the public API
- [ ] No source-incompatible API change (1.x adds and deprecates; it doesn't rename or remove)
- [ ] The changelog's "Unreleased" section, and the guides this touches
