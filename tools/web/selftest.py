#!/usr/bin/env python3
"""Proves that compare_pages.py finds planted faults, names them, and reports nothing for an unchanged page.

    selftest.py

Uses a small page of its own. Needs what compare_pages.py needs. Exit code 1 if a fault is missed or an equal page is reported.
"""

import sys
import tempfile
from argparse import Namespace
from pathlib import Path

from browser import isolate
from capture_page import capture, file_name
from compare_pages import DIFFERENT, SAME, compare_case
from page_cases import CASES, VARIANTS, Case

PAGE = '''<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><title>Self-test</title>
<style>body{margin:16px;font:16px sans-serif;color:#112233}p{margin:0 0 8px}</style></head>
<body><p id="first">Room 20.4°</p><p id="second">Boiler 41.3°</p><button id="boost">Boost</button>
<script>
let minutes = 60;
document.getElementById('boost').onclick = () => fetch('/hold', {method: 'POST', body: JSON.stringify({mode: 'boost', minutes})});
</script></body></html>'''
CASE = Case('self-test', '/', 'normal', (('click', 'Boost'), ('leave',)))
SCREEN = VARIANTS[0]
STRICT = Namespace(colour_tolerance=0, pixels=0)

# Fault: (what is added to the page, a part of the line that has to report it)
FAULTS = {
    'nothing changed': ('', None),
    'element moved by 1 px': ('<style>#second{position:relative;left:1px}</style>', 'moved by +1 px across'),
    'colour one step off': ('<style>#second{color:#112234}</style>', 'has color rgb(17, 34, 52) instead of rgb(17, 34, 51)'),
    'wrong text': ('<script>document.getElementById("second").textContent="Boiler 41.4°"</script>', '"Boiler 41.3°" became "Boiler 41.4°"'),
    'changed request': ('<script>minutes=61</script>', '"minutes": 61'),
    'request left out': ('<script>document.getElementById("boost").onclick=null</script>', 'request: nothing  instead of  POST /hold'),
    'shape without text': ('<style>#boost{border-radius:9px}</style>', 'pixels differ'),
    'state for screen readers': ('<script>document.getElementById("boost").setAttribute("aria-pressed","true")</script>', '"pressed": "true"'),
}


def check(name, folder, reference):
    """Records the page with one fault and compares it. Returns True if the result is the expected one."""
    inject, expected = FAULTS[name]
    new = folder / name.replace(' ', '-')
    capture(folder, new, [CASE], [SCREEN], inject)
    verdict, lines, _ = compare_case(CASE, SCREEN, [reference, new], STRICT)
    passed = verdict == SAME if expected is None else verdict == DIFFERENT and any(expected in line for line in lines)
    print(f"{'ok' if passed else 'WRONG':6} {name}", *(f'         {line}' for line in lines), sep='\n')
    return passed


def main():
    isolate()
    with tempfile.TemporaryDirectory() as name:
        folder = Path(name)
        (folder / 'index.html').write_text(PAGE)
        reference = folder / 'reference'
        capture(folder, reference, [CASE], [SCREEN])
        results = [check(fault, folder, reference) for fault in FAULTS]
    results.append(len({file_name(case, SCREEN) for case in CASES}) == len(CASES))
    print('ok    ' if results[-1] else 'WRONG ', 'every state has a file name of its own')
    print(f'{sum(results)} of {len(results)} as expected')
    sys.exit(0 if all(results) else 1)


if __name__ == '__main__':
    main()
