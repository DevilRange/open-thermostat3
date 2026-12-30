#!/usr/bin/env python3
"""F11, the whole comparison with one command: all storages, all single cases, and the whole images in turn on one flash.

    tools/run/heavy.sh python3 -I tools/hw/moving_all.py COMMIT PROGRAM IMAGE FOLDER [NAME ...]

COMMIT: what is to be proven; program, image and checks must be from it. PROGRAM: our device_moving, built for the PC, with storage_cuts beside it in ../update. IMAGE: a folder with open_thermostat3.bin and .elf of the build for the house. FOLDER: for the
files; the output of each case is there as NAME.txt. NAME: only these cases, to run parts side by side in folders of their own; the last line then says how many were left out. Every part names its commit in its first line. The last lines count the cases that ran, the skipped ones and the differences.
Ends with 0 only if every case (with NAME: every chosen one) ran, none was skipped, nothing differs, and program, image and checks are from COMMIT without changed files.
"""
import os
import re
import subprocess
import sys
import time

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from moving import SKIPPED, STORAGES
from moving_cases import CASES

WHOLE_IMAGES = 'fresh-1-original', 'typical-1-original', 'full-3-ours', 'brim-0'  # storages that moving.py leaves in FOLDER; brim-0 is that of moving_cases.py


def run(folder, name, command):
    """One case: what it printed, and its exit code."""
    path = os.path.join(folder, name + '.txt')
    with open(path, 'w', encoding='utf-8') as file:
        code = subprocess.run([sys.executable, '-I', *command], stdout=file, stderr=subprocess.STDOUT, check=False).returncode
    with open(path, encoding='utf-8', errors='replace') as file:
        return file.read(), code


def all_cases(program, image, folder):
    """Name and command of each."""
    tool = {name: os.path.join(HERE, name + '.py') for name in ('moving', 'moving_cases', 'unit_moving')}
    cases = [(f'storage-{name}', [tool['moving'], program, folder, name]) for name in (*STORAGES, 'crowded', 'overcrowded')]
    cases += [(f'case-{name}', [tool['moving_cases'], program, folder, name]) for name in CASES]
    return cases + [(f'image-{name}', [tool['unit_moving'], image, folder, name]) for name in WHOLE_IMAGES]


def main():
    if sys.argv[1:] == ['--cases']:
        print('\n'.join(name for name, _ in all_cases('', '', '')))
        return
    if len(sys.argv) < 5:
        sys.exit(__doc__)
    wanted, program, image, folder, *chosen = sys.argv[1:]
    begin = time.monotonic()
    os.makedirs(folder, exist_ok=True)
    cases = all_cases(program, image, folder)
    unknown = set(chosen) - {name for name, _ in cases}
    if unknown:
        sys.exit(f'no such case: {", ".join(sorted(unknown))}')
    everything = len(cases)
    cases = [case for case in cases if not chosen or case[0] in chosen]
    differences, skipped, broken, commits = 0, [], [], {}
    for name, command in cases:
        started = time.monotonic()
        text, code = run(folder, name, command)
        found = re.findall(r'^(\d+) differences$', text, re.M)
        if code == SKIPPED:
            skipped.append(name)
        elif code not in (0, 1) or len(found) != 1 or bool(code) != bool(int(found[0])):
            broken.append(name)  # neither a result nor skipped: it stopped on the way
        else:
            differences += int(found[0])
        for line in re.findall(r'^(?:program|image): .*$', text, re.M):
            for commit in re.findall(r'\bcommit ([^,;\s]+)', line):
                commits.setdefault(commit, name)
        print(f'{name}: ' + ('skipped' if code == SKIPPED else 'BROKEN OFF' if name in broken else f'{found[0]} differences') + f' ({(time.monotonic() - started) / 60:.1f} min)', flush=True)
        print(''.join(f'{line}\n' for line in text.splitlines() if line.startswith('  !')), end='', flush=True)
    print(f'commit: {", ".join(commits) or "unknown"}')
    same = len(commits) == 1 and len(wanted) >= 7 and all(commit[:7] == wanted[:7] and not commit.endswith('-dirty') for commit in commits)
    if not same:
        print(f'! not everything is from {wanted} without changed files: ' + (', '.join(f'{commit} in {name}' for commit, name in commits.items()) or 'no part names its commit'))
    print(f'{(time.monotonic() - begin) / 60:.0f} minutes')
    print(f'{len(cases)} cases: {len(cases) - len(skipped) - len(broken)} ran, {len(skipped)} skipped, {len(broken)} broken off; {differences} differences'
          + (f'; {everything - len(cases)} left out' if len(cases) < everything else ''))
    sys.exit(0 if same and not (skipped or broken or differences) else 1)


if __name__ == '__main__':
    main()
