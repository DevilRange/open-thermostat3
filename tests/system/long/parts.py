"""One part of the long run of the simulated house, with a table that can be read while it runs.
Usage: tools/run/heavy.sh python3 tests/system/long/parts.py FOLDER FROM TO [COMMAND...]
FOLDER holds the program `l` (system_long) and the file `commit`. COMMAND: `fixes` (default), `pairs` or `all-but-one` with their options, for example
`fixes --seed 5001 --runs 40`. FROM and TO are the numbers of the combinations, counted from 1. Every finished combination adds a line to
FOLDER/results.txt at once, several parts may write there side by side; the program's whole output is in FOLDER/log-*.txt. Exit code: that of the program."""
import fcntl
import os
import pathlib
import re
import subprocess
import sys
import time

HEAD = ('commit | run | number | verdict | fix | runs | condition met | different | broken by the original, not with the fix | side effects | '
        'not equal again | newly broken rules | excused by the list (which faults) | finished | seconds\n')
LINE = re.compile(r'^(\d+)/(\d+) (.{12})(.*?): (\d+) runs, condition met in (\d+), looked at equal again in \d+, different in (\d+), cured (\d+), side effects (\d+), '
                  r'not equal again (\d+), newly broken rules (\d+), ended by one more fix \d+, broken by listed faults of the original (\d+)( \([^)]*\))?')


def add(table, text):
    with table.open('a') as file:
        fcntl.flock(file, fcntl.LOCK_EX)
        file.seek(0, 2)
        file.write(('' if file.tell() else HEAD) + text)


def main():
    folder, first, last = pathlib.Path(sys.argv[1]), sys.argv[2], sys.argv[3]
    command = sys.argv[4:] or ['fixes']
    kind = '-'.join(re.sub('^-+', '', word) for word in command)
    commit = (folder / 'commit').read_text().strip()
    table = folder / 'results.txt'
    call = [folder / 'l', *command, '--from', first, '--to', last, '--jobs', os.environ.get('OT3_JOBS', '1')]
    begin = time.monotonic()
    with (folder / f'log-{kind}-{first}-{last}.txt').open('w') as details:
        program = subprocess.Popen(call, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        for line in program.stdout:
            details.write(line)
            details.flush()
            if found := LINE.match(line):
                number, _, verdict, fix, runs, met, different, cured, side, equal, new, excused, which = found.groups()
                seconds, begin = time.monotonic() - begin, time.monotonic()
                add(table, ' | '.join([commit, kind, number, verdict.strip(), fix, runs, met, different, cured, side, equal, new, excused + (which or ''),
                                       time.strftime('%H:%M'), f'{seconds:.0f}']) + '\n')
            elif line.startswith('in all:'):
                add(table, f'# {kind} {first} to {last}: {line}')
    code = program.wait()
    print(f'{kind} {first} to {last}: exit code {code}')
    return code


if __name__ == '__main__':
    sys.exit(main())
