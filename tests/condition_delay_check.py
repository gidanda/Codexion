"""Trace progress stages of the two-condition diagnostic version."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess

from condition_compare import HOOKS
from edf_progress_check import SOURCES, FLAGS
from scheduler_check import command, verify


ROOT = Path(__file__).resolve().parents[1]


def build(output, level="full", sanitized=False):
    flags = FLAGS + (["-g", "-fsanitize=address,undefined"] if sanitized else [])
    extra = {
        "coders": {"init_sim": "phase_init_sim", "destroy_sim": "phase_destroy_sim",
                   "run_actions": "phase_run_actions", "monitor_routine": "phase_monitor_routine"},
        "actions": {"take_dongles": "phase_take_dongles",
                    "perform_action": "phase_perform_action", "release_dongles": "phase_release_dongles"},
        "initial_requests": {"register_request": "phase_register_request"},
        "dongle_access": {"remove_request_locked": "phase_remove_request_locked",
                          "register_coder_request": "phase_register_coder_request",
                          "get_action_timing": "phase_dongle_timing"},
        "perform_action": {"get_action_timing": "phase_action_timing",
                           "can_compile_locked": "phase_can_compile_locked"},
        "monitor": {"printf": "phase_burnout_printf"},
    }
    objects = []
    for source in SOURCES:
        macros = {**HOOKS.get(source, {}), **extra.get(source, {})}
        if level in ("full", "locks"):
            macros.update({"pthread_mutex_lock": "phase_mutex_lock",
                           "pthread_mutex_unlock": "phase_mutex_unlock"})
        obj = output / f"{source}.o"
        command(flags + [f"-D{k}={v}" for k, v in macros.items()]
                + ["-c", f"src/{source}.c", "-o", str(obj)])
        objects.append(str(obj))
    obj = output / "experiment.o"
    macros = (["-Dpthread_cond_wait=phase_cond_wait",
               "-Dpthread_cond_timedwait=phase_cond_timedwait"] if level == "full" else [])
    command(flags + macros + ["-c",
                     "tests/condition_experiment.c", "-o", str(obj)])
    executable = output / "condition-delay"
    probe_flags = ["-DPHASE_LOCKS_ONLY"] if level == "locks" else []
    command(flags + probe_flags + objects + [str(obj), "tests/condition_phase_probe.c",
                                           "-o", str(executable)])
    return executable


def overlap(begin, end, lower, upper):
    return max(0, min(end, upper) - max(begin, lower))


def analyze(records, observed, numbers, level="full"):
    assert numbers[6] == 0, "Eligibility replay currently covers cooldown=0 only"
    summary = next(row for row in records if row["kind"] == "phase_summary")
    victim = summary["victim"]
    assert victim == observed["burnout"]["coder"]
    burn = summary["burn_mono"]
    phases = [row for row in records if row["kind"] == "phase" and row["coder"] == victim]
    logical = [row for row in records if row["kind"] == "logical"]
    last_epoch = summary["start_ms"] + observed["burnout"]["last_start_ms"]
    starts = [row for row in phases if row["event"] == "compile_accept"
              and row["argument"] == last_epoch]
    assert starts, "Last compile event lost from ring buffer"
    start = starts[-1]["mono"]
    deadline_epoch = (last_epoch + numbers[1] + 1) * 1000000
    deadline = starts[-1]["mono"] + deadline_epoch - starts[-1]["real"]
    stages = []
    registration = []
    registration_entries = {}
    entries = {}
    for row in phases:
        key = (row["cycle"], row["phase"])
        if row["event"] == "register_enter":
            registration_entries[row["cycle"]] = row
        if row["event"] == "register_leave" and row["cycle"] in registration_entries:
            before = registration_entries.pop(row["cycle"])
            if start <= before["mono"] <= burn or overlap(before["mono"], row["mono"], start, burn):
                registration.append({"cycle": row["cycle"],
                                     "begin_ms": (before["mono"] - start) / 1e6,
                                     "elapsed_ms": (row["mono"] - before["mono"]) / 1e6,
                                     "initial_registered_at_entry": before["argument"],
                                     "initial_request_done": before["result"]})
        if row["event"] == "enter":
            entries[key] = row
        if row["event"] == "leave" and key in entries:
            before = entries.pop(key)
            elapsed = overlap(before["mono"], row["mono"], start, burn)
            if elapsed:
                stages.append({"phase": row["phase"], "cycle": row["cycle"],
                               "begin_ms": (before["mono"] - start) / 1e6,
                               "end_ms": (min(row["mono"], burn) - start) / 1e6,
                               "elapsed_ms": elapsed / 1e6, "result": row["result"]})
    components = {}
    for event in ("sim_lock", "held", "control_wait", "resource_wait"):
        segments = [row for row in phases if row["event"] == event
                    and overlap(row["mono"] - row["duration"], row["mono"], start, burn)]
        components[event] = {
            "total_ms": sum(overlap(row["mono"] - row["duration"], row["mono"], start, burn)
                            for row in segments) / 1e6,
            "max_ms": max((overlap(row["mono"] - row["duration"], row["mono"], start, burn)
                           for row in segments), default=0) / 1e6}
    late = [row for row in phases if row["event"] == "control_wait" and row["argument"]
            and overlap(row["mono"] - row["duration"], row["mono"], start, burn)]
    components["control_return_late_max_ms"] = max(
        ((row["real"] - row["argument"]) / 1e6 for row in late), default=0)

    count = numbers[0]
    owners = [0] * count
    queues = [set() for _ in range(count)]
    requests = {}
    grants = {}
    left, right = victim - 1, victim % count
    waited = {"eligible": 0, "held": 0, "priority": 0}
    longest_eligible = 0
    longest_span = None
    eligible_run = 0
    snapshots = []
    longest_chain = []
    chain_time_ms = None
    registered_after_last_compile = []
    previous = logical[0]["mono"]
    at_deadline = None

    def head(dongle):
        return min(queues[dongle], key=lambda coder: requests[coder]) if queues[dongle] else 0

    def snapshot():
        return {"pending": victim in requests, "owners": [owners[left], owners[right]],
                "heads": [head(left), head(right)]}

    def blocking_chain(coder, seen):
        if coder in seen:
            raise AssertionError("Cycle in logical blocking chain")
        if coder not in requests:
            return [{"coder": coder, "kind": "holder"}]
        paths = []
        for dongle in (coder - 1, coder % count):
            owner = owners[dongle]
            first = head(dongle)
            if owner:
                paths.append([{"coder": coder, "kind": "wait_holder"},
                              {"coder": owner, "kind": "holder"}])
            elif first and first != coder:
                paths.append([{"coder": coder, "kind": "wait_priority"}]
                             + blocking_chain(first, seen | {coder}))
        return max(paths, key=len) if paths else [{"coder": coder, "kind": "eligible"}]

    for change in logical:
        now = change["mono"]
        state = snapshot()
        length = overlap(previous, now, start, deadline)
        if state["pending"] and length:
            category = "held" if any(state["owners"]) else "priority"
            if state["owners"] == [0, 0] and state["heads"] == [victim, victim]:
                category = "eligible"
            waited[category] += length
            if category == "eligible":
                eligible_run += length
                if eligible_run > longest_eligible:
                    longest_eligible = eligible_run
                    end = min(now, deadline)
                    longest_span = [(end - eligible_run - start) / 1e6, (end - start) / 1e6]
            else:
                eligible_run = 0
            if category == "priority" and length >= 100000:
                chain = blocking_chain(victim, set())
                if len(chain) > len(longest_chain):
                    longest_chain = chain
                    chain_time_ms = (max(previous, start) - start) / 1e6
        elif length:
            eligible_run = 0
        if previous <= deadline < now:
            at_deadline = state
            at_deadline["owner_grants"] = {str(owner): grants.get(owner) for owner in state["owners"] if owner}
        coder = change["coder"]
        a, b = coder - 1, coder % count
        event = change["event"]
        if event == "request":
            assert coder not in requests
            requests[coder] = (change["deadline"], change["arrival"], coder)
            queues[a].add(coder)
            queues[b].add(coder)
            if coder == victim and start <= now <= burn:
                registered_after_last_compile.append((now - start) / 1e6)
        elif event in ("grant", "cancel"):
            assert coder in requests
            assert requests[coder][:2] == (change["deadline"], change["arrival"])
            if event == "grant":
                assert owners[a] == owners[b] == 0
                assert head(a) == head(b) == coder, "EDF grant priority violation"
                owners[a] = owners[b] = coder
                grants[coder] = {"ms_from_victim_compile": (now - start) / 1e6,
                                 "arrival": change["arrival"]}
            queues[a].remove(coder)
            queues[b].remove(coder)
            del requests[coder]
        elif event == "release":
            assert owners[a] == owners[b] == coder
            owners[a] = owners[b] = 0
            grants.pop(coder, None)
        if coder == victim and start <= now <= burn:
            snapshots.append({"event": event, "ms": (now - start) / 1e6,
                              "arrival": change["arrival"]})
        previous = now
    assert not requests and not any(owners)
    all_phases = [row for row in records if row["kind"] == "phase"]
    holder_examples = sorted((row for row in all_phases if row["event"] == "held"
                              and overlap(row["mono"] - row["duration"], row["mono"], start, burn)),
                             key=lambda row: row["duration"], reverse=True)[:5]
    return {"victim": victim, "burnout": observed["burnout"], "stages": stages,
            "registration": registration,
            "measurements": {"explicit_mutex": level != "light", "condition_wait": level == "full",
                             "held_segments": level == "full"},
            "components": components, "logical_wait_until_deadline_ms": {
                key: value / 1e6 for key, value in waited.items()},
            "longest_eligible_ms": longest_eligible / 1e6,
            "longest_eligible_span_ms": longest_span,
            "longest_priority_chain": longest_chain, "priority_chain_ms": chain_time_ms,
            "requests_after_last_compile_ms": registered_after_last_compile,
            "logical_events": snapshots, "at_deadline": at_deadline,
            "longest_observed_holds": holder_examples}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path,
                        default=Path("/tmp/codexion-condition-delay"))
    parser.add_argument("--runs", type=int, default=100)
    parser.add_argument("--failures", type=int, default=3)
    parser.add_argument("--level", choices=("full", "light", "locks"), default="full")
    parser.add_argument("--sanitized", action="store_true")
    options = parser.parse_args()
    assert options.runs > 0 and options.failures > 0
    output = options.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    executable = build(output, options.level, options.sanitized)
    report = {"level": options.level, "sanitized": options.sanitized,
              "rows": [], "source_sha256": {f"src/{name}.c": hashlib.sha256(
        (ROOT / f"src/{name}.c").read_bytes()).hexdigest() for name in SOURCES}}
    numbers = [128, 100, 2, 0, 0, 12, 0]
    failures = 0
    for repeat in range(options.runs):
        result = subprocess.run([str(executable), *map(str, numbers), "edf"],
                                env={**os.environ, "CODEXION_CONDITIONS": "two",
                                     "UBSAN_OPTIONS": "halt_on_error=1"},
                                capture_output=True, text=True, timeout=20)
        prefix = output / f"run-{repeat}"
        prefix.with_suffix(".log").write_text(result.stdout)
        prefix.with_suffix(".jsonl").write_text(result.stderr)
        assert result.returncode == 0, result.stderr[-2000:]
        records = [json.loads(line) for line in result.stderr.splitlines()]
        observed = verify(result.stdout, "", numbers)
        row = {"repeat": repeat, "outcome": "burnout" if observed["burnout"] else "done"}
        if observed["burnout"]:
            row["analysis"] = analyze(records, observed, numbers, options.level)
            failures += 1
            print(f"run {repeat}: burnout, coder {observed['burnout']['coder']}", flush=True)
        report["rows"].append(row)
        (output / "report.json").write_text(json.dumps(report, indent=2))
        if (repeat + 1) % 10 == 0:
            print(f"{repeat + 1} runs, {failures} burnout traces.", flush=True)
        if failures >= options.failures:
            break
    print(f"{len(report['rows'])} runs, {failures} burnout traces. "
          f"Report: {output / 'report.json'}", flush=True)


if __name__ == "__main__":
    main()
