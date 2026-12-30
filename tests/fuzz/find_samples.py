#!/usr/bin/env python3
"""Finds the smallest input for every place that a fuzz target counts (accepted.h) and that its samples do not reach yet.

Usage: find_samples.py <program> <folder with inputs that it has found> <folder for the samples>
The folder with inputs is made by a run of the program: <program> -max_total_time=60 <folder>. Needed again when a target
reads its input in another way: then its old samples no longer get to their places, and the gate says so.
"""
import pathlib
import re
import subprocess
import sys


def places_of(program, sample):
    """Place and count for a single input."""
    run = subprocess.run([program, '-verbosity=0', sample], capture_output=True, timeout=60, check=False)
    if run.returncode != 0:
        sys.exit(f'{sample}: the program ends with {run.returncode}, a finding?')
    lines = run.stderr.decode(errors='replace')
    return {name: int(count) for name, count in re.findall(r'^(?:NEVER REACHED|reached): (.*): (\d+)$', lines, re.M)}


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    program, found, target = sys.argv[1], pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])
    missing = None
    for sample in sorted(target.iterdir()) if target.is_dir() else []:
        counts = places_of(program, sample)
        missing = {place for place in counts if counts[place] == 0 and (missing is None or place in missing)}
    if missing == set():
        return
    for sample in sorted(found.iterdir(), key=lambda path: (path.stat().st_size, path.name)):
        counts = places_of(program, sample)
        missing = set(counts) if missing is None else missing
        for place in sorted(place for place in missing if counts.get(place, 0) > 0):
            name = re.sub(r'[^a-z0-9]+', '-', place.lower()).strip('-')
            target.mkdir(parents=True, exist_ok=True)
            (target / name).write_bytes(sample.read_bytes())
            print(f'{target.name}/{name}: {sample.stat().st_size} bytes')
            missing.discard(place)
        if not missing:
            return
    sys.exit(f'{target.name}: no input for: {", ".join(sorted(missing or ["anything, the folder is empty"]))}')


main()
