"""Performance gate: compile and run the kernels in tests/perf/ under both
backends and compare against the committed baseline.

Numbers count only when this runs in CI (the native job in
.github/workflows/ci-gate.yml, on ephemeral runners). A local run is a
correctness smoke for the script, never evidence: a developer machine is
shared with games, editors and whatever else is open, so its timings say
nothing about the compiler.

Protocol per kernel and backend: build three times (the minimum is the
reading), then the executable runs interleaved backend-to-backend so
drift hits both sides. The verdict uses the minimum run time per backend
(noise only ever adds time, so the minimum is the closest reading to an
idle machine). The bands were set from measured runner variance, not
round numbers: between CI runs of this same code, absolute times moved
22-92% because shared runners are different machines, and one kernel's
run ratio moved 31% between runs. So the absolute band is a blowup
detector at 2x (skipped for run times baselined under 50 ms, where
spawn time is the whole reading), the build ratio band is 60% (skipped
when the native build is under 100 ms, for the same reason), and the
run ratio band is 60% with the same 50 ms floor. The 60% figures are
themselves measured: same-code CI runs moved the float_loop linux run
ratio between 3.5 and 5.3 and large_function's linux build ratio
between 0.30 and 0.57, so a tighter band false-reds on runner class
alone (runs 49169522037, 49179263711, 49430064113). The two backends must
also print identical stdout; a faster wrong answer fails first.

Two report-first fields ride along without bands yet: `bytes` (the built
executable's size, deterministic across runners) and, for the C backend
only, `emit_s` (min-of-3 build time with ORBIT_SKIP_CC=1: frontend +
emission with no C compiler, the lane that separates compiler work from
gcc work). Bands for them are set only after their variance is measured
in CI artifacts, like the timing bands were.

The C builds link the prebuilt runtime archive (built once per gate run
by scripts/mklib_runtime.py into .orbit/lib, ORBIT_LINK_RUNTIME=1), so
build_s measures the user TU plus link -- the build a user with the
archive installed actually pays -- not a fresh compile of the whole
runtime unity. The one-time archive build is outside the per-kernel
timings.

Adoption is two steps: with no baseline entry for this OS the gate
reports and passes, and the CI job uploads the measured numbers as an
artifact. Committing those numbers under the OS key turns the ratchet
on from the next push.

Usage:
  python3 scripts/perf_gate.py [--compiler PATH] [--out PATH]
                               [--write-baseline] [--runs N]
  python3 scripts/perf_gate.py --self-test
"""

import argparse
import json
import os
import platform
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BASELINE = ROOT / "scripts" / "baselines" / "perf.json"
KERNELS = ["divmod_loop", "fib", "string_build", "module_chain", "mainlike_funcs",
           "float_loop", "string_eq", "module_flat", "large_function"]
BACKENDS = ["c", "native"]
TOLERANCE = 2.0
RATIO_TOLERANCE_BUILD = 1.60
RATIO_TOLERANCE_RUN = 1.60
RUN_RATIO_FLOOR_S = 0.05
BUILD_RATIO_FLOOR_S = 0.1
RUN_TIMEOUT_S = 600


def os_key():
    return "windows" if platform.system() == "Windows" else "linux"


def compare(baseline_os, measured):
    """Return the list of regression lines for one OS baseline slice."""
    failures = []
    for kernel in KERNELS:
        base_row = baseline_os.get(kernel, {})
        got_row = measured.get(kernel, {})
        for backend in BACKENDS:
            base = base_row.get(backend)
            got = got_row.get(backend)
            if base is None or got is None:
                continue
            for field in ("build_s", "run_s"):
                if field == "run_s" and base[field] < RUN_RATIO_FLOOR_S:
                    continue
                if got[field] > base[field] * TOLERANCE:
                    failures.append(
                        "%s/%s %s %.3fs vs baseline %.3fs (over 2x)"
                        % (kernel, backend, field, got[field], base[field]))
        if all(base_row.get(b) and got_row.get(b) for b in BACKENDS):
            for field, band in (("build_s", RATIO_TOLERANCE_BUILD),
                                ("run_s", RATIO_TOLERANCE_RUN)):
                if field == "run_s" and min(got_row["c"][field],
                                            got_row["native"][field]) < RUN_RATIO_FLOOR_S:
                    continue
                # A native build under 100ms is process-spawn noise: its
                # ratio to the C build swings on ~15-30ms of jitter, while
                # the 2x absolute band still catches a real blowup.
                if field == "build_s" and min(got_row["native"][field],
                                              base_row["native"][field]) < BUILD_RATIO_FLOOR_S:
                    continue
                base_ratio = base_row["native"][field] / base_row["c"][field]
                got_ratio = got_row["native"][field] / got_row["c"][field]
                if got_ratio > base_ratio * band:
                    failures.append(
                        "%s %s ratio native/c %.3f vs baseline %.3f (over %d%%)"
                        % (kernel, field, got_ratio, base_ratio,
                           round((band - 1.0) * 100)))
    return failures


