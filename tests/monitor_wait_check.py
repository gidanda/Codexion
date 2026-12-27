"""Compare native condition waits with an explicitly separated control mode."""
import argparse
import errno
import json
import os
from pathlib import Path
import statistics
import subprocess


ROOT = Path(__file__).resolve().parents[1]
SOURCES = ["main", "config", "coders", "simulation", "dongles", "actions",
           "perform_action", "action_time", "dongle_access", "monitor", "heap",
           "requests", "initial_requests"]
FLAGS = ["cc", "-Wall", "-Wextra", "-Werror", "-pthread", "-Iincludes"]


def command(args):
    result = subprocess.run(args, cwd=ROOT, capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(result.stderr)


def build(output):
    objects = []
    for name in SOURCES:
        macros = ["pthread_mutex_lock=probe_mutex_lock",
                  "pthread_mutex_unlock=probe_mutex_unlock",
                  "pthread_cond_wait=probe_cond_wait",
                  "pthread_cond_timedwait=probe_cond_timedwait",
                  "pthread_cond_broadcast=probe_cond_broadcast"]
        if name == "coders":
            macros += ["init_sim=probe_init_sim", "destroy_sim=probe_destroy_sim",
                       "monitor_routine=probe_monitor_routine"]
        if name == "monitor":
            macros += ["wait_dongle_change_locked=probe_monitor_wait",
                       "printf=probe_burnout_printf"]
        obj = output / f"{name}.o"
        command(FLAGS + [f"-D{macro}" for macro in macros]
                + ["-c", f"src/{name}.c", "-o", str(obj)])
        objects.append(str(obj))
    executable = output / "monitor-wait-probe"
    command(FLAGS + objects + ["tests/monitor_wait_probe.c", "-o", str(executable)])
    return executable


def summarize(rows):
    summary = {}
    for mode in ("native", "split"):
        selected = [row for row in rows if row["mode"] == mode]
        values = {"runs": len(selected),
                  "print_over_10ms": sum(row["print_delay_ms"] > 10
                                         for row in selected),
                  "final_timeouts": sum(bool(row["final_wait"])
                                        and row["final_wait"]["result"]
                                        == errno.ETIMEDOUT for row in selected)}
        for key in ("print_delay_ms", "return_delay_ms", "other_hold_ms",
                    "wake_delay_ms", "relock_ms", "after_return_ms"):
            samples = [row[key] for row in selected if key in row]
            if samples:
                values[key] = {"min": min(samples),
                               "median": statistics.median(samples),
                               "max": max(samples)}
        summary[mode] = values
    return summary


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path,
                        default=Path("/tmp/codexion-monitor-wait-check"))
    parser.add_argument("--repetitions", type=int, default=5)
    options = parser.parse_args()
    assert options.repetitions > 0
    output = options.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    executable = build(output)
    cases = [("single", [1, 30, 5, 5, 5, 1, 0]),
             ("four-compile", [4, 30, 1000, 0, 0, 2, 0]),
             ("four-cooldown", [4, 30, 1, 0, 0, 2, 1000]),
             ("sixteen", [16, 30, 1000, 0, 0, 2, 0]),
             ("sixtyfour", [64, 30, 1000, 0, 0, 2, 0]),
             ("one28", [128, 30, 1000, 0, 0, 2, 0])]
    report = {"rows": [], "note": "split is a diagnostic control, not native internals"}
    for name, args in cases:
        for scheduler in ("fifo", "edf"):
            for mode in ("native", "split"):
                for repeat in range(options.repetitions):
                    result = subprocess.run(
                        [str(executable), *map(str, args), scheduler],
                        env={**os.environ, "CODEXION_WAIT_PROBE_MODE": mode},
                        capture_output=True, text=True, timeout=15)
                    prefix = output / f"{name}-{scheduler}-{mode}-{repeat}"
                    prefix.with_suffix(".log").write_text(result.stdout)
                    prefix.with_suffix(".jsonl").write_text(result.stderr)
                    assert result.returncode == 0, result.stderr
                    assert result.stdout.splitlines()[-1].endswith("burned out")
                    records = [json.loads(line) for line in result.stderr.splitlines()]
                    summary = records[0]
                    assert summary["kind"] == "summary" and summary["burn_due_ns"]
                    waits = [row for row in records[1:]
                             if row["deadline_real"] == summary["burn_due_ns"]]
                    final = waits[-1] if waits else None
                    row = {"name": name, "args": args, "scheduler": scheduler,
                           "mode": mode, "repeat": repeat, "final_wait": final,
                           "print_delay_ms": (summary["burn_begin_ns"]
                                              - summary["burn_due_ns"]) / 1e6}
                    if final:
                        row["return_delay_ms"] = (final["end_real"]
                                                  - final["deadline_real"]) / 1e6
                        row["other_hold_ms"] = final["other_hold_ns"] / 1e6
                        row["after_return_ms"] = (summary["burn_begin_ns"]
                                                  - final["end_real"]) / 1e6
                        if mode == "split":
                            row["wake_delay_ms"] = (final["wake_real"]
                                                    - final["deadline_real"]) / 1e6
                            row["relock_ms"] = final["relock_ns"] / 1e6
                    report["rows"].append(row)
                    (output / "report.json").write_text(json.dumps(report, indent=2))
                print(f"{name} {scheduler} {mode}: {options.repetitions} runs.", flush=True)
    report["summary"] = summarize(report["rows"])
    (output / "report.json").write_text(json.dumps(report, indent=2))
    print(json.dumps(report["summary"], indent=2), flush=True)
    print(f"Report: {output / 'report.json'}", flush=True)


if __name__ == "__main__":
    main()
