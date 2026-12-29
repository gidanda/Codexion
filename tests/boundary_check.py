"""Audit boundary inputs and resource cleanup, including injected failures."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess


ROOT = Path(__file__).resolve().parents[1]
SOURCES = ["main", "config", "coders", "simulation", "dongles", "actions",
           "perform_action", "action_time", "dongle_access", "monitor", "heap",
           "requests", "initial_requests"]
FLAGS = ["cc", "-Wall", "-Wextra", "-Werror", "-pthread", "-g",
         "-fsanitize=address,undefined", "-Iincludes"]
MACROS = ["malloc=audit_malloc", "free=audit_free",
          "pthread_mutex_init=audit_mutex_init",
          "pthread_mutex_destroy=audit_mutex_destroy",
          "pthread_cond_init=audit_cond_init",
          "pthread_cond_destroy=audit_cond_destroy",
          "pthread_create=audit_create", "pthread_join=audit_join",
          "gettimeofday=audit_gettimeofday", "clock_gettime=audit_clock_gettime",
          "pthread_cond_wait=audit_cond_wait",
          "pthread_cond_timedwait=audit_cond_timedwait",
          "pthread_cond_signal=audit_cond_signal"]


def build(args):
    result = subprocess.run(args, cwd=ROOT, capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(result.stderr)


def run(args, prefix, expected=0):
    result = subprocess.run([str(item) for item in args], cwd=ROOT,
                            capture_output=True, text=True, timeout=15,
                            env={**os.environ, "UBSAN_OPTIONS": "halt_on_error=1"})
    prefix.with_suffix(".stdout").write_text(result.stdout)
    prefix.with_suffix(".stderr").write_text(result.stderr)
    assert result.returncode == expected, (args, result.returncode, result.stderr)
    return result


def build_audit(output):
    objects = []
    for source in SOURCES:
        if source == "main":
            continue
        macros = MACROS[:]
        if source == "coders":
            macros.append("destroy_sim=audit_destroy_sim")
        obj = output / f"audit-{source}.o"
        build(FLAGS + [f"-D{macro}" for macro in macros]
              + ["-c", f"src/{source}.c", "-o", str(obj)])
        objects.append(str(obj))
    executable = output / "resource-audit"
    build(FLAGS + objects + ["tests/resource_audit.c", "-o", str(executable)])
    return executable


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path,
                        default=Path("/tmp/codexion-boundary-check"))
    parser.add_argument("--repetitions", type=int, default=2)
    options = parser.parse_args()
    assert options.repetitions > 0
    output = options.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    report = {"units": [], "failures": [], "runtime": [], "cli": []}
    for name in ("config_boundary_test", "counter_boundary_test", "requests_test",
                 "dongle_access_test", "initial_requests_test"):
        executable = output / name
        sources = [f"src/{s}.c" for s in SOURCES if s != "main"
                   and not (name == "counter_boundary_test" and s == "actions")]
        build(FLAGS + [f"tests/{name}.c"] + sources + ["-o", str(executable)])
        result = run([executable], output / name)
        assert not result.stderr, result.stderr
        row = {"test": name, "passed": True}
        if name == "config_boundary_test":
            row.update(json.loads(result.stdout))
        report["units"].append(row)
    from time_check import fixed_clock_tests
    fixed_clock_tests(output)
    report["fixed_clock_pass"] = True
    print("Boundary, counter, request, stop and fixed-clock unit tests passed.", flush=True)
    audited = build_audit(output)
    configs = [("malloc", i) for i in range(1, 4)]
    configs += [("mutex_init", i) for i in range(1, 11)]
    configs += [("cond_init", i) for i in range(1, 11)]
    configs += [("create", i) for i in range(1, 10)]
    configs += [("gettimeofday", 1)]
    configs += [("clock_gettime", i) for i in (1, 2, 5, 10)]
    configs += [("cond_wait", 1), ("cond_timedwait", 1),
                ("cond_signal", 1), ("cond_signal", 2)]
    for scheduler in ("fifo", "edf"):
        for fault, position in configs:
            for repeat in range(options.repetitions):
                args = [8, 10000, 5, 1, 1, 2, 0, scheduler]
                prefix = output / f"fault-{scheduler}-{fault}-{position}-{repeat}"
                result = run([audited, fault, position, *args], prefix)
                audit = json.loads(result.stderr)
                assert audit["fault_hit"] == 1 and audit["result"] == 0
                if fault in ("malloc", "mutex_init", "cond_init", "create", "gettimeofday"):
                    assert not result.stdout, result.stdout
                report["failures"].append({"fault": fault, "position": position,
                                            "scheduler": scheduler, **audit})
        print(f"{scheduler}: {len(configs) * options.repetitions} injected failures passed.",
              flush=True)
        extreme = [2, 2147483647, 2147483647, 2147483647, 2147483647,
                   2147483647, 2147483647, scheduler]
        result = run([audited, "cond_timedwait", 1, *extreme],
                     output / f"extreme-wait-{scheduler}")
        audit = json.loads(result.stderr)
        assert audit["result"] == 0 and audit["fault_hit"] == 1
        report["failures"].append({"fault": "extreme-wait", **audit})
    runtime = [([1, 0, 0, 0, 0, 1, 0], "burn"),
               ([1, 10, 0, 0, 0, 1, 0], "burn"),
               ([2, 10000, 0, 0, 0, 5, 0], "done"),
               ([3, 10000, 0, 1, 0, 5, 0], "done"),
               ([5, 10000, 1, 0, 1, 5, 1], "done"),
               ([16, 0, 1000, 0, 0, 2, 0], "burn"),
               ([8, 20, 1000, 0, 0, 2, 0], "burn"),
               ([8, 20, 1, 1000, 0, 2, 0], "burn"),
               ([8, 20, 1, 0, 1000, 2, 0], "burn"),
               ([8, 20, 1, 0, 0, 2, 1000], "burn"),
               ([128, 30, 1000, 0, 0, 2, 0], "burn"),
               ([2, 1, 2147483647, 0, 0, 2147483647, 2147483647], "burn"),
               ([2, 10, 0, 2147483647, 0, 2147483647, 0], "burn"),
               ([2, 10, 0, 0, 2147483647, 2147483647, 0], "burn"),
               ([2, 2147483647, 0, 0, 0, 2, 0], "done"),
               ([2, 10, 0, 0, 0, 2, 2147483647], "burn"),
               ([1, 2147483647, 2147483647, 2147483647, 2147483647, 0, 2147483647], "empty"),
               ([2147483647, 2147483647, 2147483647, 2147483647, 2147483647,
                 0, 2147483647], "empty")]
    from concurrency_check import check_log as verify_log
    for scheduler in ("fifo", "edf"):
        for index, (numbers, outcome) in enumerate(runtime):
            args = [*numbers, scheduler]
            for repeat in range(options.repetitions):
                result = run([audited, "none", 0, *args],
                             output / f"runtime-{scheduler}-{index}-{repeat}")
                audit = json.loads(result.stderr)
                verify_log(result.stdout, args, outcome)
                assert audit["result"] == 1
                if outcome == "empty":
                    assert audit["allocation_attempts"] == 0 and audit["threads"] == 0
                if outcome == "done":
                    assert audit["completed"] == numbers[0]
                report["runtime"].append({"args": args, "outcome": outcome, **audit})
        huge = [2147483647, 1000, 0, 0, 0, 1, 0, scheduler]
        result = run([audited, "malloc", 2, *huge], output / f"huge-allocation-{scheduler}")
        audit = json.loads(result.stderr)
        assert audit["threads"] == 0 and audit["fault_hit"] == 1
        assert audit["largest_allocation"] == 2147483647 * audit["dongle_size"]
        report["failures"].append({"fault": "huge-dongle-allocation", **audit})
    print(f"{len(report['runtime'])} audited boundary/stop runs passed.", flush=True)
    executable = output / "codexion"
    build(FLAGS + [f"src/{source}.c" for source in SOURCES] + ["-o", str(executable)])
    base = ["2", "1000", "0", "0", "0", "0", "0", "fifo"]
    invalid = []
    for position in range(7):
        for value in ("", "-1", "+1", "01", "1.0", " 1", "2147483648"):
            args = base[:]
            args[position] = value
            invalid.append(args)
    invalid += [["0", *base[1:]], [*base[:-1], "FIFO"], base[:-1], base + ["extra"]]
    for index, args in enumerate(invalid):
        result = run([executable, *args], output / f"invalid-{index}", expected=1)
        assert not result.stdout and result.stderr.startswith("Error: invalid arguments.")
        assert not re.search(r"Sanitizer|runtime error:", result.stderr)
        report["cli"].append({"args": args, "exit": 1})
    for scheduler in ("fifo", "edf"):
        valid = [(["2147483647"] * 5 + ["0", "2147483647", scheduler], "empty"),
                 ([1, 0, 0, 0, 0, 1, 0, scheduler], "burn"),
                 ([2, 10000, 0, 0, 0, 4, 0, scheduler], "done")]
        for index, (args, outcome) in enumerate(valid):
            result = run([executable, *args], output / f"valid-{scheduler}-{index}")
            assert not result.stderr
            verify_log(result.stdout, args, outcome)
            report["cli"].append({"args": args, "exit": 0})
    (output / "report.json").write_text(json.dumps(report, indent=2))
    print(f"Passed: {len(report['failures'])} fault cases, {len(report['runtime'])} runtime "
          f"cases, {len(report['cli'])} CLI cases. Report: {output / 'report.json'}")


if __name__ == "__main__":
    main()
