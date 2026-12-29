"""Measure burnout print/delivery latency for both experimental channels."""
import argparse
import json
from pathlib import Path

from condition_compare import build, observation, run


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path,
                        default=Path("/tmp/codexion-condition-monitor"))
    parser.add_argument("--repetitions", type=int, default=3)
    options = parser.parse_args()
    assert options.repetitions > 0
    output = options.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    executable = build(output, "plain")
    cases = [("one-coder", [1, 10, 0, 0, 0, 1, 0, "edf"]),
             ("zero-deadline", [16, 0, 1000, 0, 0, 2, 0, "edf"]),
             ("compile-stop", [128, 20, 1000, 0, 0, 2, 0, "edf"]),
             ("debug-stop", [8, 20, 1, 1000, 0, 2, 0, "edf"]),
             ("refactor-stop", [8, 20, 1, 0, 1000, 2, 0, "edf"]),
             ("cooldown-stop", [8, 20, 1, 0, 0, 2, 1000, "edf"])]
    report = {"rows": [], "note": "Intentional burnout cases; timing only."}
    for name, args in cases:
        for repeat in range(options.repetitions):
            for variant in (("one", "two") if repeat % 2 == 0 else ("two", "one")):
                stdout, records, received = run([executable, *args], variant,
                                                output / f"{name}-{variant}-{repeat}",
                                                observed=True)
                row = {"name": name, "variant": variant, "args": args,
                       "repeat": repeat, **observation(stdout, records, received, args)}
                assert row["outcome"] == "burnout"
                report["rows"].append(row)
                (output / "report.json").write_text(json.dumps(report, indent=2))
        print(f"{name}: {options.repetitions} burns per variant measured.", flush=True)
    report["summary"] = {}
    for variant in ("one", "two"):
        rows = [row for row in report["rows"] if row["variant"] == variant]
        report["summary"][variant] = {
            "runs": len(rows),
            "print_max_ms": max(row["monitor_print_delay_ms"] for row in rows),
            "delivery_max_ms": max(row["delivery_delay_ms"] for row in rows),
            "print_over_10ms": sum(row["monitor_print_delay_ms"] > 10 for row in rows),
            "delivery_over_10ms": sum(row["delivery_delay_ms"] > 10 for row in rows)}
    (output / "report.json").write_text(json.dumps(report, indent=2))
    print(f"{report['summary']} Report: {output / 'report.json'}", flush=True)
    return int(any(item["print_over_10ms"] or item["delivery_over_10ms"]
                   for item in report["summary"].values()))


if __name__ == "__main__":
    raise SystemExit(main())
