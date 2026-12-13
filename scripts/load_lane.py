"""Report-tier CI load lane: RPS/p99 of a 64-route service, logs on/off.

Builds a generated service with --routes GET routes that answer the
same tiny body, then measures it with admission_gate's stdlib load
generator (scripts/admission_gate.py, subcommand `load`) in two arms:
the default build (request logging compiled in) and a build with
ORBIT_LOGS=0. Both arms compile with ORBIT_ADMISSION=0: at the
default 50 rps/IP the admission buckets would cap the measurement at
the limiter (98% 429s in the first smoke), not at the request path
this lane exists to measure -- parse, routing, handler, ledger.
Admission's own cost is measured by the live gates and, later, by a
paced arm. Each arm runs --runs times; the lane prints per-arm
median RPS and p99 with their spread across runs, and writes the
full reports as JSON when --out is given.

Report tier only (gate_registry tier 99): this lane measures, it
does not gate. Numbers count only from CI on ephemeral runners, like
perf_gate; a local run is a smoke test of the harness, never
evidence. There is intentionally no pass/fail threshold here yet --
bands come after the variance of this shape is measured.

Usage:
  python3 scripts/load_lane.py [--compiler PATH] [--routes N]
                               [--runs N] [--duration S] [--out PATH]
  python3 scripts/load_lane.py --self-test
"""

import argparse
import http.client
import json
import os
import socket
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
if str(ROOT / "scripts") not in sys.path:
    sys.path.insert(0, str(ROOT / "scripts"))

import admission_gate  # noqa: E402
import perf_gate  # noqa: E402


def aggregate(reports):
    """Median and spread of rps/p99 across load reports. Empty is an error."""
    if not reports:
        raise ValueError("aggregate: no reports")
    rps = [r["rps"] for r in reports]
    p99 = [r["p99_ms"] for r in reports]
    return {
        "runs": len(reports),
        "completed": sum(r["completed"] for r in reports),
        "transport_errors": sum(r["transport_errors"] for r in reports),
        "rps_median": round(statistics.median(rps), 1),
        "rps_min": min(rps),
        "rps_max": max(rps),
        "p99_ms_median": round(statistics.median(p99), 3),
        "p99_ms_min": min(p99),
        "p99_ms_max": max(p99),
    }


def gen_program(routes):
    lines = []
    for i in range(routes):
        lines.append('route GET "/r%d" {' % i)
        lines.append('    return ok 200 "ok"')
        lines.append("}")
        lines.append("")
    return "\n".join(lines)


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


def wait_ready(port, timeout_s=20.0):
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        try:
            conn = http.client.HTTPConnection("127.0.0.1", port, timeout=2)
            conn.request("GET", "/r0")
            resp = conn.getresponse()
            resp.read()
            conn.close()
            if resp.status == 200:
                return True
        except OSError:
            time.sleep(0.1)
    return False


def build_arm(compiler, src, exe, logs_off):
    env = dict(os.environ)
    env["ORBIT_ADMISSION"] = "0"
    if logs_off:
        env["ORBIT_LOGS"] = "0"
    proc = subprocess.run(
        [compiler, "build", str(src), "--backend=c", "-o", str(exe), "--quiet"],
        capture_output=True, text=True, cwd=str(ROOT), timeout=600, env=env)
    if proc.returncode != 0:
        raise SystemExit("load_lane: build failed (logs_off=%s):\n%s\n%s"
                         % (logs_off, proc.stdout[-800:], proc.stderr[-800:]))


def run_arm(compiler, src, tmp, logs_off, routes, runs, duration):
    label = "logs_off" if logs_off else "logs_on"
    exe = Path(tmp) / ("svc-%s.exe" % label)
    build_arm(compiler, src, exe, logs_off)
    port = free_port()
    server = subprocess.Popen([str(exe), str(port)],
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    reports = []
    try:
        if not wait_ready(port):
            raise SystemExit("load_lane: %s server never answered on port %d"
                             % (label, port))
        for r in range(runs):
            out_json = Path(tmp) / ("%s-run%d.json" % (label, r))
            rc = admission_gate.load_main([
                "--host", "127.0.0.1", "--port", str(port),
                "--path", "/r0", "--route-count", str(routes),
                "--connections", "8", "--duration", str(duration),
                "--warmup", "0.5", "--json", str(out_json)])
            if rc != 0:
                raise SystemExit("load_lane: load run %d (%s) rc=%d"
                                 % (r, label, rc))
            reports.append(json.loads(out_json.read_text(encoding="utf-8")))
    finally:
        server.terminate()
        try:
            server.wait(timeout=5)
        except subprocess.TimeoutExpired:
            server.kill()
    agg = aggregate(reports)
    print("%s: runs=%d completed=%d rps_median=%.1f (min %.1f max %.1f) "
          "p99_median=%.3fms (min %.3f max %.3f) transport=%d"
          % (label, agg["runs"], agg["completed"], agg["rps_median"],
             agg["rps_min"], agg["rps_max"], agg["p99_ms_median"],
             agg["p99_ms_min"], agg["p99_ms_max"], agg["transport_errors"]))
    return agg


def self_test():
    checks = 0
    total = 3
    reps = [{"rps": 100.0, "p99_ms": 1.0, "completed": 10, "transport_errors": 0},
            {"rps": 300.0, "p99_ms": 3.0, "completed": 30, "transport_errors": 1},
            {"rps": 200.0, "p99_ms": 2.0, "completed": 20, "transport_errors": 0}]
    agg = aggregate(reps)
    assert agg["runs"] == 3 and agg["rps_median"] == 200.0, agg
    checks += 1
    assert agg["p99_ms_median"] == 2.0 and agg["rps_min"] == 100.0, agg
    checks += 1
    try:
        aggregate([])
        raise AssertionError("empty aggregate must raise")
    except ValueError:
        checks += 1
    print("Finished load-lane self-test: %d/%d" % (checks, total))
    return 0 if checks == total else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--compiler", default=None)
    parser.add_argument("--routes", type=int, default=64)
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--duration", type=float, default=3.0)
    parser.add_argument("--out", default=None)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if args.self_test:
        return self_test()
    compiler = perf_gate.resolve_compiler(args.compiler)
    result = {"routes": args.routes, "arms": {}}
    with tempfile.TemporaryDirectory(prefix="load-lane-") as tmp:
        src = Path(tmp) / "many_routes.orb"
        src.write_text(gen_program(args.routes), encoding="utf-8")
        for logs_off in (False, True):
            label = "logs_off" if logs_off else "logs_on"
            result["arms"][label] = run_arm(
                compiler, src, tmp, logs_off, args.routes, args.runs, args.duration)
    if args.out:
        Path(args.out).write_text(json.dumps(result, indent=1, sort_keys=True) + "\n",
                                  encoding="utf-8")
        print("load-lane: wrote %s" % args.out)
    print("Finished load-lane: OK")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
