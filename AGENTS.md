# AGENTS.md

Orbit is a self-hosted language compiler: sources in `compiler/` (Orbit)
and `runtime/` (C), verification in `scripts/` (Python today; the renewal
plan in `docs/internals/RENEWAL.md` moves it into Orbit). If a gate's
claim conflicts with this file, trust the gate.

## Evidence first

- A stranger must be able to clone this repo, build Orbit, and build a
  program. Measure every change against that reader, not this machine:
  only a clean-clone CI run is evidence. A green local gate is a
  pre-check, and a tier that did not run is named as not run.
- A red gate that ran is the highest priority. No new work starts while
  one is red.
- Every claim in a document carries the command and the number that
  produced it. A claim that cannot be measured is deleted, not softened.
- Deleting beats adding. A new page, flag, script, or gate names the
  question it answers and the defect it removes, in the same commit.
- One commit is one decision, imperative subject, with an Evidence block
  (see `CONTRIBUTING.md` § Commits). Two decisions are two commits.
- Tags, releases, force-push, remote-branch deletion, and merges into
  `main` need the owner's explicit approval. Everything else is the
  author's decision.

## Anti-slop rules

These are checked where gates exist; the rest are review obligations.

- No filler code: no abstraction without a consumer, no helper used
  once, no comment that repeats the code. Comments state why, in one
  line, or they do not exist.
- No filler prose: documentation states current behavior a reader needs
  today. History, dated decisions, internal defect IDs, and process
  narrative do not belong in public documents; git history keeps them.
- No private vocabulary in new text. Name things by what they are, in
  words a reader can look up. (The legacy ban list in `CONTRIBUTING.md`
  is transitional debt, not a permanent word police.)
- No claim without a gate. If a statement in docs cannot be executed or
  counted by a checker, it is either deleted or demoted to a stated
  unknown.
- No silent fallbacks: a failure path that returns a plausible-looking
  empty value is a defect. Errors are values with kinds the caller can
  distinguish.
- No new Python in `scripts/` without an `alive_check` row and a written
  reason it cannot be Orbit (renewal freeze, Phase 0).

## Build and verify

```bash
make dev      # gates proportionate to the diff (not a green CI)
make static   # fmt + tier-0: enough for docs/scripts-only changes
make check    # T0..T2 unconditionally; required for compiler changes
make all      # T0..T3 incl. root of trust; required before a promote
make fp       # fixed-point compiler binary only
```

- `scripts/dev.py` owns the environment (`TEMP`, `ORBIT_CCACHE_DIR`, the
  fixed-point binary and its stamp) and each gate's flags. Do not export
  those variables or pass `--cc`/`--compiler` by hand.
- `dev` picks tiers from `git diff --name-only`, erring toward more:
  `tests/`, `compiler/`, `std/`, `runtime/` → T2; `scripts/`,
  `examples/` → T1; `docs/` → fmt only. A green `make dev` is not a green
  CI; the tiers skipped are printed.
- Gate-to-tier mapping lives once in `scripts/gate_registry.py`. A filter
  naming no label exits nonzero.
- When something breaks: `gh run list --limit 3`, then
  `gh run view <id> --log`. The failing step name is the finding.
- A gate that fails only on `windows-latest` is first a toolchain or
  harness difference. Reproduce on a Windows machine before treating it
  as a platform defect; the contract is in `ENGINEERING.md` §7.

## Root of trust

- The canonical is `compiler/selfhost/stage3.exe.c`; `PUBLISHED_C` in
  `scripts/trust.py` is its hash. The canonical reproduces itself, and
  `verify` asserts it. Never hand-edit it or any golden.
- Canonical changes land through the promote job in
  `.github/workflows/ci-gate.yml` (dispatch on a `feature/*` branch with
  `expected_sha` pinned): it runs `scripts/dev.py promote` on the
  runner, verifies with `--release`, and uploads a bundle. Verify the
  bundle hashes locally, then squash sources + canonical + goldens +
  `PUBLISHED_C` into one commit and force-push with lease to the feature
  branch. A local promote is the fallback, not the default.
