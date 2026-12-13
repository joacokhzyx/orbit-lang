# Representation: strings, binary data and allocation failure

Status: **proposed (2026-12-13)**. Nothing here is implemented; this page
records the decision to take before code changes, so the migration is one
design instead of a series of local fixes.

## Context

`runtime/types.h:64` defines `typedef const char* orbit_string`, so a
string value can never carry an embedded NUL. Two measured consequences:

- A database TEXT holding `a\0b` is escaped as `a\u0000b` in row JSON, but
  the in-tree JSON parser refuses a decoded NUL, so the value cannot
  round-trip through `std/json` (recorded in `DEFECTS.md`, row
  `audit-residual`).
- Allocation failure and an empty result are the same value. Measured
  2026-12-13: `grep -c 'return ""' runtime/*.c` totals 105 sites in nine
  files (`auth.c`, `builtins.c`, `collections.c`, `crypto.c`,
  `database.c`, `http.c`, `json.c`, `os.c`, `selfhost.c`). A nearby-context
  classification during preparation found at least 29 within four lines of
  an allocation-failure guard; the rest are argument guards and legitimate
  empty answers, and only manual review separates them site by site. That
  review is step 1 of the work below, not a number this page asserts.

## Decision proposed

Phase the change; do not replace the typedef in one commit.

1. **Binary boundaries first.** Introduce an internal bytes value
   (pointer + length) for the places that already move raw bytes: upload
   parts, database columns, file reads. Text stays `orbit_string` until
   the boundaries prove the shape.
2. **An explicit failure channel for new APIs.** Allocation-returning
   string/list functions gain `result`-returning variants in `std/` (the
   language already has `result` helpers) instead of answering `""` or an
   empty list on OOM. Existing signatures keep their documented behaviour
   until a caller-by-caller migration says otherwise.
3. **Language surface last.** Only after 1 and 2, decide what Orbit source
   looks like for bytes (a `std/` module, `list<u8>` operations, JSON
   encoding of bytes) and whether `orbit_string` ever carries a length.

## Alternatives considered

- **Big-bang typedef change** (`orbit_string` becomes a struct): touches
  every runtime signature, the C emitter, `std/` and the self-host
  externs in one unreviewable step. Rejected for this project size.
- **Status quo plus warnings:** leaves binary data unrepresentable and OOM
  indistinguishable forever. Recorded as the cost of doing nothing.

## Consequences and verification

Accepting this makes binary round-trips possible boundary by boundary and
makes OOM answerable where new APIs are used, at the price of two shapes
coexisting during the migration. When a phase lands, its gate evidence is
a runtime round-trip test (an upload part and a TEXT column holding a NUL
survive write → read → JSON → parse), an allocation-failure injection test
per new API, and the full gate sequence — static review alone does not
close a representation change.
