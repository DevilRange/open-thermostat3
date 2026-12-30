#!/usr/bin/env python3
"""Reads the text that the comparison with the original's recordings gives for a page, and says what is new against an earlier one.

    read_comparison.py RESULT [EARLIER]

Prints the counts and every area with more than 2 of 255; with EARLIER also every area that was not there before. Exit code 1 if there is
a new area, fewer equal pictures, or a difference in texts, controls or requests. A line it does not understand ends it with an error:
once an area at "y 329.5" was skipped silently, and a moved button went unnoticed.
"""

import re
import sys
from pathlib import Path

NUMBER = r'(\d+(?:\.\d+)?)'
AREA = re.compile(rf'\[(\d+)x, e\.g\. (\S+?)--(\S+)\] x {NUMBER}, y {NUMBER}, {NUMBER} x {NUMBER}: (\d+) pixels, up to (\d+) of 255')
RECORDINGS = re.compile(r'(\d+) recordings compared, (\d+) without difference')
PICTURES = re.compile(r'(\d+) pictures compared, (\d+) equal, (\d+) with colour steps')
STEPS_ONLY = 'only colour steps of 1 or 2 of 255'
STEP = 2


def read(path):
    """Returns (recordings, equal ones), (pictures, equal ones, only steps), {(screen, place, size, pixels, strongest): (how often, state)}."""
    text, areas = Path(path).read_text(encoding='utf-8'), {}
    counts = [pattern.findall(text) for pattern in (RECORDINGS, PICTURES)]
    if [len(found) for found in counts] != [1, 1]:
        sys.exit(f'{path}: not one line each about recordings and pictures; is the comparison still running?')
    for line in text.splitlines():
        if not line.startswith('[') or STEPS_ONLY in line:
            continue
        found = AREA.fullmatch(line.strip())
        if not found:
            sys.exit(f'{path}: this line is not understood: {line}')
        often, state, screen, x, y, width, height, pixels, strongest = found.groups()
        areas[(screen, f'x {x}, y {y}', f'{width} x {height}', int(pixels), int(strongest))] = (int(often), state)
    return tuple(map(int, counts[0][0])), tuple(map(int, counts[1][0])), areas


def show(title, areas):
    print(f'{title}: {len(areas)}')
    for (screen, place, size, pixels, strongest), (often, state) in sorted(areas.items(), key=lambda area: -area[0][-1]):
        print(f'  {often}x {state}, {screen}: {place}, {size}, {pixels} pixels, up to {strongest}')


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    recordings, pictures, areas = read(sys.argv[1])
    print(f'{recordings[0]} recordings, {recordings[1]} without difference; {pictures[0]} pictures, {pictures[1]} equal, {pictures[2]} with steps of at most {STEP}')
    show(f'areas with more than {STEP} of 255', {area: seen for area, seen in areas.items() if area[-1] > STEP})
    is_worse = recordings[0] != recordings[1]
    if len(sys.argv) == 3:
        _, before, known = read(sys.argv[2])
        new = {area: seen for area, seen in areas.items() if area not in known}
        show('new areas', new)
        print(f'equal pictures before: {before[1]} of {before[0]}')
        is_worse = is_worse or bool(new) or pictures[1] < before[1]
    sys.exit(int(is_worse))


if __name__ == '__main__':
    main()
