"""Reproduce FIFO/EDF order audits and parameter-feasible EDF counterexamples."""
import argparse
import json
from pathlib import Path
import re
import subprocess


ROOT = Path(__file__).resolve().parents[1]
from build_support import SOURCES

COMMON = [name for name in SOURCES if name not in ("dongle_access", "dongle_release")]


def command(args):
    subprocess.run(args, cwd=ROOT, check=True, capture_output=True, text=True)


def build(output, sanitized):
    flags = ["cc", "-Wall", "-Wextra", "-Werror", "-pthread", "-Iincludes"]
    flags += ["-g", "-fsanitize=address,undefined"] if sanitized else ["-O2"]
    suffix = "asan" if sanitized else "plain"
    objects = []
    for source in ("dongle_access", "dongle_release"):
        obj = output / f"{source}-{suffix}.o"
        command(flags + ["-Dregister_coder_request=audit_register_request",
                         "-Dremove_request_locked=audit_remove_request_locked",
                         "-c", f"src/{source}.c", "-o", str(obj)])
        objects.append(str(obj))
    exe = output / f"audited-{suffix}"
    command(flags + ["tests/scheduler_audit.c", *objects]
            + [f"src/{name}.c" for name in COMMON] + ["-o", str(exe)])
    return exe


def verify(stdout, stderr, args):
    pending = {}
    registered = []
    registered_coders = []
    grants = 0
    for line in stderr.splitlines():
        match = re.fullmatch(r"(request|grant|cancel) (\d+) (\d+) (-?\d+)", line)
        assert match, f"audit/sanitizer failure: {line}"
        action, number, coder, deadline = match.groups()
        number, coder, deadline = int(number), int(coder), int(deadline)
        if action == "request":
            assert number not in pending
            pending[number] = (coder, deadline)
            registered.append(number)
            registered_coders.append(coder)
        else:
            assert pending.pop(number) == (coder, deadline)
            grants += action == "grant"
    assert not pending, f"pending requests after termination: {pending}"
    assert registered == list(range(len(registered)))
    count = args[0]
    initial_order = list(range(1, count + 1, 2)) + list(range(2, count + 1, 2))
    assert registered_coders[:count] == initial_order[:len(registered_coders)]
    starts = {coder: 0 for coder in range(1, args[0] + 1)}
    last_start = dict(starts)
    phase = dict(starts)
    phases = ["has taken a dongle", "has taken a dongle", "is compiling",
              "is debugging", "is refactoring"]
    burnout = None
    for line in stdout.splitlines():
        match = re.fullmatch(r"(\d+) (\d+) (.*)", line)
        assert match and burnout is None, line
        now, coder, action = int(match[1]), int(match[2]), match[3]
        assert coder in starts
        if action == "burned out":
            assert now > last_start[coder] + args[1]
            burnout = {"time_ms": now, "coder": coder,
                       "last_start_ms": last_start[coder]}
            continue
        assert action == phases[phase[coder]], line
        phase[coder] = (phase[coder] + 1) % len(phases)
        if action == "is compiling":
            assert now <= last_start[coder] + args[1], line
            last_start[coder] = now
            starts[coder] += 1
    if burnout is None:
        assert min(starts.values()) >= args[5], starts
    return {"burnout": burnout, "starts": starts, "grants": grants,
            "registered": len(registered)}


