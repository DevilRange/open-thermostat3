#!/usr/bin/env python3
"""Runs the device application on simulated hardware and compares its calls with those of the original (specs/vectors/05e-*.json).

Usage: compare.py DEVICE_TRACE [scenario...] [--all]. DEVICE_TRACE is the program of tests/device/. Exit code 1 if a scenario differs.
Accepted differences: tools/hw/tolerated.json (they hold for the device too) and tolerated.json here (only on the PC, or not built yet)."""
import argparse
import json
import pathlib
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent
# Scenario: start and end of the vector in ms, the part of the calls it holds, and the tasks that take part on the PC (empty: all)
SCENARIOS = {
    'cold-start': (0, 12040, [], ()),
    'first-start-after-update': (0, 61000, ['--device', 'update'], ()),
    'touch-missing': (0, 2500, ['--device', 'touch'], ()),
    'touch-ft6xxx': (0, 1900, ['--device', 'touch'], ()),
    'bluetooth': (0, 13000, ['--device', 'bluetooth', '--ms', '51'], ()),   # the next scan starts with the next pass, which comes every 51 ms
    'sensor-missing': (400, 5490, ['--device', 'aht20'], ()),  # only the first start of the sensor: later ones go in steps (F04, builtin_sensor_test)
    'screen-off-on': (4000, 17001, [], ()),
    'stm32-silent': (480, 13300, ['--device', 'stm32'], ()),
    'normal-minute': (15000, 75001, [], ()),
    'heat-cold-room': (0, 60001, [], ()),
    'heat-target-by-touch': (0, 45001, [], ()),
    'stm32-update': (11000, 20000, ['--device', 'stm32'], ('httpd',)),
}


def accepted(folder):
    """One list out of both files, for compare_traces.py."""
    entries = [entry for path in (ROOT / 'tools/hw/tolerated.json', HERE / 'tolerated.json')
               for entry in json.loads(path.read_text(encoding='utf-8'))['tolerated']]
    path = folder / 'tolerated.json'
    path.write_text(json.dumps({'tolerated': entries}), encoding='utf-8')
    return path


def until(calls, end_ms):
    """Without the calls after the end. Rounds of a repeated part that start before it stay whole."""
    kept = []
    for call in calls:
        if call[0] == 'repeat':
            _, rounds, period_ms, first_round = call
            rounds = min(rounds, int((end_ms - first_round[0][0]) // period_ms) + 1)
            kept += [['repeat', rounds, period_ms, first_round]] if rounds > 0 else []
        elif call[0] <= end_ms:
            kept.append(call)
    return kept


def vector_for(folder, scenario, tasks, end_ms):
    """The vector of the scenario, reduced to these tasks and this time."""
    path = ROOT / f'specs/vectors/05e-{scenario}.json'
    vector = json.loads(path.read_text(encoding='utf-8'))
    reduced_tasks = {task: until(calls, end_ms) for task, calls in vector['tasks'].items() if task in (tasks or [task])}
    if reduced_tasks == vector['tasks']:
        return path
    vector['tasks'] = reduced_tasks
    vector['order_between_tasks'] = []
    reduced = folder / path.name
    reduced.write_text(json.dumps(vector), encoding='utf-8')
    return reduced


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('program')
    parser.add_argument('scenarios', nargs='*', default=list(SCENARIOS))
    parser.add_argument('--all', action='store_true', help='the first difference of every task')
    arguments = parser.parse_args()
    failed = 0
    with tempfile.TemporaryDirectory() as name:
        folder = pathlib.Path(name)
        tolerated = accepted(folder)
        for scenario in arguments.scenarios:
            start_ms, end_ms, options, tasks = SCENARIOS[scenario]
            trace = folder / f'{scenario}.jsonl'
            subprocess.run([arguments.program, scenario, str(end_ms), str(trace)], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            lines = trace.read_text(encoding='utf-8').splitlines(keepends=True)
            calls = [(json.loads(line), line) for line in lines]
            trace.write_text(''.join(line for call, line in calls if call['t'] >= start_ms and call['task'] in (tasks or [call['task']])), encoding='utf-8')
            run = subprocess.run([sys.executable, '-I', str(ROOT / 'tools/hw/compare_traces.py'), str(vector_for(folder, scenario, tasks, end_ms)), str(trace),
                                  '--tolerated', str(tolerated), *options, *(['--all'] if arguments.all else [])], capture_output=True, text=True, check=False)
            lines = [line for line in (run.stdout + run.stderr).splitlines() if not line.startswith('tolerated ')]
            print(f'{"same     " if run.returncode == 0 else "DIFFERENT"} {scenario}', *(lines if run.returncode else []), sep='\n    ')
            failed |= run.returncode != 0
    sys.exit(failed)


if __name__ == '__main__':
    main()