def _clone(row):
    return {k: {b: dict(v) for b, v in r.items()} for k, r in row.items()}


def self_test():
    checks = 0
    total = 8
    base = {k: {b: {"build_s": 1.0, "run_s": 1.0} for b in BACKENDS} for k in KERNELS}
    clean = {k: {b: {"build_s": 1.05, "run_s": 1.02} for b in BACKENDS} for k in KERNELS}
    assert compare(base, clean) == [], "a within-tolerance run must pass"
    checks += 1
    regressed = _clone(base)
    regressed["fib"]["native"]["run_s"] = 1.7
    failures = compare(base, regressed)
    assert any(f.startswith("fib run_s ratio") for f in failures), failures
    checks += 1
    regressed2 = _clone(base)
    regressed2["divmod_loop"]["native"]["build_s"] = 1.7
    failures = compare(base, regressed2)
    assert any(f.startswith("divmod_loop build_s ratio") for f in failures), failures
    checks += 1
    ratio_only = _clone(base)
    ratio_only["fib"]["c"]["run_s"] = 0.55
    failures = compare(base, ratio_only)
    assert len(failures) == 1 and failures[0].startswith("fib run_s ratio"), failures
    checks += 1
    assert compare({}, clean) == [], "no baseline entry must not fail"
    checks += 1
    tiny_base = _clone(base)
    tiny_base["fib"]["c"]["run_s"] = 0.01
    tiny_base["fib"]["native"]["run_s"] = 0.01
    tiny_got = _clone(tiny_base)
    tiny_got["fib"]["native"]["run_s"] = 0.08
    assert compare(tiny_base, tiny_got) == [], "sub-50ms run times carry no signal"
    checks += 1
    report_only = _clone(clean)
    report_only["fib"]["native"]["bytes"] = 10 ** 9
    report_only["fib"]["c"]["emit_s"] = 99.0
    assert compare(base, report_only) == [], "bytes/emit_s are report-first, no bands yet"
    checks += 1
    tiny_build_base = _clone(base)
    tiny_build_base["fib"]["native"]["build_s"] = 0.03
    tiny_build_got = _clone(tiny_build_base)
    tiny_build_got["fib"]["native"]["build_s"] = 0.055
    assert compare(tiny_build_base, tiny_build_got) == [], "sub-50ms native builds carry no ratio signal"
    checks += 1
    print("Finished perf-gate self-test: %d/%d" % (checks, total))
    return 0 if checks == total else 1


def ensure_runtime_archive():
    """Build .orbit/lib/libruntime_net.a once so C builds link it.

    The pipeline already prefers a fresh archive beside the runtime
    directory; in a clean checkout none exists, and every kernel build
    silently fell back to recompiling the runtime unity. Rebuilding
    unconditionally keeps the lane honest without duplicating the
    pipeline's stamp-freshness logic here.
    """
    cc = os.environ.get("ORBIT_CC") or os.environ.get("CC") or "gcc"
    out = ROOT / ".orbit" / "lib" / "libruntime_net.a"
    # Without ORBIT_R6, mklib compiles the gen/ modules with cc. With it
    # (the native CI job sets it for the kernel builds) mklib instead
    # drives the freshly built r6 for those modules, and that r6 prints
    # nothing for --version in this context (measured 2026-12-15).
    env = dict(os.environ)
    env.pop("ORBIT_R6", None)
    proc = subprocess.run(
        [sys.executable, str(ROOT / "scripts" / "mklib_runtime.py"),
         "--cc", cc, "--out", str(out)],
        capture_output=True, text=True, cwd=str(ROOT), timeout=RUN_TIMEOUT_S, env=env)
    if proc.returncode != 0:
        raise SystemExit("perf_gate: runtime archive build failed:\n%s\n%s"
                         % (proc.stdout[-500:], proc.stderr[-500:]))


def resolve_compiler(explicit):
    if explicit:
        return explicit
    env = os.environ.get("ORBIT_FP") or os.environ.get("ORBIT_COMPILER")
    if env:
        return env
    out = subprocess.run(
        [sys.executable, str(ROOT / "scripts" / "dev.py"), "fp"],
        capture_output=True, text=True, cwd=str(ROOT), timeout=900)
    for line in reversed(out.stdout.splitlines()):
        if line.startswith("fixed point: "):
            return line.split(":", 1)[1].strip().split(" ")[0]
    raise SystemExit("perf_gate: dev.py fp printed no fixed-point path:\n" + out.stdout[-500:])


