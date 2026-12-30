"""Lets the device's own C library work out the time zones of the page's table (B99). For firmware/debug_emulator.sh time_zones FILE.

Stops where the application sets its zone, and calls setenv, tzset and localtime_r of the image for every rule of firmware/web/js/time-zones.js:
one minute before and after each change of 2027, and in the middle of January and July. The answers have to be those of this computer's C library.
FILE gets a line per rule: the rule, "same" or the moments (UTC) with both offsets in minutes."""
import calendar
import json
import os
import pathlib
import struct
import subprocess
import sys
import time

import gdb

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tests/device'))
from emulator_gdb import number, skip_endless_waits  # noqa: E402

READ_TABLE = "const { timeZones } = await import('./firmware/web/js/time-zones.js'); console.log(JSON.stringify(timeZones()));"
FIRST = calendar.timegm((2027, 1, 1, 0, 0, 0))
DAYS = 365


def offset_here(moment):
    return time.localtime(moment).tm_gmtoff // 60


def moments_of(rule):
    """Moments worth asking for, and the offsets of this computer."""
    os.environ['TZ'] = rule
    time.tzset()
    moments = [FIRST + 14 * 86400, FIRST + 195 * 86400]
    before = offset_here(FIRST)
    for minute in range(15, DAYS * 1440, 15):
        now = offset_here(FIRST + minute * 60)
        if now != before:
            change = next(m for m in range(minute - 14, minute + 1) if offset_here(FIRST + m * 60) == now)
            moments += [FIRST + (change - 1) * 60, FIRST + (change + 1) * 60]
        before = now
    return [(moment, offset_here(moment)) for moment in moments]


def offset_on_device(memory, buffer, moment):
    memory.write_memory(buffer, struct.pack('<q', moment))
    number(f'((void* (*)(const void*, void*))localtime_r)((void*){buffer}, (void*){buffer + 8})')
    second, minute, hour, day, month, year = struct.unpack('<6i', bytes(memory.read_memory(buffer + 8, 24)))
    return (calendar.timegm((year + 1900, month + 1, day, hour, minute, second)) - moment) // 60


def main():
    output = subprocess.run(['node', '--input-type=module', '-e', READ_TABLE], cwd=ROOT, check=True, capture_output=True, text=True).stdout
    zones = json.loads(output)
    rules = sorted({zone['rule'] for zone in zones}, key=lambda rule: ('/71' not in rule, rule))
    skip_endless_waits()
    gdb.Breakpoint('tzset', temporary=True)
    gdb.execute('continue')
    gdb.execute('finish')
    gdb.execute('set $intenable = 0')  # no interrupts: a change of tasks would lose the function that GDB has called
    memory = gdb.selected_inferior()
    buffer = number('((void* (*)(unsigned))malloc)(256)')
    wrong = 0
    begun = time.monotonic()
    with open(os.environ['OT3_FILE'], 'w', encoding='utf-8') as file:
        for rule in rules:
            memory.write_memory(buffer + 64, rule.encode() + b'\0')
            memory.write_memory(buffer + 60, b'TZ\0')
            number(f'((int (*)(const char*, const char*, int))setenv)((char*){buffer + 60}, (char*){buffer + 64}, 1)')
            gdb.execute('call ((void (*)(void))tzset)()', to_string=True)
            answers = [(moment, here, offset_on_device(memory, buffer, moment)) for moment, here in moments_of(rule)]
            different = [f'{time.strftime("%Y-%m-%d %H:%M", time.gmtime(moment))}: {here} here, {there} there' for moment, here, there in answers if here != there]
            wrong += bool(different)
            print(round(time.monotonic() - begun, 1), rule, len(answers), '; '.join(different) or 'same', sep='\t', file=file, flush=True)
    print(f'zones: {len(zones)}, rules: {len(rules)}, rules with another result on the device: {wrong}')


main()
gdb.execute('kill')