- Read `make promote-diff`, never the canonical's raw diff. It flattens
  register and label numbering. Review three things: the `.orb` diff,
  the evidence block, and the normalized promote-diff.
- Parity goldens refresh only when the emitted-C change is intended
  (`refresh_parity=true` on the dispatch), never by habit.
- One writer of the root of trust at a time: before promoting, check
  `git log -1 --format='%h %ad %s' --date=short -- compiler/selfhost/stage3.exe.c`.
  Inside the hour is not yours yet. Ask.

## Enforced, not remembered

Do not perform these by hand; gates own them.

- `fmt --check` covers `compiler/`, `tests/suite/`, `std/`, `tests/std/`
  and `examples/` (minus `orbit_full_expansion.orb`). New suite files
  must be fmt-clean.
- `tests/negative/*.orb` must fail with the pinned header text.
  `known-defect:` asserts the bug is still there; a fix turns the gate
  red until the case is re-declared with the measured diagnostic.
- `alive_check` requires every tool in `scripts/` to be able to fail.
- `unknown_ratchet` fails only when the count goes up; raising a
  baseline needs `--allow-regression` and a stated reason.
- Tier-0 static gates (`schema`, `walk`, `counts`, `flags`, `cites` in
  `scripts/static_gates.py`): AST conformance, walk declarations, doc
  counts equal the tree, declared flags are read, every `path:line`
  citation opens at the construct its sentence names.

## Working with other agents and the reviewer

- Parallel-safe: new tests, doctor goldens for different checks,
  per-file docs, runtime C (mind shared `-D`s). Not parallel: promoting
  branches (canonical is global — use worktrees), and the contract files
  `AGENTS.md`, `ENGINEERING.md` §8, `docs/internals/DEFECTS.md`.
- The read-only reviewer edits nothing and never promotes or updates a
  golden. It reads source diffs, moved goldens, and the commit body;
  a gate number in the body that differs from the gate's output is a
  finding. It runs `make check` and answers three questions: does the
  check fire on its positive golden, is it silent on the negative, does
  it survive `fmt`? Any no means redo. Defects found elsewhere are
  written up as separate work, not fixed inline.
- Stop and hand back when: a ratchet turns green (re-declare with the
  measured diagnostic), an open defects row contradicts the change
  (update it in the same commit or ask), `verify_seed` fails after a
  promote (never hand-edit the canonical), a gate you did not run comes
  back red and is not yours, or you are about to do "one more thing" in
  the same place. One commit is one defect.

## Non-obvious constraints (compiler internals)

- Cross-file names are closed: `route_runtime.orb` cannot name types
  from `ir.orb`; `c_backend.orb` calls `route_runtime.orb` publics, not
  the reverse. Widening that changes what can be called from where, and
  the compiler compiles itself under the same rule.
- `parseTypeName` is the one type parser; widen grammar there.
- `orbit_string_slice(s, start, end)` — end is exclusive. Off-by-one
  slice bugs came from reading it as a length.
- `listKinds` is a flat name-keyed registry; `l` as a param name in two
  functions collides. Go through `recordListKind`/`listKindMarks`.
- File-scope `var`/`const` is an error (E1007). Top-level
  `val NAME = <int|bool>` is a `#define` from `generateRoutePreamble`.
- `labelCounter` and `varSeq` restart per function (save/restore in
  `buildFunction`/`buildRoute`); registers were always per-function.
  Do not reintroduce module-global numbering.
- `tests/negative/*.orb` are intentionally broken and pinned; do not
  fmt them.

## Writing and commits

Full rules: `CONTRIBUTING.md` (the contract). In short: impersonal docs,
one idea per sentence, numbers over adjectives, subject
`area: what changed` under 60 characters, body says why, Evidence block
ends the message, and nothing unmeasured is left undone without saying so
in one sentence.
