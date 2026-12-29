"""ThreadSanitizer, lock-order diagnostics and bounded concurrency stress."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess


ROOT = Path(__file__).resolve().parents[1]
SOURCES = ["main", "config", "coders", "simulation", "dongles", "actions",
           "perform_action", "action_time", "dongle_access", "monitor", "heap", "requests",
           "initial_requests"]
FLAGS = ["cc", "-Wall", "-Wextra", "-Werror", "-pthread", "-O1", "-g",
         "-fsanitize=thread", "-Iincludes"]
PROBE = r"""
#include <pthread.h>
static volatile int counter;
static void *race(void *unused)
{
    int i;
    (void)unused;
    for (i = 0; i < 100000; i++)
        counter++;
    return 0;
}
int main(void)
{
    pthread_t a;
    pthread_t b;
    pthread_create(&a, 0, race, 0);
    pthread_create(&b, 0, race, 0);
    pthread_join(a, 0);
    pthread_join(b, 0);
    return 0;
}
"""
LOCK_PROBE = r"""
#define pthread_mutex_init audit_mutex_init
#define pthread_mutex_lock audit_mutex_lock
#include <pthread.h>
int main(void)
{
    pthread_mutex_t sim;
    pthread_mutex_t log;
    pthread_mutex_t dongle;
    pthread_mutex_init(&sim, 0);
    pthread_mutex_init(&log, 0);
    pthread_mutex_init(&dongle, 0);
    pthread_mutex_lock(&sim);
    pthread_mutex_lock(&log);
    pthread_mutex_lock(&dongle);
    return 0;
}
"""


def compile_program(output, test=None, lifecycle=False):
    sources = [f"src/{name}.c" for name in SOURCES if not test or name != "main"]
    if lifecycle:
        obj = output.parent / "lifecycle-coders.o"
        build(FLAGS + ["-Dpthread_create=test_pthread_create",
                       "-Dpthread_join=test_pthread_join", "-c", "src/coders.c",
                       "-o", str(obj)])
        sources.remove("src/coders.c")
        sources.append(str(obj))
    if test:
        sources.append(f"tests/{test}.c")
    build(FLAGS + sources + ["-o", str(output)])


def build(args):
    result = subprocess.run(args, cwd=ROOT, capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(result.stderr)


def compile_lock_audit(output):
    replacements = ["mutex_init", "mutex_lock", "mutex_unlock", "cond_wait",
                    "cond_timedwait", "cond_broadcast", "cond_signal"]
    macros = [f"-Dpthread_{name}=audit_{name}" for name in replacements]
    objects = []
    for name in SOURCES:
        obj = output.parent / f"lock-audit-{name}.o"
        build(FLAGS + macros + ["-c", f"src/{name}.c", "-o", str(obj)])
        objects.append(str(obj))
    build(FLAGS + objects + ["tests/lock_audit.c", "-o", str(output)])


def check_lock_probe(output, env):
    source = output / "intentional-lock-inversion.c"
    source.write_text(LOCK_PROBE)
    executable = output / "lock-audit-positive-control"
    build(FLAGS + [str(source), "tests/lock_audit.c", "-o", str(executable)])
    result = subprocess.run([str(executable)], env=env, capture_output=True,
                            text=True, timeout=15)
    (output / "lock-audit-positive-control.stderr").write_text(result.stderr)
    assert result.returncode != 0 and "rank > held_ranks" in result.stderr


def run(args, env, timeout, prefix):
    try:
        result = subprocess.run(args, env=env, capture_output=True, text=True,
                                timeout=timeout)
    except subprocess.TimeoutExpired as error:
        prefix.with_suffix(".timeout").write_text(str(error))
        raise AssertionError(f"Possible hang; timed out: {args}") from error
    if result.returncode or result.stderr:
        prefix.with_suffix(".stdout").write_text(result.stdout)
        prefix.with_suffix(".stderr").write_text(result.stderr)
        raise AssertionError(f"TSan/runtime failure {result.returncode}: {prefix}")
    return result.stdout


def check_log(stdout, args, outcome):
    lines = stdout.splitlines()
    if outcome == "empty":
        assert not lines
        return
    phases = ["has taken a dongle", "has taken a dongle", "is compiling",
              "is debugging", "is refactoring"]
    phase = {coder: 0 for coder in range(1, args[0] + 1)}
    compiles = dict(phase)
    burns = []
    for index, line in enumerate(lines):
        match = re.fullmatch(r"(\d+) (\d+) (.*)", line)
        assert match, line
        coder, message = int(match[2]), match[3]
        assert coder in phase
        if message == "burned out":
            burns.append(index)
        else:
            assert message == phases[phase[coder]], line
            phase[coder] = (phase[coder] + 1) % len(phases)
            compiles[coder] += message == "is compiling"
    if outcome == "burn":
        assert burns == [len(lines) - 1]
    else:
        assert not burns and min(compiles.values()) >= args[5]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path,
                        default=Path("/tmp/codexion-concurrency-check"))
    parser.add_argument("--repetitions", type=int, default=2)
    parser.add_argument("--timeout", type=int, default=30)
    options = parser.parse_args()
    assert options.repetitions > 0 and options.timeout > 0
    output = options.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    env = {**os.environ,
           "TSAN_OPTIONS": "halt_on_error=1:exitcode=66:detect_deadlocks=1:"
                           "second_deadlock_stack=1:symbolize=0"}
    probe = output / "intentional-race.c"
    probe.write_text(PROBE)
    build(FLAGS + [str(probe), "-o", str(output / "probe")])
    result = subprocess.run([str(output / "probe")], env=env,
                            capture_output=True, text=True, timeout=15)
    (output / "probe.stderr").write_text(result.stderr)
    assert result.returncode != 0 and "ThreadSanitizer: data race" in result.stderr
    print("Intentional-race positive control detected as expected.", flush=True)
    report = {"positive_control": True, "unit_runs": 0, "stress_runs": 0,
              "lock_audit_runs": 0, "race_reports": 0, "timeouts": 0, "rows": []}
    executable = output / "codexion-tsan"
    compile_program(executable)
    for test in ["requests_test", "dongle_access_test", "initial_requests_test",
                 "thread_lifecycle_test"]:
        path = output / test
        compile_program(path, test, test == "thread_lifecycle_test")
        for repeat in range(options.repetitions):
            run([str(path)], env, options.timeout, output / f"{test}-{repeat}")
            report["unit_runs"] += 1
        print(f"{test}: {options.repetitions} runs passed.", flush=True)
    cases = []
    for count in (2, 3, 4, 5, 8, 16, 32, 64, 128):
        cases.append(([count, 10000, 0, 0, 0, 5, 0], "done"))
        cases.append(([count, 10000, 1, 1, 1, 5, 1], "done"))
    cases += [([1, 10, 1, 1, 1, 1, 0], "burn"),
              ([16, 0, 1000, 0, 0, 5, 0], "burn"),
              ([8, 15, 1000, 0, 0, 5, 0], "burn"),
              ([8, 20, 1, 1000, 0, 5, 0], "burn"),
              ([8, 20, 1, 0, 1000, 5, 0], "burn"),
              ([8, 20, 1, 0, 0, 5, 1000], "burn"),
              ([1, 0, 0, 0, 0, 0, 0], "empty")]
    for index, (args, outcome) in enumerate(cases):
        for scheduler in ("fifo", "edf"):
            for repeat in range(options.repetitions):
                stdout = run([str(executable), *map(str, args), scheduler], env,
                             options.timeout, output / f"case-{index}-{scheduler}-{repeat}")
                check_log(stdout, args, outcome)
                report["stress_runs"] += 1
            report["rows"].append({"args": args, "scheduler": scheduler,
                                   "outcome": outcome,
                                   "passed": options.repetitions})
        print(f"case {index + 1}/{len(cases)}: {args} passed.", flush=True)
        (output / "report.json").write_text(json.dumps(report, indent=2))
    audited = output / "codexion-lock-audit"
    compile_lock_audit(audited)
    check_lock_probe(output, env)
    report["lock_audit_positive_control"] = True
    audit_cases = [case for case in cases if case[0][0] in (1, 4, 5, 16, 128)
                   or case[1] == "burn"]
    for index, (args, outcome) in enumerate(audit_cases):
        for scheduler in ("fifo", "edf"):
            stdout = run([str(audited), *map(str, args), scheduler], env,
                         options.timeout, output / f"lock-audit-{index}-{scheduler}")
            check_log(stdout, args, outcome)
            report["lock_audit_runs"] += 1
    (output / "report.json").write_text(json.dumps(report, indent=2))
    print(f"Passed: {report['unit_runs']} unit runs, "
          f"{report['stress_runs']} full runs, {report['lock_audit_runs']} lock audits. "
          f"Report: {output / 'report.json'}")


if __name__ == "__main__":
    main()
