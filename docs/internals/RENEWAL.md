# Renewal plan: a clean, self-sufficient Orbit

Status: **plan (2026-12-15)**. No code changes in this commit. Each phase
lands only with CI evidence; a phase whose measurement does not improve
is reverted and recorded, not softened.

Goal: Orbit clones, builds, and verifies itself with a C compiler and the
`orbit` binary it produces. Nothing else is required on that path. Public
documentation answers the questions a fresh clone has today; project
history lives in git history, not in the tree.

## Inventory (2026-12-15, this tree)

Method: line counts per file; invocation paths from `scripts/dev.py`,
`scripts/gate_registry.py` and `.github/workflows/*.yml`.

Python tooling, by size (lines):

| File | Lines | Role |
|---|---:|---|
| `scripts/measure.py` | 4,312 | corpus measurements, census, routes, checks |
| `scripts/trust.py` | 3,316 | root of trust: build, verify, shard, promote-diff, amalgamate, anatomy |
| `scripts/doctor_gates.py` | 2,426 | doctor gate rows |
| `scripts/corpus_gates.py` | 2,319 | suite, negative, frontend, parity, runtime modules |
| `scripts/static_gates.py` | 1,626 | schema, walk, counts, flags, cites (tier-0) |
| `scripts/alive_check.py` | 1,455 | every script must be able to fail |
| `scripts/dev.py` | 1,306 | gate tiers, fixed-point acquisition, promote |
| `scripts/admission_gate.py` | 1,235 | live admission load gate |
| `scripts/orbit_ccache.py` | 718 | content-addressed C compile cache |
| `scripts/_common.py` | 648 | env, cc resolution, scratch helpers |
| `scripts/dual_judge.py` | 547 | tcc dual-judge lanes |
| `scripts/gate_registry.py` | 470 | the gate table (labels, tiers, argv) |
| `scripts/mklib_runtime.py` | 357 | runtime archive builder |
| `scripts/tcc_setup.py` | 350 | tcc toolchain setup (CI lanes) |
| `scripts/runtime_c_tests.py` | 342 | runtime C test programs |
| `scripts/perf_gate.py` | 334 | kernel performance baselines |
| `scripts/cc_cached.py` | 325 | cached cc wrapper |
| `scripts/triangle.py` | 315 | differential triangle lanes |
| `scripts/load_lane.py` | 201 | report-tier load lane |
| `scripts/orbit_output.py` | 148 | output formatting helpers |
| `scripts/orbit_routes.py` | 132 | route path normalization |

Total: 22,882 lines of Python against 38,491 lines of compiler Orbit
(29 files). Every import is standard-library only; the problem is not
dependencies, it is that a second language is required to verify the
first.

Invocation paths that matter:

- `scripts/dev.py` runs the tiered gates and owns fixed-point acquisition
  and the promote target (trust build + `corpus_gates.py runtime_gen`).
- `scripts/gate_registry.py` maps every gate label to a `scripts/*.py`
  argv: tier-0 static gates, doctor rows, runtime C, suite/negative/
  parity/runtime-module rows. Deleting a script without deleting its
  rows breaks the table self-test.
- Workflows call Python directly for `mklib_runtime.py` (native gates,
  release) and indirectly through `dev.py` for everything else. The
  promote job in `ci-gate.yml` runs `dev.py promote` and
  `corpus_gates.py parity` on the runner.

Documentation, by size (lines): `docs/` totals 11,435 lines in 29 files.
Largest: `LANGUAGE_REFERENCE.md` 2,177, `LIMITATIONS_LOG.md` 1,525,
`CHANGELOG.md` 885, `IR_SPEC.md` 797, `ARCHITECTURE.md` 740,
`PERF.md` 679, `COMMANDS.md` 677. Root pages add about 1,900 lines
(`ENGINEERING.md` 913, `CONTRIBUTING.md` 469, `README.md` 153,
`AGENTS.md` 165, `CODE_OF_CONDUCT.md` 68, `SECURITY.md` 24).

## Phase 0 — freeze (this commit)

- No new Python file in `scripts/` without an `alive_check` row and a
  written reason it cannot be Orbit.
- No new document in `docs/` without a map row and a named reader
  question. History goes to git history.

Exit: this inventory merged. Later phases measure against it.

## Phase 1 — AGENTS.md rewritten: short rules, no slop