def timed_build(compiler, src, backend, out_path, env_extra=None):
    exe = out_path + (".exe" if platform.system() == "Windows" else "")
    env = dict(os.environ)
    if env_extra:
        env.update(env_extra)
    best = None
    for _ in range(3):
        start = time.perf_counter()
        proc = subprocess.run(
            [compiler, "build", str(src), "--backend=" + backend, "-o", exe, "--quiet"],
            capture_output=True, text=True, cwd=str(ROOT), timeout=RUN_TIMEOUT_S, env=env)
        elapsed = time.perf_counter() - start
        if proc.returncode != 0:
            raise SystemExit("perf_gate: %s build failed for %s:\n%s\n%s"
                             % (backend, src.name, proc.stdout[-500:], proc.stderr[-500:]))
        best = elapsed if best is None else min(best, elapsed)
    return exe, best


def timed_emit(compiler, src, out_path):
    """Frontend+emission time with no C compiler (ORBIT_SKIP_CC=1)."""
    _, best = timed_build(compiler, src, "c", out_path,
                          env_extra={"ORBIT_SKIP_CC": "1"})
    return best


def measure(compiler, runs):
    ensure_runtime_archive()
    measured = {}
    with tempfile.TemporaryDirectory(prefix="perf-gate-") as tmp:
        for kernel in KERNELS:
            src = ROOT / "tests" / "perf" / ("%s.orb" % kernel)
            exes = {}
            measured[kernel] = {}
            for backend in BACKENDS:
                exe, build_s = timed_build(
                    compiler, src, backend,
                    str(Path(tmp) / ("%s-%s" % (kernel, backend))),
                    env_extra={"ORBIT_LINK_RUNTIME": "1"})
                exes[backend] = exe
                entry = {"build_s": round(build_s, 3),
                         "bytes": Path(exe).stat().st_size, "run_s": 0.0, "_times": []}
                if backend == "c":
                    emit_s = timed_emit(compiler, src,
                                        str(Path(tmp) / ("%s-emit" % kernel)))
                    entry["emit_s"] = round(emit_s, 3)
                measured[kernel][backend] = entry
            outputs = {}
            for r in range(runs):
                order = BACKENDS if r % 2 == 0 else list(reversed(BACKENDS))
                for backend in order:
                    start = time.perf_counter()
                    proc = subprocess.run([exes[backend]], capture_output=True,
                                          text=True, timeout=RUN_TIMEOUT_S)
                    elapsed = time.perf_counter() - start
                    if proc.returncode != 0:
                        raise SystemExit("perf_gate: %s run failed for %s (rc=%d):\n%s"
                                         % (backend, kernel, proc.returncode,
                                            proc.stderr[-500:]))
                    outputs.setdefault(backend, proc.stdout)
                    if proc.stdout != outputs[backend]:
                        raise SystemExit("perf_gate: %s output changed between runs" % kernel)
                    measured[kernel][backend]["_times"].append(round(elapsed, 3))
            if outputs.get("c") != outputs.get("native"):
                raise SystemExit("perf_gate: %s outputs differ between backends: %r vs %r"
                                 % (kernel, outputs.get("c"), outputs.get("native")))
            for backend in BACKENDS:
                times = measured[kernel][backend].pop("_times")
                measured[kernel][backend]["run_s"] = min(times)
                measured[kernel][backend]["runs_s"] = times
    return measured


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--compiler", default=None)
    parser.add_argument("--out", default=None, help="write measured JSON here (artifact)")
    parser.add_argument("--write-baseline", action="store_true",
                        help="merge this OS slice into scripts/baselines/perf.json")
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if args.self_test:
        return self_test()

    key = os_key()
    compiler = resolve_compiler(args.compiler)
    measured = measure(compiler, args.runs)
    for kernel in KERNELS:
        for backend in BACKENDS:
            m = measured[kernel][backend]
            print("%s/%s build=%.3fs emit=%s bytes=%d run_min=%.3fs runs=%s"
                  % (kernel, backend, m["build_s"],
                     ("%.3fs" % m["emit_s"]) if "emit_s" in m else "-",
                     m.get("bytes", 0), m["run_s"], m["runs_s"]))

    if args.out:
        Path(args.out).write_text(json.dumps({key: measured}, indent=1) + "\n", encoding="utf-8")

    baseline = {}
    if BASELINE.exists():
        baseline = json.loads(BASELINE.read_text(encoding="utf-8"))
    if args.write_baseline:
        baseline[key] = measured
        BASELINE.write_text(json.dumps(baseline, indent=1, sort_keys=True) + "\n", encoding="utf-8")
        print("perf-gate: baseline written for %s" % key)

    base_os = baseline.get(key) if isinstance(baseline, dict) else None
    if not base_os:
        print("perf-gate: no baseline for %s yet (report only)" % key)
        print("Finished perf-gate: OK")
        return 0
    failures = compare(base_os, measured)
    for line in failures:
        print("REGRESSION " + line)
    if failures:
        print("Finished perf-gate: FAIL (%d)" % len(failures))
        return 1
    print("Finished perf-gate: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
