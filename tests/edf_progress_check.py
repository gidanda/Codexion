"""Check EDF progress against independently validated feasible schedules."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import subprocess

from scheduler_check import command, verify


ROOT = Path(__file__).resolve().parents[1]
SOURCES = ["main", "config", "coders", "simulation", "dongles", "actions",
           "perform_action", "action_time", "dongle_access", "monitor", "heap",
           "requests", "initial_requests"]
FLAGS = ["cc", "-Wall", "-Wextra", "-Werror", "-pthread", "-Iincludes"]


def build(output, mode):
    flags = FLAGS + (["-g", "-fsanitize=address,undefined"]
                     if mode == "audit-asan" else [])
    objects = []
    for source in SOURCES:
        macros = []
        if source == "dongle_access" and mode.startswith("audit"):
            macros = ["-Dregister_coder_request=audit_register_request",
                      "-Dremove_request_locked=audit_remove_request_locked"]
        if mode == "wake-control" and source == "perform_action":
            macros = ["-Dpthread_cond_broadcast=quiet_compile_broadcast"]
        if mode == "wake-control" and source == "requests":
            macros = ["-Dpthread_cond_broadcast=quiet_request_broadcast"]
        obj = output / f"{mode}-{source}.o"
        command(flags + macros + ["-c", f"src/{source}.c", "-o", str(obj)])
        objects.append(str(obj))
    executable = output / f"edf-{mode}"
    extras = ["tests/scheduler_audit.c"] if mode.startswith("audit") else []
    if mode == "wake-control":
        extras = ["tests/edf_wake_control.c"]
    command(flags + objects + extras
            + ["-o", str(executable)])
    return executable


def feasible_schedule(numbers):
    count, burnout, compile_ms, debug_ms, refactor_ms, required, cooldown = numbers
    assert count >= 2 and required > 0
    if count % 2:
        groups = [list(range(1, count, 2)), list(range(2, count, 2)), [count]]
    else:
        groups = [list(range(1, count + 1, 2)), list(range(2, count + 1, 2))]
    slot = max(compile_ms + cooldown,
               math.ceil((compile_ms + debug_ms + refactor_ms) / len(groups)))
    period = len(groups) * slot
    assert period <= burnout
    ready = [0] * count
    last_start = [0] * count
    dongle_free = [0] * count
    for cycle in range(required):
        for group_index, group in enumerate(groups):
            now = cycle * period + group_index * slot
            for coder in group:
                index = coder - 1
                assert now >= ready[index] and now <= last_start[index] + burnout
                for dongle in (index, (index + 1) % count):
                    assert dongle_free[dongle] <= now
                    dongle_free[dongle] = now + compile_ms + cooldown
                last_start[index] = now
                ready[index] = now + compile_ms + debug_ms + refactor_ms
    stop = (required - 1) * period + (len(groups) - 1) * slot + compile_ms
    assert all(stop <= start + burnout for start in last_start)
    return {"groups": groups, "slot_ms": slot, "start_gap_ms": period,
            "burnout_ms": burnout, "gap_margin_ms": burnout - period,
            "rounds": required, "ideal_finish_ms": stop}


def parameter_cases():
    cases = []
    counts = (2, 3, 4, 5, 6, 7, 9, 16, 31, 32, 63, 64, 127, 128)
    profiles = [("compile", 2, 0, 0, 0), ("mixed", 10, 7, 11, 4),
                ("cooldown", 5, 0, 0, 20), ("phases", 5, 25, 20, 0)]
    for count in counts:
        for name, compile_ms, debug_ms, refactor_ms, cooldown in profiles:
            colors = 2 if count % 2 == 0 else 3
            slot = max(compile_ms + cooldown,
                       math.ceil((compile_ms + debug_ms + refactor_ms) / colors))
            burnout = max(100, colors * slot + 60)
            cases.append((f"matrix-{count}-{name}",
                          [count, burnout, compile_ms, debug_ms, refactor_ms,
                           12 if name == "compile" else 10, cooldown], 1))
    for count in (2, 3, 5, 16, 64, 128):
        cases.append((f"zero-{count}", [count, 500, 0, 0, 0, 30, 0], 1))
    for count in (4, 5, 7, 32):
        cases.append((f"long-{count}", [count, 150, 10, 7, 11, 100, 4], 1))
    cases += [("old-four-20", [4, 70, 20, 0, 0, 50, 0], 2),
              ("old-four-50", [4, 170, 50, 0, 0, 30, 0], 2)]
    for count in (5, 7, 9):
        cases.append((f"odd-tight-{count}", [count, 100, 20, 0, 0, 40, 0], 2))
    return cases


def log_metrics(stdout, count):
    previous = [0] * count
    maximum = 0
    for line in stdout.splitlines():
        now, coder, message = line.split(" ", 2)
        if message == "is compiling":
            index = int(coder) - 1
            maximum = max(maximum, int(now) - previous[index])
            previous[index] = int(now)
    return {"max_start_gap_ms": maximum}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path,
                        default=Path("/tmp/codexion-edf-progress-final"))
    parser.add_argument("--suite", choices=("all", "matrix", "long"), default="all")
    parser.add_argument("--case", action="append", dest="selected_cases")
    parser.add_argument("--mode", action="append",
                        choices=("plain", "audit", "audit-asan", "wake-control"))
    parser.add_argument("--repetitions", type=int)
    parser.add_argument("--burnout", type=int)
    options = parser.parse_args()
    output = options.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    cases = parameter_cases()
    if options.suite == "matrix":
        cases = [case for case in cases if case[0].startswith(("matrix-", "zero-"))]
    if options.suite == "long":
        cases = [case for case in cases if not case[0].startswith(("matrix-", "zero-"))]
    if options.selected_cases:
        cases = [case for case in cases if case[0] in options.selected_cases]
        assert len(cases) == len(set(options.selected_cases)), "Unknown case name"
    assert cases and (options.repetitions is None or options.repetitions > 0)
    if options.burnout is not None:
        assert options.burnout >= 0
        cases = [(name, [numbers[0], options.burnout, *numbers[2:]], repeats)
                 for name, numbers, repeats in cases]
    report = {"suite": options.suite, "rows": [], "witnesses": {},
              "source_sha256": {f"src/{name}.c": hashlib.sha256(
                  (ROOT / f"src/{name}.c").read_bytes()).hexdigest() for name in SOURCES},
              "limits": "Finite tests; witness omits OS delays. Audit adds overhead.",
              "wake_control": "Experimental binary; omits compile/grant broadcasts only."
                              " Product sources unchanged."}
    for name, numbers, _ in cases:
        report["witnesses"][name] = feasible_schedule(numbers)
    executables = {mode: build(output, mode)
                   for mode in (options.mode or ("plain", "audit", "audit-asan"))}
    for name, numbers, repeats in cases:
        modes = ["plain", "audit"]
        if name in ("old-four-20", "old-four-50", "long-4", "long-5", "long-7",
                    "long-32", "matrix-3-mixed", "matrix-128-cooldown"):
            modes.append("audit-asan")
        if options.mode:
            modes = options.mode
        for mode in modes:
            actual_repeats = options.repetitions or (repeats if mode != "audit-asan" else 1)
            for repeat in range(actual_repeats):
                args = [*numbers, "edf"]
                prefix = output / f"{name}-{mode}-{repeat}"
                result = subprocess.run([str(executables[mode]), *map(str, args)],
                                        capture_output=True, text=True, timeout=45)
                prefix.with_suffix(".log").write_text(result.stdout)
                prefix.with_suffix(".audit").write_text(result.stderr)
                row = {"name": name, "args": args, "mode": mode, "repeat": repeat,
                       "log": str(prefix.with_suffix(".log"))}
                try:
                    assert result.returncode == 0, result.stderr
                    observed = verify(result.stdout, result.stderr, numbers)
                    row.update(observed)
                    row.update(log_metrics(result.stdout, numbers[0]))
                    row["outcome"] = "burnout" if observed["burnout"] else "done"
                except AssertionError as error:
                    row["outcome"] = "error"
                    row["error"] = str(error)
                report["rows"].append(row)
                (output / "report.json").write_text(json.dumps(report, indent=2))
            observed_modes = [row["outcome"] for row in report["rows"]
                              if row["name"] == name and row["mode"] == mode]
            print(f"{name} {mode}: {', '.join(observed_modes)}", flush=True)
    report["totals"] = {outcome: sum(row["outcome"] == outcome for row in report["rows"])
                        for outcome in ("done", "burnout", "error")}
    (output / "report.json").write_text(json.dumps(report, indent=2))
    print(f"{report['totals']} Report: {output / 'report.json'}", flush=True)
    return int(report["totals"]["burnout"] > 0 or report["totals"]["error"] > 0)


if __name__ == "__main__":
    raise SystemExit(main())