Replace `AGENTS.md` with a document of at most about 200 lines,
imperative, no history:

- Evidence rule: no number without a reproducible CI command; local
  timings are directional only; a red gate that ran is the top priority.
- Anti-slop rules, stated as enforceable checks where gates exist:
  no filler code or doc prose; no claim without a gate behind it; no
  internal defect IDs, dated decisions, or private vocabulary in public
  text; one decision per commit with an evidence block.
- Working rules: read the whole module before editing; one measurable
  hypothesis per slice; read-only review before merge; canonical changes
  only through the promote job; one writer of the root of trust at a time.
- Writing: impersonal documentation, one idea per sentence, numbers over
  adjectives, no promotional language.
- Code: contracts visible in signatures, typed errors over sentinel
  strings, names that say what things are, file growth measured by the
  anatomy report instead of assumed.

Exit: new `AGENTS.md` merged; static gates (counts, cites) green with
citations updated in the same commit.

## Phase 2 — documentation pruned to the minimum sufficient

Public tree keeps only what a fresh clone needs: short README, getting
started, language reference for use, commands, supported platforms and
current limits, security, release changelog. One short page explains how
the root of trust is verified and reproduced.

Removed from the tree (preserved in git history): the limitations log,
the defects catalogue as a public page, perf/energy/codegen-budget
measurements, arena/sharding/sovereignty/self-hosting internals, and the
proposal pages (`SUBLEASES`, `DESIGN_CRITIQUE`, `BUILD_COST`) once their
decisions land or expire. `LANGUAGE_REFERENCE.md` is rewritten under half
its current size with one voice: no prose section duplicated by an
example appendix, diagnostics as a separate checked table.

Exit: documentation lines under half the inventory count; `make static`
green in CI (map, counts and cites updated in the same commits).

## Phase 3 — Python leaves the critical path, piece by piece

One piece per slice, each with a same-runner A/B or equivalence proof in
CI. A piece lands only when its replacement is verified; the Python file
is deleted in the same commit.

1. `trust.py` becomes `orbit trust` (build, verify, shard, promote-diff,
   amalgamate, anatomy). Same hashes, same checks, same verdicts.
2. `dev.py` tier orchestration becomes `orbit` subcommands (or a minimal
   driver) once the fixed-point acquisition it owns exists in Orbit.
3. Corpus/perf/admission gates: whatever `orbit check/build/run/doctor`
   can already prove moves in; the rest is justified per gate or deleted
   with the defect it caught.
4. `alive_check`, `static_gates`, `gate_registry`: shrink to the gates
   that still earn their cost; survivors fold into `orbit doctor` where
   natural. The gate table must fit on one screen.
5. Utilities (`mklib_runtime`, cache helpers, tcc setup): build-path ones
   become Orbit; CI-only ones may remain Python only while they stay off
   the clone-build-verify path, with an owner and an exit condition
   written in the inventory.

Exit per piece: identical verdicts on the same tree in CI (both OSes),
Python file deleted in the landing commit.

## Phase 4 — clean language surface

From `DESIGN_CRITIQUE.md`, in order, each with new negative cases or
goldens in CI:

1. Structured diagnostics (`orbit check --format json` with stable code,
   range and fix where known) and a strict mode that rejects readings
   through `unknown` and unannotated list bindings.
2. Typed boundaries: model rows and a response value instead of JSON
   strings; stdlib JSON with errors; the CRUD example rewritten with no
   hand-assembled JSON.
3. Real modules: per-file namespace, enforcing `private`, no transitive
   leak by default, uncalled imports not emitted.
4. Readable contracts: budget clauses on their own line under the
   signature; control decisions (fallback) as statements.
5. Compiler files split along the documented module-closure seams,
   measured by the anatomy report before and after.

## Phase 5 — clean-clone proof and close-out

- From a fresh clone with Python unavailable on PATH: build `orbit` from
  the canonical, verify the fixed point, run the minimum suite. All in
  CI, both OSes.
- Closing commit publishes the final counts: Python lines remaining on
  the critical path (target zero), documentation lines, compiler file
  sizes.
- No tag until this proof is green.

## Rules that do not change

- The committed canonical reproduces itself; only the promote job mints a
  new one, and canonical + goldens + sources + `PUBLISHED_C` land in one
  commit.
- Every claim carries a command and a number. A claim that cannot be
  measured is deleted, not softened.
- One commit, one decision. Deleting beats adding.
