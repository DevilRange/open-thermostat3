#!/usr/bin/env python3
"""Compares the table of time zones of the page with the tzdata of this computer: every zone, every hour of the next 366 days (B99).

Not part of run.sh, because the result depends on the tzdata installed here. Needs node, and a tzdata at least as new as the table.
"""
import json
import os
import subprocess
import sys
import time
from datetime import datetime, timezone
from pathlib import Path
from zoneinfo import ZoneInfo

HOURS = 366 * 24
# One-time exceptions that a rule cannot express: summer time stays in the winter of 2026/27, later years follow the rule.
EXCEPTIONS = {'America/Havana'}
ROOT = Path(__file__).resolve().parents[2]
READ_TABLE = """
const { FIXES } = await import('./firmware/web/js/fixes.js');
const { timeZones } = await import('./firmware/web/js/time-zones.js');
FIXES.currentTimeZones = process.argv[1] !== 'off';
console.log(JSON.stringify(timeZones()));
"""


def offsets_by_rule(rule, moments):
    os.environ['TZ'] = rule
    time.tzset()
    return [time.localtime(moment).tm_gmtoff for moment in moments]


def offsets_by_tzdata(name, moments):
    zone = ZoneInfo(name)
    return [int(datetime.fromtimestamp(moment, zone).utcoffset().total_seconds()) for moment in moments]


def main():
    state = 'off' if '--fixes=off' in sys.argv else 'on'
    output = subprocess.run(['node', '--input-type=module', '-e', READ_TABLE, state], cwd=ROOT, check=True, capture_output=True, text=True).stdout
    zones = json.loads(output)
    start = int(datetime.now(timezone.utc).timestamp()) // 3600 * 3600
    moments = range(start, start + HOURS * 3600, 3600)
    by_rule = {rule: offsets_by_rule(rule, moments) for rule in {zone['rule'] for zone in zones}}
    wrong = 0
    for zone in zones:
        hours = sum(a != b for a, b in zip(by_rule[zone['rule']], offsets_by_tzdata(zone['name'], moments)))
        if hours:
            wrong += zone['name'] not in EXCEPTIONS
            print(f"{zone['name']}: {hours} hours wrong with {zone['rule']}{' (known exception)' * (zone['name'] in EXCEPTIONS)}")
    print(f'{len(zones)} zones, {HOURS} hours each: {wrong} zones wrong')
    return 1 if wrong else 0


if __name__ == '__main__':
    sys.exit(main())
