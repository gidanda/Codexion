"""Check real action/cooldown timing and burnout print/delivery latency."""
import argparse
import json
import os
from pathlib import Path
import re
import selectors
import subprocess
import time


ROOT = Path(__file__).resolve().parents[1]
SOURCES = ["main", "config", "coders", "simulation", "dongles", "actions",
           "perform_action", "action_time", "dongle_access", "monitor", "heap",
           "requests", "initial_requests"]
FLAGS = ["cc", "-Wall", "-Wextra", "-Werror", "-pthread", "-Iincludes"]


def build(output, metadata_only=False):
    substitutions = {
        "coders": ["init_sim=timing_init_sim", "destroy_sim=timing_destroy_sim"],
        "actions": ["perform_action=timing_perform_action",
                    "take_dongles=timing_take_dongles",
                    "release_dongles=timing_release_dongles"],
        "dongle_access": ["get_action_timing=timing_get_action_timing"],
        "monitor": ["printf=timing_burnout_printf"],
    }
    if metadata_only:
        substitutions = {"coders": substitutions["coders"]}
    objects = []
    for source in SOURCES:
        obj = output / f"{source}.o"
        command(FLAGS + [f"-D{item}" for item in substitutions.get(source, [])]
                + ["-c", f"src/{source}.c", "-o", str(obj)])
        objects.append(str(obj))
    executable = output / "codexion-timing"
    command(FLAGS + objects + ["tests/timing_audit.c", "-o", str(executable)])
    return executable


def command(args):
    result = subprocess.run(args, cwd=ROOT, capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(result.stderr)


def fixed_clock_tests(output):
    flags = FLAGS + ["-g", "-fsanitize=address,undefined"]
    obj = output / "fixed-action-time.o"
    command(flags + ["-Dclock_gettime=test_clock_gettime",
                     "-Dpthread_cond_timedwait=test_cond_timedwait", "-c",
                     "src/action_time.c", "-o", str(obj)])
    executable = output / "fixed-clock-test"
    sources = ["simulation", "dongles", "heap", "monitor", "perform_action",
               "dongle_access", "requests", "initial_requests"]
    command(flags + ["tests/time_test.c", str(obj)]
            + [f"src/{source}.c" for source in sources]
            + ["-o", str(executable)])
    result = subprocess.run([str(executable)], capture_output=True, text=True,
                            timeout=15)
    (output / "fixed-clock-test.stdout").write_text(result.stdout)
    assert result.returncode == 0 and not result.stderr, result.stderr
    print("Fixed-clock arithmetic, boundary and rounding tests passed.", flush=True)


def observe(args):
    process = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                               bufsize=0)
    streams = selectors.DefaultSelector()
    streams.register(process.stdout, selectors.EVENT_READ, "stdout")
    streams.register(process.stderr, selectors.EVENT_READ, "stderr")
    data = {"stdout": bytearray(), "stderr": bytearray()}
    observed_burnout = None
    timeout = time.monotonic() + 15
    while streams.get_map():
        if time.monotonic() > timeout:
            process.kill()
            process.communicate()
            raise AssertionError(f"timeout: {args}")
        for key, _ in streams.select(timeout=0.1):
            chunk = os.read(key.fileobj.fileno(), 65536)
            received = time.time_ns()
            if not chunk:
                streams.unregister(key.fileobj)
                key.fileobj.close()
                continue
            data[key.data].extend(chunk)
            if (key.data == "stdout" and observed_burnout is None
                    and b"burned out\n" in data["stdout"]):
                observed_burnout = received
    streams.close()
    assert process.wait(timeout=1) == 0
    return (data["stdout"].decode(), data["stderr"].decode(), observed_burnout)