def feasible_four_coder_witness(args):
    """Check a periodic opposite-pair schedule for the two four-coder cases."""
    n, burnout, compile_ms, debug_ms, refactor_ms, required, cooldown = args
    assert n == 4 and debug_ms == refactor_ms == cooldown == 0
    last = {coder: 0 for coder in range(1, 5)}
    dongle_free = [0] * 4
    for cycle in range(required):
        for group, coders in enumerate(((1, 3), (2, 4))):
            now = (2 * cycle + group) * compile_ms
            for coder in coders:
                assert now <= last[coder] + burnout
                for dongle in ((coder - 1) % 4, coder % 4):
                    assert dongle_free[dongle] <= now
                    dongle_free[dongle] = now + compile_ms
                last[coder] = now
    return {"groups": [[1, 3], [2, 4]],
            "start_gap_ms": 2 * compile_ms,
            "burnout_ms": burnout, "checked_rounds": required}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path,
                        default=Path("/tmp/codexion-scheduler-check"))
    parser.add_argument("--repetitions", type=int, default=3)
    parser.add_argument("--suite", choices=("baseline", "extended"),
                        default="baseline")
    options = parser.parse_args()
    assert options.repetitions > 0
    output = options.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    executables = {False: build(output, False), True: build(output, True)}
    cases = [
        ("two", [2, 200, 10, 5, 5, 8, 0], False),
        ("odd-three", [3, 250, 10, 2, 3, 8, 3], False),
        ("four", [4, 300, 10, 0, 0, 12, 0], False),
        ("odd-five", [5, 350, 10, 1, 1, 12, 2], False),
        ("eight", [8, 500, 10, 2, 2, 8, 3], False),
        ("sixteen", [16, 1500, 10, 5, 5, 6, 5], False),
        ("four-tight-20", [4, 70, 20, 0, 0, 10, 0], True),
        ("four-tight-50", [4, 170, 50, 0, 0, 8, 0], True),
    ]
    if options.suite == "extended":
        cases = [
            ("odd-five-tight", [5, 100, 20, 0, 0, 20, 0], False),
            ("odd-seven-tight", [7, 100, 20, 0, 0, 20, 0], False),
            ("odd-nine-tight", [9, 100, 20, 0, 0, 20, 0], False),
            ("four-long", [4, 70, 20, 0, 0, 50, 0], True),
            ("four-phases", [4, 90, 15, 7, 11, 30, 4], False),
            ("seven-phases", [7, 120, 15, 7, 8, 25, 5], False),
        ]
    report = {"suite": options.suite, "ordering_violations": 0,
              "cases": [], "edf_liveness_pass": True,
              "limits": "Finite tests; OS timing affects outcomes. Audits add overhead."}
    for name, args, tight in cases:
        for scheduler in ("fifo", "edf"):
            for sanitized in (False, True):
                row = {"name": name, "args": args, "scheduler": scheduler,
                       "sanitized": sanitized, "done": 0, "burned_out": 0}
                if tight:
                    row["feasible_witness"] = feasible_four_coder_witness(args)
                for repeat in range(options.repetitions):
                    result = subprocess.run(
                        [str(executables[sanitized]), *map(str, args), scheduler],
                        capture_output=True, text=True, timeout=15)
                    prefix = output / f"{name}-{scheduler}-{sanitized}-{repeat}"
                    assert result.returncode == 0, result.stderr
                    try:
                        observed = verify(result.stdout, result.stderr, args)
                    except AssertionError:
                        prefix.with_suffix(".log").write_text(result.stdout)
                        prefix.with_suffix(".audit").write_text(result.stderr)
                        raise
                    burned = observed["burnout"] is not None
                    row["burned_out" if burned else "done"] += 1
                    if burned:
                        prefix.with_suffix(".log").write_text(result.stdout)
                        prefix.with_suffix(".audit").write_text(result.stderr)
                        row.setdefault("example", str(prefix.with_suffix(".log")))
                        row.setdefault("burnout", observed["burnout"])
                        if scheduler == "edf":
                            report["edf_liveness_pass"] = False
                report["cases"].append(row)
                print(f"{name} {scheduler} asan={sanitized}: "
                      f"done={row['done']} burnout={row['burned_out']}", flush=True)
                (output / "report.json").write_text(json.dumps(report, indent=2))
    print(f"Report: {output / 'report.json'}", flush=True)
    return 0 if report["edf_liveness_pass"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
