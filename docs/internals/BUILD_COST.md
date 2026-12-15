# Build cost: what compiling Orbit costs, and what changed

Status: **record (2026-12-15)** of the build-cost goal. Every number below
names the CI run that produced it. Timings come from the `TIMING` lines
`scripts/trust.py` prints per compile and emit stage; Windows reports wall
only, because `cpu_s` and `child_peak_mb` need the POSIX `resource` module
and print `-1` there. Peak memory on POSIX is the cumulative child
high-water mark, not a per-stage simultaneous total.

## Baseline (F0, CI run 49450626825, Bootstrap jobs)

The canonical is one C file of 7,799,222 bytes with 1,392 functions.
The largest function is `o_emitInstruction` (9,793 lines, 380,624 bytes,
4.9% of the file), then `o_checkNode` (4,712 lines) and `o_buildCall`
(3,434 lines), measured by `python scripts/trust.py anatomy`.

Per-compile wall times on ubuntu-latest: seed unity compile 7.92s,
shard compiles 3.24–4.92s at roughly double the unity CPU (10.6–14.4s
CPU against 7.6s), each emit about 1.3s. The bootstrap chain compiles
that one file four times per verification (seed, seed2, chain2, chain3).

## Parallel shards (F1, dispatch runs 49454902233 and 49456050142)

Same-process A/B (`ORBIT_AB_SHARD=1`, alternate compile discarded):

- Seed, Ubuntu: unity 9.11s wall / 9.02s CPU against bundle shards
  5.11s / 16.88s CPU including a first runtime-archive build.
  With the archive shared, shard-seed measured 4.29s wall against
  8.77s direct unity in the same run.
- Iterations, both OSes: shard wall 3.6–6.8s against direct unity
  8.3–11.7s, at about 1.5–2x total CPU (the common header is parsed
  once per shard).
- `shard_jobs` default is now the core count capped at 8, not a fixed 8.

The verify seed compiles from the bundle shards when a bundle is present
and falls back to unity on any failure. The build subcommand seed has no
bundle and stays unity (in CI it is usually a cache hit).

## Promote job (CI mints the canonical)

`compiler/selfhost/stage3.exe.c` changes land through a dispatch-only job
in `.github/workflows/ci-gate.yml` (a standalone workflow is not
dispatchable until it exists on the default branch, and `main` takes
release merges only). The job runs `scripts/dev.py promote` on an
ubuntu/gcc runner, verifies with `--release`, and uploads a bundle
(canonical, `scripts/trust.py`, refreshed `runtime/gen` and parity
goldens when dispatched that way, `promote-diff` output, hashes,
manifest). Locally only hashes are checked and files copied; the squashed
commit is authored locally and the branch force-pushed with lease.

A no-op dispatch proved the job before any source rode it: changed
files empty, canonical sha256 `a2726b99…` byte-identical.

## Stable names (F2)

Only two counters were module-global; both lived on the IR builder.
Registers were already per-function (`IRFunction.registerCount`), and
function names derive from source names.

- Labels: `labelCounter` now saves, restarts at 0, and restores in
  `buildFunction` and `buildRoute`. Promote-diff after renumber
  normalisation: 32 lines, 10 hunks, 2 functions (the two edited).
  The 60,156-line raw diff was the one-time renumbering.
- VarSeq (`__sN` shadowed locals): same save/restore pattern.
  Promote-diff: raw 2,410 lines; normalised 1,954 lines in 50
  functions, exactly the functions that mint `__s` names.

## Shard cache isolation

Per-shard objects are cached by content through
`scripts/orbit_ccache.py`. The key must not hash the whole TU or bundle
directory: `compile_shards` replaces include dirs beyond the runtime dir
with a narrow directory holding only the sibling common header (the file
GCC resolves first for a quoted include) — unless a sibling runtime
override exists (`runtime.h`, `orbit_api.h`, `socket_compat.h`,
`thread_pool.c`), in which case transitive quoted includes force the old
conservative walks. Two review rounds with GPT-6.3 Astra closed the
sibling-header and transitive-dependency holes; the shard self-test now
proves the counts deterministically: identical rebuild 8/8 hits, one
edited body 7/8, unrelated include-dir file 8/8, header edit 0/8,
sibling-header edit 0/8 while editing the `-I` copy keeps 8/8.

## One-line experiment (F3, CI runs 49607039169 and 49610001757)

A disposable branch changed one string literal in `runMigrate`
(`compiler/host/main.orb`), then a second one-line change in `runCheck`,
each promoted through the promote job and discarded afterwards.

- Promote-diff for the first change: raw +1/-1 lines, 1 hunk, 1 function
  (`o_runMigrate`). For both changes together: 2 hunks, 2 functions.
  Nothing outside the touched functions changed text.
- Second dispatch (warm actions cache): verify seed2 shard compile
  `(7/8 from cache)`, compile wall 0.8s, `TIMING` 2.10s wall / 4.09s CPU,
  against direct unity 6.54s / 6.52s in the same run; chain2 and chain3
  `(8/8 from cache)` at 0.40–0.45s TIMING wall. The first dispatch showed
  `0/8` on the cold isolated keys, then `8/8` within the same run.
- What still dominates a one-line promote: the seed unity compile
  (6.5–10.3s wall, cache miss by construction because the canonical
  changed) and the three emits (about 1.3s each). Shards are no longer
  the bill.

## Known remaining costs (not measured away)

- The build-subcommand seed compile is unity when no bundle exists.
- Windows timing has no CPU or memory figures (see top).
- A failed shard attempt's cost is included in the stage `TIMING` but
  not broken out; the runtime archive build is charged to the first
  shard compile of a run.
- Shard partitioning balances body line counts, not measured compile
  cost, so one huge function can still dominate its shard.
