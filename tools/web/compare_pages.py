#!/usr/bin/env python3
"""Compares two web pages state by state: pictures, texts, controls and requests. Both run against the same simulated thermostat.

    compare_pages.py capture FOLDER OUT [--only TEXT] [--screen NAME] [--fixes on] [--browser firefox|webkit]
    compare_pages.py compare REFERENCE NEW [--colour-tolerance N] [--pixels N]

capture opens the page in FOLDER in every state of page_cases.py. compare reads two such recordings, prints one line per state with
the differences, and writes report.md and difference pictures into NEW. Exit code 1 if anything differs.
Our page corrects faults of the original (js/fixes.js). For the comparison capture switches them off; --fixes on records them.
capture opens one browser per screen: start it through tools/run/heavy.sh.
Needs Chrome or Chromium and Pillow (Debian and Ubuntu: python3-pil).
"""

import argparse
import json
import os
import sys
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
from itertools import product
from pathlib import Path

from PIL import Image, ImageChops

from browser import isolate
from capture_page import capture, file_name
from page_cases import CASES, VARIANTS

MOVED_PX = 0.15  # places are recorded with one decimal
LOOKS = ('color', 'size', 'weight')
SAME_PLACE_PX = 6
MARK = (255, 0, 80)
MAX_LINES = 8
SAME, DIFFERENT, FAILED = 'same', 'DIFFERENT', 'FAILED'
BROWSERS = int(os.environ.get('OT3_JOBS', 4))  # set by tools/run/heavy.sh


def compare_pictures(reference, new, tolerance, target):
    """Number of different pixels and what to report. Writes a picture with the differences marked."""
    first, second = (Image.open(path).convert('RGB') for path in (reference, new))
    if first.size != second.size:
        return max(first.width * first.height, 1), [f'picture: size {first.size} became {second.size}']
    difference = ImageChops.difference(first, second)
    strongest = max(high for _, high in difference.getextrema())
    channels = difference.split()
    changed = ImageChops.lighter(ImageChops.lighter(channels[0], channels[1]), channels[2]).point(lambda value: 255 if value > tolerance else 0)
    pixels = changed.histogram()[255]
    if not pixels:
        return 0, []
    marked = Image.blend(second, Image.new('RGB', second.size, 'white'), 0.6)
    marked.paste(MARK, mask=changed)
    target.parent.mkdir(exist_ok=True)
    marked.save(target)
    left, top, right, bottom = changed.getbbox()
    return pixels, [f'picture: {pixels} pixels differ, by up to {strongest} of 255, all within x {left}-{right}, y {top}-{bottom}']


def pair_texts(reference, new):
    """Pairs equal texts in order of appearance. Returns pairs, texts that vanished, texts that are new."""
    waiting = {}
    for item in new:
        waiting.setdefault(item['text'], []).append(item)
    pairs, gone = [], []
    for item in reference:
        if waiting.get(item['text']):
            pairs.append((item, waiting[item['text']].pop(0)))
        else:
            gone.append(item)
    return pairs, gone, [item for items in waiting.values() for item in items]


def compare_texts(reference, new):
    pairs, gone, added = pair_texts(reference, new)
    lines, moves = [], {}
    for old in gone:
        near = next((item for item in added if abs(item['x'] - old['x']) + abs(item['y'] - old['y']) < SAME_PLACE_PX), None)
        if near:
            added.remove(near)
            lines.append(f'text: "{old["text"]}" became "{near["text"]}"')
        else:
            lines.append(f'text: "{old["text"]}" is missing')
    lines += [f'text: "{item["text"]}" is extra' for item in added]
    for old, now in pairs:
        shift = tuple(round(now[axis] - old[axis], 1) for axis in ('x', 'y'))
        if max(map(abs, shift)) > MOVED_PX:
            moves.setdefault(shift, []).append(old['text'])
        for look in LOOKS:
            if old[look] != now[look]:
                lines.append(f'text: "{old["text"]}" has {look} {now[look]} instead of {old[look]}')
    for (across, down), texts in moves.items():
        more = f' and {len(texts) - 1} more' if len(texts) > 1 else ''
        lines.append(f'text: "{texts[0]}"{more} moved by {across:+} px across, {down:+} px down')
    return lines


def compare_controls(reference, new):
    first, second = (Counter(json.dumps(item, sort_keys=True, ensure_ascii=False) for item in items) for items in (reference, new))
    return ([f'control is missing or different: {item}' for item in (first - second).elements()]
            + [f'control is extra or different: {item}' for item in (second - first).elements()])


