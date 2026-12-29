"""Compare targeted resource wakeups and a retained compile-entry lock."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess

from boundary_check import MACROS as RESOURCE_MACROS
from condition_compare import HOOKS
from edf_progress_check import SOURCES, FLAGS, feasible_schedule, log_metrics
from scheduler_check import command, verify
from concurrency_check import check_log


ROOT = Path(__file__).resolve().parents[1]
VARIANTS = ("base", "neighbor", "joined")
EXTRA = {
    "coders": {"init_sim": "bench_init_sim", "destroy_sim": "bench_destroy_sim",
               "run_actions": "bench_run_actions", "monitor_routine": "bench_monitor_routine"},
    "simulation": {"pthread_cond_broadcast": "bench_control_broadcast"},
    "actions": {"take_dongles": "bench_take_dongles", "perform_action": "bench_perform_action",
                "release_dongles": "bench_release_dongles"},
    "dongle_access": {"pthread_cond_broadcast": "bench_resource_broadcast",
                      "wait_dongle_change_locked": "bench_resource_wait_change_locked",
                      "remove_request_locked": "bench_remove_request_locked"},
    "perform_action": {"can_compile_locked": "bench_can_compile_locked"},
    "monitor": {"pthread_cond_broadcast": "bench_control_broadcast"},
}


def build(output, mode):
    flags = FLAGS + ([] if mode == "plain" else ["-g", "-fsanitize=thread"]
                     if mode == "tsan" else ["-g", "-fsanitize=address,undefined"])
    base = dict(item.split("=", 1) for item in RESOURCE_MACROS) if mode == "resource" else {}
    objects = []
    for source in SOURCES:
        if source == "main" and mode == "resource":
            continue
        macros = {**base, **HOOKS.get(source, {}), **EXTRA.get(source, {}),
                  "pthread_mutex_lock": "bench_mutex_lock",
                  "pthread_mutex_unlock": "bench_mutex_unlock"}
        obj = output / f"{mode}-{source}.o"
        command(flags + [f"-D{k}={v}" for k, v in macros.items()]
                + ["-c", f"src/{source}.c", "-o", str(obj)])
        objects.append(str(obj))
    for name in ("condition_experiment", "contention_alternatives"):
        macros = []
        if mode == "resource":
            for api in ("pthread_cond_init", "pthread_cond_destroy", "pthread_cond_wait",
                        "pthread_cond_timedwait"):
                macros.append(f"-D{api}={base[api]}")
            if name == "condition_experiment":
                macros.append("-Ddestroy_sim=audit_destroy_sim")
        obj = output / f"{mode}-{name}.o"
        command(flags + macros + ["-c", f"tests/{name}.c", "-o", str(obj)])
        objects.append(str(obj))
    executable = output / f"alternatives-{mode}"
    command(flags + objects + (["tests/resource_audit.c"] if mode == "resource" else [])
            + ["-o", str(executable)])
    if mode == "asan":
        text = (ROOT / "tests/condition_stop_test.c").read_text()
        text = text.replace('t_sim\t*experiment_init_sim', 't_sim\t*bench_init_sim')
        text = text.replace('void\texperiment_destroy_sim', 'void\tbench_destroy_sim')
        text = text.replace('int\texperiment_resource_wait_change_locked',
                            'int\tbench_resource_wait_change_locked')
        text = text.replace('experiment_init_sim(&config)', 'bench_init_sim(&config)')
        text = text.replace('experiment_destroy_sim(simulation)', 'bench_destroy_sim(simulation)')
        text = text.replace('experiment_resource_wait_change_locked(simulation,',
                            'bench_resource_wait_change_locked(simulation,')
        text = text.replace('static t_sim\t*simulation;',
                            'void bench_set_coder(int id);\n\nstatic t_sim\t*simulation;')
        text = text.replace('assert(get_action_timing(60000,',
                            'if (role == 2 || role == 3)\n\t\tbench_set_coder(role - 1);\n'
                            '\tassert(get_action_timing(60000,')
        source = output / "stop-test.c"
        source.write_text(text)
        stop = output / "stop-alternatives"
        command(flags + [obj for obj in objects if obj != str(output / "asan-main.o")]
                + [str(source), "-o", str(stop)])
    return executable


def run(args, variant, prefix):
    result = subprocess.run([str(item) for item in args], cwd=ROOT,
                            env={**os.environ, "CODEXION_CONDITIONS": "two",
                                 "CODEXION_ALTERNATIVE": variant,
                                 "UBSAN_OPTIONS": "halt_on_error=1"},
                            capture_output=True, text=True, timeout=20)
    prefix.with_suffix(".log").write_text(result.stdout)
    prefix.with_suffix(".jsonl").write_text(result.stderr)
    assert result.returncode == 0, (prefix, result.stderr[-2000:])
    return result.stdout, [json.loads(line) for line in result.stderr.splitlines()]


def measure(stdout, records, args):
    observed = verify(stdout, "", args[:-1])
    observed.update(log_metrics(stdout, args[0]))
    stats = [item for item in records if item.get("kind") == "mutex_stats" and item["coder"] > 0]
    fields = ("calls", "total_ns", "over_1ms", "over_10ms", "compile_calls", "resource_waits",
              "grants", "starts", "handoff_total_ns", "rejected", "retained", "skipped")
    observed["mutex"] = {key: sum(row[key] for row in stats) for key in fields}
    for key in ("max_ns", "compile_max_ns", "handoff_max_ns", "rejected_max_ns"):
        observed["mutex"][key] = max(row[key] for row in stats)
    assert observed["mutex"]["starts"] == sum(observed["starts"].values())
    alternative = next(item for item in records if item.get("kind") == "alternative")
    observed["notification"] = alternative
    if alternative["variant"] == 2:
        assert observed["mutex"]["compile_calls"] == 0
        assert observed["mutex"]["retained"] == observed["mutex"]["skipped"]
    else:
        assert observed["mutex"]["retained"] == observed["mutex"]["skipped"] == 0
    conditions = next(item for item in records if item.get("kind") == "conditions")
    observed["conditions"] = conditions
    observed["outcome"] = "burnout" if observed["burnout"] else "done"
    if observed["burnout"]:
        burn = observed["burnout"]
        due = burn["last_start_ms"] + args[1] + 1
        observed["monitor_log_delay_ms"] = burn["time_ms"] - due
        observed["monitor_print_delay_ms"] = (conditions["burnout_print_ns"]
                                              - (conditions["start_ms"] + due) * 1000000) / 1e6
    return observed


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path,
                        default=Path("/tmp/codexion-contention-alternatives"))
    parser.add_argument("--repetitions", type=int, default=20)
    parser.add_argument("--extra-critical", type=int, default=50)
    parser.add_argument("--performance-only", action="store_true")
    parser.add_argument("--tsan-only", action="store_true")
    options = parser.parse_args()
    assert options.repetitions > 0 and options.extra_critical >= 0
    output = options.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    if options.tsan_only:
        executable = build(output, "tsan")
        from concurrency_check import PROBE
        source = output / "intentional-race.c"
        source.write_text(PROBE)
        command(FLAGS + ["-fsanitize=thread", str(source), "-o", str(output / "race-probe")])
        os.environ["TSAN_OPTIONS"] = "halt_on_error=1:exitcode=66:symbolize=0"
        positive = subprocess.run([str(output / "race-probe")], capture_output=True,
                                  text=True, timeout=15)
        (output / "race-probe.stderr").write_text(positive.stderr)
        assert positive.returncode != 0 and "ThreadSanitizer: data race" in positive.stderr
        cases = [([8, 10000, 1, 1, 1, 5, 1, "edf"], "done"),
                 ([128, 10000, 0, 0, 0, 3, 0, "edf"], "done"),
                 ([1, 10, 0, 0, 0, 1, 0, "edf"], "burn"),
                 ([128, 20, 1000, 0, 0, 2, 0, "edf"], "burn")]
        rows = []
        for variant in VARIANTS:
            for index, (args, expected) in enumerate(cases):
                stdout, _ = run([executable, *args], variant, output / f"tsan-{variant}-{index}")
                check_log(stdout, args, expected)
                rows.append({"variant": variant, "args": args, "passed": True})
            print(f"{variant}: TSan cases passed.", flush=True)
        (output / "report.json").write_text(json.dumps({"positive_control": True,
                                                        "checks": rows}, indent=2))
        return 0
    modes = ("plain",) if options.performance_only else ("plain", "asan", "resource")
    programs = {mode: build(output, mode) for mode in modes}
    report = {"rows": [], "checks": [], "monitor": [], "source_sha256": {
        f"src/{name}.c": hashlib.sha256((ROOT / f"src/{name}.c").read_bytes()).hexdigest()
        for name in SOURCES}}

    def save():
        (output / "report.json").write_text(json.dumps(report, indent=2))

    def finish():
        report["totals"] = {variant: {
            "runs": sum(row["variant"] == variant for row in report["rows"]),
            "burnout": sum(row["variant"] == variant and row["outcome"] == "burnout"
                           for row in report["rows"])} for variant in VARIANTS}
        save()
        print(f"{report['totals']} Report: {output / 'report.json'}", flush=True)
        return int(any(row["burnout"] for row in report["totals"].values())
                   or any(row["monitor_print_delay_ms"] > 10 for row in report["monitor"]))

    cases = [("127-mixed", [127, 102, 10, 7, 11, 10, 4, "edf"]),
             ("128-compile", [128, 100, 2, 0, 0, 12, 0, "edf"]),
             ("128-mixed", [128, 100, 10, 7, 11, 10, 4, "edf"])]
    orders = [("base", "neighbor", "joined"), ("neighbor", "joined", "base"),
              ("joined", "base", "neighbor"), ("joined", "neighbor", "base"),
              ("base", "joined", "neighbor"), ("neighbor", "base", "joined")]
    for name, args in cases:
        feasible_schedule(args[:-1])
        repeats = options.repetitions + (options.extra_critical if name == "128-compile" else 0)
        for repeat in range(repeats):
            for variant in orders[repeat % 6]:
                stdout, records = run([programs["plain"], *args], variant,
                                       output / f"{name}-{variant}-{repeat}")
                report["rows"].append({"name": name, "args": args, "variant": variant,
                                       "repeat": repeat, **measure(stdout, records, args)})
                save()
            if (repeat + 1) % 10 == 0:
                print(f"{name}: {repeat + 1} rounds x 3 variants measured.", flush=True)

    if options.performance_only:
        return finish()

    regressions = [("one", [1, 10, 0, 0, 0, 1, 0], "burn"),
                   ("zero-deadline", [16, 0, 1000, 0, 0, 2, 0], "burn"),
                   ("compile-stop", [128, 20, 1000, 0, 0, 2, 0], "burn"),
                   ("debug-stop", [8, 20, 1, 1000, 0, 2, 0], "burn"),
                   ("refactor-stop", [8, 20, 1, 0, 1000, 2, 0], "burn"),
                   ("cooldown-stop", [8, 20, 1, 0, 0, 2, 1000], "burn"),
                   ("zero-actions", [128, 10000, 0, 0, 0, 3, 0], "done"),
                   ("odd-phases", [5, 10000, 5, 3, 4, 5, 2], "done")]
    for variant in VARIANTS:
        for scheduler in ("fifo", "edf"):
            for name, numbers, expected in regressions:
                args = [*numbers, scheduler]
                stdout, records = run([programs["asan"], *args], variant,
                                       output / f"asan-{variant}-{scheduler}-{name}")
                check_log(stdout, args, expected)
                report["checks"].append({"name": name, "variant": variant,
                                          "scheduler": scheduler, "passed": True})
        stdout, _ = run([output / "stop-alternatives"], variant,
                        output / f"all-wait-roles-{variant}")
        assert not stdout
        report["checks"].append({"name": "all-wait-roles", "variant": variant, "passed": True})
        faults = [("malloc", n) for n in range(1, 4)]
        faults += [("mutex_init", n) for n in range(1, 11)]
        faults += [("cond_init", n) for n in range(1, 11 if variant == "neighbor" else 3)]
        faults += [("create", n) for n in range(1, 10)]
        faults += [("gettimeofday", 1), ("clock_gettime", 1), ("clock_gettime", 10),
                   ("cond_wait", 1), ("cond_timedwait", 1)]
        for fault, position in faults:
            _, records = run([programs["resource"], fault, position,
                              8, 10000, 5, 1, 1, 2, 0, "edf"], variant,
                             output / f"fault-{variant}-{fault}-{position}")
            audit = next(item for item in records if "fault_hit" in item)
            assert audit["fault_hit"] == 1 and audit["live_allocations"] == 0
            report["checks"].append({"name": fault, "position": position,
                                      "variant": variant, "passed": True, "audit": audit})
        for numbers in ([1, 0, 0, 0, 0, 1, 0], [8, 10000, 0, 0, 0, 3, 0],
                        [128, 20, 1000, 0, 0, 2, 0]):
            _, records = run([programs["resource"], "none", 0, *numbers, "edf"], variant,
                             output / f"cleanup-{variant}-{numbers[0]}")
            audit = next(item for item in records if "fault_hit" in item)
            assert audit["conditions"] == (numbers[0] + 2 if variant == "neighbor" else 2)
            report["checks"].append({"name": "cleanup", "variant": variant,
                                      "passed": True, "audit": audit})
        print(f"{variant}: safety checks passed.", flush=True)
        save()

    for name, numbers, expected in regressions[:6]:
        assert expected == "burn"
        args = [*numbers, "edf"]
        for repeat in range(5):
            for variant in orders[repeat % 6]:
                stdout, records = run([programs["plain"], *args], variant,
                                       output / f"monitor-{name}-{variant}-{repeat}")
                measured = measure(stdout, records, args)
                assert measured["outcome"] == "burnout"
                report["monitor"].append({"name": name, "variant": variant,
                                          "repeat": repeat, **measured})
        save()
    return finish()


if __name__ == "__main__":
    main()
