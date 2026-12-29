"""Compare one/two condition channels with identical notification reduction."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess

from boundary_check import MACROS as RESOURCE_MACROS
from edf_progress_check import SOURCES, FLAGS, feasible_schedule, log_metrics
from scheduler_check import command, verify
from concurrency_check import check_log
from time_check import observe


ROOT = Path(__file__).resolve().parents[1]
HOOKS = {
    "coders": {"init_sim": "experiment_init_sim", "destroy_sim": "experiment_destroy_sim"},
    "simulation": {"pthread_cond_wait": "experiment_control_wait",
                   "pthread_cond_broadcast": "experiment_control_broadcast"},
    "action_time": {"pthread_cond_wait": "experiment_control_wait",
                    "pthread_cond_timedwait": "experiment_control_timedwait"},
    "initial_requests": {"pthread_cond_wait": "experiment_resource_wait",
                         "pthread_cond_broadcast": "experiment_resource_broadcast"},
    "dongle_access": {"wait_dongle_change_locked": "experiment_resource_wait_change_locked",
                      "pthread_cond_broadcast": "experiment_resource_broadcast"},
    "requests": {"pthread_cond_broadcast": "experiment_quiet_request"},
    "perform_action": {"pthread_cond_broadcast": "experiment_quiet_compile"},
    "monitor": {"pthread_cond_broadcast": "experiment_control_broadcast",
                "printf": "experiment_burnout_printf"},
}


def build(output, mode):
    flags = FLAGS + ([] if mode == "plain" else ["-g", "-fsanitize=address,undefined"])
    base = dict(item.split("=", 1) for item in RESOURCE_MACROS) if mode == "resource" else {}
    objects = []
    for source in SOURCES:
        if source == "main" and mode == "resource":
            continue
        macros = {**base, **HOOKS.get(source, {})}
        obj = output / f"{mode}-{source}.o"
        command(flags + [f"-D{k}={v}" for k, v in macros.items()]
                + ["-c", f"src/{source}.c", "-o", str(obj)])
        objects.append(str(obj))
    hooks = output / f"{mode}-experiment.o"
    macros = []
    if mode == "resource":
        for name in ("pthread_cond_init", "pthread_cond_destroy", "pthread_cond_wait",
                     "pthread_cond_timedwait"):
            macros.append(f"-D{name}={base[name]}")
        macros.append("-Ddestroy_sim=audit_destroy_sim")
    command(flags + macros + ["-c", "tests/condition_experiment.c", "-o", str(hooks)])
    objects.append(str(hooks))
    executable = output / f"conditions-{mode}"
    command(flags + objects + (["tests/resource_audit.c"] if mode == "resource" else [])
            + ["-o", str(executable)])
    if mode == "asan":
        stop = output / "stop-channels"
        command(flags + [obj for obj in objects if obj != str(output / "asan-main.o")]
                + ["tests/condition_stop_test.c", "-o", str(stop)])
    return executable


def read_records(stderr):
    return [json.loads(line) for line in stderr.splitlines()]


def run(args, variant, prefix, observed=False):
    # The controller runs variants sequentially, alternating their order.
    previous = os.environ.get("CODEXION_CONDITIONS")
    os.environ["CODEXION_CONDITIONS"] = variant
    try:
        if observed:
            stdout, stderr, received = observe([str(item) for item in args])
        else:
            result = subprocess.run([str(item) for item in args], cwd=ROOT,
                                    capture_output=True, text=True, timeout=15,
                                    env={**os.environ, "UBSAN_OPTIONS": "halt_on_error=1"})
            stdout, stderr, received = result.stdout, result.stderr, None
            assert result.returncode == 0, (prefix, stderr)
    finally:
        if previous is None:
            os.environ.pop("CODEXION_CONDITIONS", None)
        else:
            os.environ["CODEXION_CONDITIONS"] = previous
    prefix.with_suffix(".log").write_text(stdout)
    prefix.with_suffix(".jsonl").write_text(stderr)
    return stdout, read_records(stderr), received


def observation(stdout, records, received, args):
    metrics = next(item for item in records if item.get("kind") == "conditions")
    result = verify(stdout, "", args[:-1])
    result.update(log_metrics(stdout, args[0]))
    result["metrics"] = metrics
    result["outcome"] = "burnout" if result["burnout"] else "done"
    if result["burnout"]:
        burn = result["burnout"]
        due = burn["last_start_ms"] + args[1] + 1
        epoch_due = (metrics["start_ms"] + due) * 1000000
        result["monitor_timestamp_delay_ms"] = burn["time_ms"] - due
        result["victim_no_start_ms"] = burn["time_ms"] - burn["last_start_ms"]
        result["monitor_print_delay_ms"] = (metrics["burnout_print_ns"] - epoch_due) / 1e6
        result["delivery_delay_ms"] = (received - epoch_due) / 1e6
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path,
                        default=Path("/tmp/codexion-condition-compare"))
    parser.add_argument("--repetitions", type=int, default=20)
    parser.add_argument("--case", action="append", dest="selected_cases",
                        choices=("127-mixed", "128-compile", "128-mixed"))
    options = parser.parse_args()
    assert options.repetitions > 0
    output = options.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    programs = {mode: build(output, mode) for mode in ("plain", "asan", "resource")}
    report = {"rows": [], "checks": [], "source_sha256": {
        f"src/{name}.c": hashlib.sha256((ROOT / f"src/{name}.c").read_bytes()).hexdigest()
        for name in SOURCES}}

    def save():
        (output / "report.json").write_text(json.dumps(report, indent=2))

    cases = [("127-mixed", [127, 102, 10, 7, 11, 10, 4, "edf"]),
             ("128-compile", [128, 100, 2, 0, 0, 12, 0, "edf"]),
             ("128-mixed", [128, 100, 10, 7, 11, 10, 4, "edf"])]
    if options.selected_cases:
        cases = [case for case in cases if case[0] in options.selected_cases]
    for name, args in cases:
        feasible_schedule(args[:-1])
        for repeat in range(options.repetitions):
            for variant in (("one", "two") if repeat % 2 == 0 else ("two", "one")):
                prefix = output / f"compare-{name}-{variant}-{repeat}"
                stdout, records, received = run([programs["plain"], *args], variant,
                                                prefix, observed=True)
                row = {"name": name, "args": args, "variant": variant, "repeat": repeat,
                       **observation(stdout, records, received, args)}
                report["rows"].append(row)
                save()
        for variant in ("one", "two"):
            rows = [row for row in report["rows"]
                    if row["name"] == name and row["variant"] == variant]
            print(f"{name} {variant}: "
                  f"{sum(row['outcome'] == 'done' for row in rows)}/{len(rows)} done", flush=True)

    regressions = [("one-coder", [1, 10, 0, 0, 0, 1, 0], "burn"),
                   ("zero-deadline", [16, 0, 1000, 0, 0, 2, 0], "burn"),
                   ("compile-stop", [128, 20, 1000, 0, 0, 2, 0], "burn"),
                   ("debug-stop", [8, 20, 1, 1000, 0, 2, 0], "burn"),
                   ("refactor-stop", [8, 20, 1, 0, 1000, 2, 0], "burn"),
                   ("cooldown-stop", [8, 20, 1, 0, 0, 2, 1000], "burn"),
                   ("zero-actions", [128, 10000, 0, 0, 0, 3, 0], "done"),
                   ("odd-phases", [5, 10000, 5, 3, 4, 5, 2], "done")]
    for variant in ("one", "two"):
        for scheduler in ("fifo", "edf"):
            for name, numbers, expected in regressions:
                args = [*numbers, scheduler]
                stdout, records, _ = run([programs["asan"], *args], variant,
                                        output / f"asan-{name}-{variant}-{scheduler}")
                check_log(stdout, args, expected)
                assert records[0]["kind"] == "conditions"
                report["checks"].append({"name": name, "variant": variant,
                                          "scheduler": scheduler, "passed": True})
        stdout, records, _ = run([output / "stop-channels"], variant,
                                output / f"stop-channels-{variant}")
        assert not stdout and records[0]["kind"] == "conditions"
        report["checks"].append({"name": "all-wait-roles-stop", "variant": variant,
                                  "passed": True})
        faults = [("malloc", n) for n in range(1, 4)]
        faults += [("mutex_init", n) for n in range(1, 11)]
        faults += [("cond_init", n) for n in range(1, 3 if variant == "two" else 2)]
        faults += [("create", n) for n in range(1, 10)]
        faults += [("gettimeofday", 1), ("clock_gettime", 1), ("clock_gettime", 10),
                   ("cond_wait", 1), ("cond_timedwait", 1)]
        for fault, position in faults:
            stdout, records, _ = run([programs["resource"], fault, position,
                                      8, 10000, 5, 1, 1, 2, 0, "edf"], variant,
                                     output / f"fault-{variant}-{fault}-{position}")
            audit = next(item for item in records if "fault_hit" in item)
            assert audit["fault_hit"] == 1 and audit["live_allocations"] == 0
            assert audit["conditions"] == audit["conditions_destroyed"]
            assert audit["threads"] == audit["joined"]
            report["checks"].append({"name": fault, "position": position,
                                      "variant": variant, "passed": True, "audit": audit})
        # Normal cleanup is audited separately from timing-sensitive comparisons.
        for numbers in ([1, 0, 0, 0, 0, 1, 0], [8, 10000, 0, 0, 0, 3, 0],
                        [128, 20, 1000, 0, 0, 2, 0]):
            stdout, records, _ = run([programs["resource"], "none", 0, *numbers, "edf"],
                                     variant, output / f"cleanup-{variant}-{numbers[0]}")
            audit = next(item for item in records if "fault_hit" in item)
            assert audit["conditions"] == (2 if variant == "two" else 1)
            assert audit["live_allocations"] == 0 and audit["threads"] == audit["joined"]
            report["checks"].append({"name": "normal-cleanup", "variant": variant,
                                      "passed": True, "audit": audit})
        print(f"{variant}: stop, ASan/UBSan and resource cleanup checks passed.", flush=True)
        save()
    report["totals"] = {variant: {
        "runs": sum(row["variant"] == variant for row in report["rows"]),
        "burnout": sum(row["variant"] == variant and row["outcome"] == "burnout"
                       for row in report["rows"])} for variant in ("one", "two")}
    save()
    print(f"{report['totals']} Report: {output / 'report.json'}", flush=True)
    return int(any(item["burnout"] for item in report["totals"].values()))


if __name__ == "__main__":
    raise SystemExit(main())
