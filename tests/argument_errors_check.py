"""Check argument-specific diagnostics, first-error order and parser boundaries."""
import json
from pathlib import Path
import subprocess

from boundary_check import FLAGS, SOURCES, build

ROOT = Path(__file__).resolve().parents[1]
OUT = Path('/tmp/codexion-argument-errors')
NAMES = ['number_of_coders', 'time_to_burnout', 'time_to_compile',
         'time_to_debug', 'time_to_refactor', 'number_of_compiles_required',
         'dongle_cooldown', 'scheduler']
BASE = ['2', '1000', '0', '0', '0', '0', '0', 'edf']


def main():
    OUT.mkdir(exist_ok=True)
    unit = OUT / 'config-boundaries'
    build(FLAGS + ['tests/config_boundary_test.c', 'src/config.c', 'src/config_numbers.c', '-o', str(unit)])
    result = subprocess.run([str(unit)], cwd=ROOT, capture_output=True, text=True, timeout=10)
    assert result.returncode == 0 and not result.stderr, result.stderr
    checks = json.loads(result.stdout)['checks']
    exe = OUT / 'codexion'
    build(FLAGS + [f'src/{name}.c' for name in SOURCES] + ['-o', str(exe)])
    rows = []

    def invalid(args, expected):
        run = subprocess.run([str(exe), *args], capture_output=True, text=True, timeout=10)
        assert run.returncode == 1 and not run.stdout, (args, run.stdout, run.stderr)
        assert run.stderr.splitlines()[0] == expected, (args, run.stderr, expected)
        assert sum(line.startswith('Error: ') for line in run.stderr.splitlines()) == 1
        assert not any(word in run.stderr for word in ['Sanitizer', 'runtime error:'])
        rows.append({'args': args, 'error': expected})

    for index in range(7):
        for value, reason in [('', 'must not be empty'), ('01', 'must not have leading zeros'),
                              ('-1', 'must contain decimal digits only (no signs or whitespace)'),
                              ('+1', 'must contain decimal digits only (no signs or whitespace)'),
                              (' 1', 'must contain decimal digits only (no signs or whitespace)'),
                              ('1.0', 'must contain decimal digits only (no signs or whitespace)'),
                              ('abc', 'must contain decimal digits only (no signs or whitespace)'),
                              ('2147483648', 'exceeds INT_MAX'),
                              ('999999999999999999999999999999999999', 'exceeds INT_MAX')]:
            args = BASE[:]
            args[index] = value
            invalid(args, f'Error: {NAMES[index]} {reason}; got "{value}".')
    invalid(['0', *BASE[1:]], 'Error: number_of_coders must be at least 1; got "0".')
    for value in ['', 'FIFO', 'unknown']:
        invalid([*BASE[:-1], value],
                f'Error: scheduler must be exactly "fifo" or "edf"; got "{value}".')
    for args in [[], BASE[:-1], BASE + ['extra']]:
        invalid(args, f'Error: expected 8 arguments, got {len(args)}.')
    for args, index, reason in [
            (['0', 'abc', *BASE[2:]], 0, 'must be at least 1'),
            (['2', 'abc', '2147483648', *BASE[3:-1], 'unknown'], 1,
             'must contain decimal digits only (no signs or whitespace)'),
            (['2', '1000', '2147483648', 'abc', *BASE[4:]], 2, 'exceeds INT_MAX')]:
        invalid(args, f'Error: {NAMES[index]} {reason}; got "{args[index]}".')
    valid = []
    for policy in ['fifo', 'edf']:
        for args in [[*BASE[:-1], policy], ['2147483647'] * 5 + ['0', '2147483647', policy],
                     ['3', '1000', '2', '1', '1', '2', '1', policy]]:
            run = subprocess.run([str(exe), *args], capture_output=True, text=True, timeout=10)
            assert run.returncode == 0 and not run.stderr, (args, run.stderr)
            if args[5] == '0':
                assert not run.stdout
            else:
                assert 'burned out' not in run.stdout
                for coder in range(1, int(args[0]) + 1):
                    assert sum(line.endswith(f' {coder} is compiling')
                               for line in run.stdout.splitlines()) >= int(args[5])
            valid.append(args)
    report = {'boundary_checks': checks, 'invalid': rows, 'valid': valid,
              'sanitizers': 'address,undefined'}
    (OUT / 'report.json').write_text(json.dumps(report, indent=2))
    print(f'Passed: {checks} parser boundary cases, {len(rows)} diagnostic cases, '
          f'{len(valid)} valid CLI cases (ASan/UBSan).')


if __name__ == '__main__':
    main()
