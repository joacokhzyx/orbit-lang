# Verifying Orbit

This page is the whole public verification story: how the compiler
reproduces itself and how any reader can check that claim. Everything
else about how Orbit is built is in git history.

## The fixed point

The committed canonical C is `compiler/selfhost/stage3.exe.c`. The
compiler built from it must emit byte-identical C when it compiles its
own sources. `scripts/trust.py verify` asserts that chain end to end
(seed, then every later stage) and checks the emitted C against the
published hash `PUBLISHED_C` in `scripts/trust.py`.

The canonical is never edited by hand. Compiler changes land through
the promote job in `.github/workflows/ci-gate.yml` (dispatched on a
`feature/*` branch with the branch tip pinned): it runs the promote on
the runner, verifies with `--release`, and uploads a bundle. Sources,
canonical, goldens, regenerated runtime modules, and `PUBLISHED_C`
land together in one commit.

## Check it yourself

```bash
make fp       # build the fixed-point compiler and print its version
make all      # full local gate tiers including the root of trust
```

CI is the evidence that counts. A green local run is a pre-check; the
bootstrap job in CI rebuilds the fixed point from a clean clone on both
operating systems and fails the run if the canonical does not reproduce
itself.

## What a failure means

- **Canonical does not reproduce itself:** the sources moved on since
  the last promote, or a stage miscompiled. Do not edit the canonical
  to make it pass; fix the source or re-promote through the job.
- **Hash mismatch after a promote:** the bundle does not match its
  manifest. Do not commit it; dispatch again.
- **Parity goldens move without an intended emission change:** treat
  the move as a finding, not a refresh. Golden refresh happens only
  when the dispatch sets `refresh_parity=true`.