def check(stdout, stderr, observed_burnout, args):
    summary = json.loads(stderr)
    assert min(summary["action_min_ns"]) >= 0, summary
    assert summary["cooldown_min_ms"] >= 0, summary
    assert summary["cooldown_deadline_min_ns"] >= 0, summary
    previous = {coder: 0 for coder in range(1, args[0] + 1)}
    phase = dict(previous)
    phases = ["has taken a dongle", "has taken a dongle", "is compiling",
              "is debugging", "is refactoring"]
    starts = dict(previous)
    last_message = {}
    burnout = None
    for line in stdout.splitlines():
        match = re.fullmatch(r"(\d+) (\d+) (.*)", line)
        assert match and burnout is None, line
        now, coder, action = int(match[1]), int(match[2]), match[3]
        assert coder in previous
        if action == "burned out":
            due = previous[coder] + args[1] + 1
            assert now >= due
            epoch_due_ns = (summary["start_ms"] + due) * 1000000
            burnout = {"coder": coder, "due_ms": due, "log_ms": now,
                       "timestamp_delay_ms": now - due,
                       "print_delay_ms": ((summary["burnout_print_ns"]
                                           - epoch_due_ns) / 1000000
                                          if summary["burnout_print_ns"] else None),
                       "delivery_delay_ms": (observed_burnout
                                             - epoch_due_ns) / 1000000}
            continue
        assert action == phases[phase[coder]], line
        phase[coder] = (phase[coder] + 1) % len(phases)
        if coder in last_message:
            old_time, old_action = last_message[coder]
            duration = {"is compiling": args[2], "is debugging": args[3],
                        "is refactoring": args[4]}.get(old_action)
            if duration is not None:
                assert now - old_time >= duration, (line, last_message[coder])
        last_message[coder] = (now, action)
        if action == "is compiling":
            assert now <= previous[coder] + args[1]
            previous[coder] = now
            starts[coder] += 1
    if burnout is None:
        assert min(starts.values()) >= args[5]
    return {"summary": summary, "burnout": burnout}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, default=Path("/tmp/codexion-time-check"))
    parser.add_argument("--repetitions", type=int, default=3)
    parser.add_argument("--metadata-only", action="store_true")
    parser.add_argument("--burnout-only", action="store_true")
    parser.add_argument("--cooldown-only", action="store_true")
    options = parser.parse_args()
    assert options.repetitions > 0
    output = options.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    fixed_clock_tests(output)
    executable = build(output, options.metadata_only)
    cases = [
        ("zero", [2, 10000, 0, 0, 0, 5, 0], False),
        ("one", [2, 10000, 1, 1, 1, 5, 1], False),
        ("five", [3, 10000, 5, 5, 5, 4, 3], False),
        ("mixed", [5, 10000, 10, 13, 17, 4, 7], False),
        ("fifty", [4, 10000, 50, 20, 30, 3, 11], False),
        ("single", [1, 30, 5, 5, 5, 1, 0], True),
        ("compile-stop", [4, 30, 1000, 0, 0, 2, 0], True),
        ("debug-stop", [5, 30, 2, 1000, 0, 2, 0], True),
        ("refactor-stop", [5, 30, 2, 0, 1000, 2, 0], True),
        ("cooldown-stop", [4, 30, 1, 0, 0, 2, 1000], True),
        ("zero-deadline", [16, 0, 1000, 0, 0, 2, 0], True),
        ("sixteen-stop", [16, 30, 1000, 0, 0, 2, 0], True),
        ("sixtyfour-stop", [64, 30, 1000, 0, 0, 2, 0], True),
        ("one28-stop", [128, 30, 1000, 0, 0, 2, 0], True),
    ]
    if options.metadata_only or options.burnout_only:
        cases = [case for case in cases if case[2]]
    if options.cooldown_only:
        assert not options.metadata_only and not options.burnout_only
        cases = [case for case in cases if not case[2]]
    report = {"metadata_only": options.metadata_only, "runs": [],
              "log_output": "printf",
              "timestamp_over_10ms": 0, "print_over_10ms": 0,
              "print_samples": 0, "delivery_over_10ms": 0,
              "cooldown_early_runs": 0, "fixed_clock_pass": True}
    for name, args, expect_burnout in cases:
        for scheduler in ("fifo", "edf"):
            for repeat in range(options.repetitions):
                stdout, stderr, received = observe(
                    [str(executable), *map(str, args), scheduler])
                prefix = output / f"{name}-{scheduler}-{repeat}"
                prefix.with_suffix(".log").write_text(stdout)
                prefix.with_suffix(".json").write_text(stderr)
                measured = check(stdout, stderr, received, args)
                assert (measured["burnout"] is not None) == expect_burnout
                row = {"name": name, "args": args, "scheduler": scheduler,
                       "repeat": repeat, **measured}
                report["cooldown_early_runs"] += (
                    measured["summary"]["cooldown_samples"] > 0
                    and measured["summary"]["cooldown_min_ns"] < 0)
                if measured["burnout"]:
                    report["print_samples"] += (
                        measured["burnout"]["print_delay_ms"] is not None)
                    for key in ("timestamp", "print", "delivery"):
                        delay = measured["burnout"][f"{key}_delay_ms"]
                        report[f"{key}_over_10ms"] += delay is not None and delay > 10
                report["runs"].append(row)
                (output / "report.json").write_text(json.dumps(report, indent=2))
            print(f"{name} {scheduler} passed structural timing checks.", flush=True)
    print(json.dumps({key: value for key, value in report.items() if key != "runs"}))
    print(f"Report: {output / 'report.json'}")
    return int(report["print_over_10ms"] > 0 or report["delivery_over_10ms"] > 0
               or report["cooldown_early_runs"] > 0)


if __name__ == "__main__":
    raise SystemExit(main())