def compare_requests(reference, new):
    """What a person's actions send must be equal, in the same order. What a page reads may differ and is only a note."""
    def show(action):
        return f"{action['kind']} {action['target']}" + ('' if action['body'] is None else f" {json.dumps(action['body'], ensure_ascii=False)}")

    old, now = ([show(action) for action in record['actions']] for record in (reference, new))
    lines = [f'request: {now[index] if index < len(now) else "nothing"}  instead of  {old[index] if index < len(old) else "nothing"}'
             for index in range(max(len(old), len(now))) if old[index:index + 1] != now[index:index + 1]]
    lines += [f'{name} of the page: {new[name]} instead of {reference[name]}' for name in ('address', 'title') if new[name] != reference[name]]
    lines += [f'connection to another computer: {address}' for address in sorted(set(new['foreign']) - set(reference['foreign']))]
    notes = [f'reads {address} in addition' for address in new['loads'] if address not in reference['loads']]
    notes += [f'does not read {address}' for address in reference['loads'] if address not in new['loads']]
    return lines, notes


def compare_case(case, variant, folders, options):
    """Compares one state on one screen. Returns verdict, differences and notes."""
    name = file_name(case, variant)
    try:
        old, now = (json.loads((folder / f'{name}.json').read_text()) for folder in folders)
    except FileNotFoundError as error:
        return FAILED, [f'not recorded: {error.filename}'], []
    if old['error'] or now['error']:
        return FAILED, [f"steps failed: reference {old['error'] or 'ok'}, new {now['error'] or 'ok'}"], []
    pictures = [folder / f'{name}.png' for folder in folders]
    pixels, lines = compare_pictures(*pictures, options.colour_tolerance, folders[1] / 'differences' / f'{name}.png')
    if pixels <= options.pixels:
        lines = []
    lines += compare_texts(old['texts'], now['texts']) + compare_controls(old['controls'], now['controls'])
    requests, notes = compare_requests(old, now)
    lines += requests
    return DIFFERENT if lines else SAME, lines, notes


def compare(options):
    folders = [options.reference, options.new]
    counts, report = Counter(), ['# Comparison of two pages', '', f'Reference: `{folders[0]}`. New: `{folders[1]}`.', '']
    for case, variant in product(*selected(options)):
        verdict, lines, notes = compare_case(case, variant, folders, options)
        counts[verdict] += 1
        shown = lines[:MAX_LINES] + ([f'... and {len(lines) - MAX_LINES} more'] if len(lines) > MAX_LINES else [])
        if verdict != SAME or notes:
            report += [f'## {case.name}, {variant.name}: {verdict}'] + [f'- {line}' for line in shown + notes] + ['']
        if verdict != SAME:
            print(f'{verdict:14} {case.name}, {variant.name}', *(f'    {line}' for line in shown), sep='\n')
    summary = ', '.join(f'{number} {verdict}' for verdict, number in counts.items())
    report.insert(3, f'Result: {summary}.')
    (options.new / 'report.md').write_text('\n'.join(report) + '\n')
    print(summary)
    return 1 if counts[DIFFERENT] + counts[FAILED] else 0


def selected(options):
    """The states and the screens the person asked for."""
    cases = [case for case in CASES if options.only.lower() in case.name.lower()]
    return cases, [variant for variant in VARIANTS if options.screen in variant.name]


def capture_all(options):
    """Records the page, each screen in a process of its own."""
    cases, variants = selected(options)
    with ProcessPoolExecutor(BROWSERS) as workers:
        how = {'fixes': options.fixes == 'on', 'kind': options.browser}
        jobs = [workers.submit(capture, options.folder, options.out, cases, [variant], **how) for variant in variants]
        for job in jobs:
            job.result()
    print(f'{len(cases)} states on {len(variants)} screens recorded in {options.out}')
    return 0


def read_options():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(required=True)
    recorder = commands.add_parser('capture')
    recorder.add_argument('folder', type=Path)
    recorder.add_argument('out', type=Path)
    recorder.add_argument('--fixes', choices=('on', 'off'), default='off', help='on: our page with its fixes; off: as the original, for a comparison')
    recorder.add_argument('--browser', choices=('chrome', 'firefox', 'webkit'), default='chrome', help='for the others see README.md')
    recorder.set_defaults(action=capture_all)
    comparer = commands.add_parser('compare')
    comparer.add_argument('reference', type=Path)
    comparer.add_argument('new', type=Path)
    comparer.add_argument('--colour-tolerance', type=int, default=0, help='difference per colour channel, 0 to 255, that does not count')
    comparer.add_argument('--pixels', type=int, default=0, help='number of different pixels that does not count')
    comparer.set_defaults(action=compare)
    for command in (recorder, comparer):
        command.add_argument('--only', default='', help='only states whose name contains this text')
        command.add_argument('--screen', default='', help='only screens whose name contains this text, for example phone or dark')
    return parser.parse_args()


def main():
    options = read_options()
    if options.action is capture_all:
        isolate()
    sys.exit(options.action(options))


if __name__ == '__main__':
    main()
