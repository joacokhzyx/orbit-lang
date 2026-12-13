# Representation: strings, binary data and allocation failure

Status: **proposed (2026-12-13); Phase A begun**. The decision below was
recorded before code changes so the migration is one design instead of a
series of local fixes. Landed so far: the `OrbitBytes` type and its
view/copy/equality helpers in the runtime, the `orbit_file_read_bytes`
boundary (failure is `false`, an empty file is a success with len 0), and
`runtime/test_bytes.c` pinning NUL round-trips through that boundary.
Since then: JSON strings decode into bytes (`orbit_json_decode_string_bytes`
and `orbit_json_field_bytes` in `runtime/json.c`, where a decoded NUL is
one byte of the value), the upload boundary round-trips a part holding
NULs through disk and back, and a DB TEXT holding a NUL round-trips
through its row JSON into the same bytes. Upload-part and database
*write* paths still answer `orbit_string`, and phases 2 and 3 are not
implemented yet. Phase B has begun with the first result variants
(`orbit_string_slice_result`, `orbit_string_concat_result`,
`orbit_int_to_string_result`): they allocate with `orbit_alloc_try`, so
exhaustion answers `Err(OUT_OF_MEMORY)` instead of aborting, pinned by
injection tests against a ceiling-exhausted arena. Phase 3 (the language
surface) is not implemented.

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
  `database.c`, `http.c`, `json.c`, `os.c`, `selfhost.c`). Each site was
  then classified manually from its enclosing function and preceding
  lines (2026-12-13): **27** answer `""` because an allocation failed
  and **19** because an operation failed (IO, DB prepare, formatting,
  exec unavailable) -- 46 sites where a failure wears the empty value.
  **38** reject a NULL/invalid argument or malformed input, and **21**
  are sites where `""` is the documented answer (absent key, field,
  header or env var, empty range, EOF with no bytes, unknown status
  text). The inventory, line numbers as of the classification:

**Allocation failed** (27 sites):

- `runtime/auth.c`: 65
- `runtime/builtins.c`: 163, 235, 328, 346, 360, 513
- `runtime/collections.c`: 349, 371, 385, 470, 486, 502, 555, 622
- `runtime/crypto.c`: 24
- `runtime/http.c`: 470
- `runtime/os.c`: 96, 119, 151, 559, 650, 654, 674
- `runtime/selfhost.c`: 90, 245, 270

**Operation failed** (19 sites):

- `runtime/builtins.c`: 519, 523
- `runtime/collections.c`: 382, 400, 407, 467
- `runtime/database.c`: 373, 624
- `runtime/json.c`: 214
- `runtime/os.c`: 89, 92, 130, 140
- `runtime/selfhost.c`: 127, 176, 179, 183, 190, 201

**Argument or input rejected** (38 sites):

- `runtime/auth.c`: 49
- `runtime/builtins.c`: 172, 232, 271, 309, 319, 337, 356, 410, 412, 423, 445, 452, 462, 479, 622
- `runtime/collections.c`: 340, 363, 378, 392, 484, 552
- `runtime/crypto.c`: 49, 120, 168
- `runtime/database.c`: 1141, 1150
- `runtime/http.c`: 458, 460, 463, 939
- `runtime/os.c`: 111, 127, 555, 648, 672
- `runtime/selfhost.c`: 255, 266

**`""` is the documented answer** (21 sites):

- `runtime/auth.c`: 74
- `runtime/builtins.c`: 194, 278, 340, 365, 415, 418, 440, 443, 526
- `runtime/collections.c`: 345, 367
- `runtime/http.c`: 666, 959
- `runtime/json.c`: 212, 239, 757
- `runtime/os.c`: 115, 664
- `runtime/selfhost.c`: 97, 210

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
