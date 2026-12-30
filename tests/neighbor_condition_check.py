"""Exercise production neighbor notifications and simultaneous stop waiters."""
import argparse
import json
import os
from pathlib import Path
import subprocess

from boundary_check import SOURCES, build

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', type=Path, default=Path('/tmp/codexion-neighbor-channels'))
    options = parser.parse_args()
    output = options.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    report = []
    for mode, sanitizer in [('asan', 'address,undefined'), ('tsan', 'thread')]:
        flags = ['cc', '-Wall', '-Wextra', '-Werror', '-pthread', '-g',
                 f'-fsanitize={sanitizer}', '-Iincludes']
        objects = []
        for source in SOURCES:
            if source == 'main':
                continue
            macros = []
            if source == 'dongle_release':
                macros = ['-Dpthread_cond_signal=test_neighbor_signal']
            elif source == 'simulation':
                macros = ['-Dpthread_cond_broadcast=test_stop_broadcast']
            obj = output / f'{mode}-{source}.o'
            build(flags + macros + ['-c', f'src/{source}.c', '-o', str(obj)])
            objects.append(str(obj))
        executable = output / mode
        build(flags + objects + ['tests/neighbor_condition_test.c', '-o', str(executable)])
        result = subprocess.run([str(executable)], cwd=ROOT, capture_output=True,
                                text=True, timeout=15,
                                env={**os.environ, 'TSAN_OPTIONS': 'halt_on_error=1',
                                     'UBSAN_OPTIONS': 'halt_on_error=1'})
        (output / f'{mode}.stdout').write_text(result.stdout)
        (output / f'{mode}.stderr').write_text(result.stderr)
        assert result.returncode == 0 and not result.stderr, result.stderr
        report.append({'mode': mode, 'scenarios': 5, 'passed': True})
        print(f'{mode}: all five channel/stop scenarios passed.', flush=True)
    (output / 'report.json').write_text(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
