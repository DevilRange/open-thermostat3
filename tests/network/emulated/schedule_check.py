#!/usr/bin/env python3
"""The schedule page of the real image with as many points as can be stored: the stack of `main` and the time for the rows. Usage:
  OT3_VARIANT=house-emulator OT3_FILE=page.raw OT3_END_MS=175000 OT3_TAP_MS=1200 OT3_TAPS=$(python3 -I tests/network/emulated/schedule_check.py taps) \\
      OT3_GDB_SCRIPT=$PWD/tests/device/emulator_picture.py tests/network/emulated/run_unit.sh python3 -I tests/network/emulated/schedule_check.py PORT
The finger opens the page with the most rows there can be. They are written so short that no point can be deleted: what stays is written anew, with all its
quotation marks, and is too long then. So the web page stores the most points of the usual form while the page is open; the finger deletes four of them and
adds two. The debugger then says how much of each stack was never used (firmware/build/unit.console.gdb), and the unit's own log how long the passes of the
main loop took: times of the emulator, not of the unit. On a busy computer nobody may look at the glass during a whole touch: then the number of points is
wrong at the end, but the figures before that hold for what has happened."""
import json
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import web_check  # noqa: E402
from web_check import JSON, Failure, ask, expect, state  # noqa: E402

LONGEST = 3999   # characters of a stored schedule
OTHER_DAYS = len(',"tu":[]') * 6   # the first point that is added on the screen brings the names of all days
SHORTEST, USUAL = ('{mo:[', "{t:'0:0',v:5}"), ('{"mo":[', '{"t":"0:0","v":5}')
OPENED_MS, CHANGED_MS, BETWEEN_MS = 50_000, 90_000, 8_000   # a tap has to wait until the rows of the one before are there
MENU, TILE, SECOND_DELETE, PLUS, ADD = (436, 76), (350, 366), (416, 238), (240, 437), (131, 430)
DELETED, ADDED = 4, 2
CHANGES = [*[SECOND_DELETE] * DELETED, *[PLUS, ADD] * ADDED]
TAPS = [(start + place * BETWEEN_MS, *tap) for start, taps in ((OPENED_MS, [MENU, TILE]), (CHANGED_MS, CHANGES)) for place, tap in enumerate(taps)]


def patient(path):
    """The main loop has no time for the web server while it builds the rows."""
    for _ in range(10):
        try:
            return state(path)
        except (Failure, OSError):
            time.sleep(1)
    return state(path)


def points():
    """How many are stored: every one is an object, and so is the whole."""
    return patient('/schedule-state')['schedule'].count('{') - 1


def uptime_s():
    return patient('/system-status')['uptime']


def wait_until(milliseconds):
    while uptime_s() < milliseconds / 1000:
        time.sleep(1)


def store_most(form, room, deadline_ms):
    """As many points of this form as fit in `room` characters, all on one day."""
    head, entry = form
    count = (room - len(head) - len(']}') + 1) // (len(entry) + 1)
    schedule = head + ','.join([entry] * count) + ']}'
    status, _, text = ask('POST', '/save-schedule', json.dumps({'skd': schedule}), JSON)
    expect(status == 200, f'/save-schedule: {status} {text}')
    expect(points() == count, f'{points()} points are there instead of {count}')
    now = uptime_s()
    expect(now < deadline_ms / 1000, f'stored {now} s after the start, too late for the next tap')
    print(f'{count} points, {len(schedule)} characters, stored {now} s after the start')
    return count


def main(port):
    web_check.PORT = int(port)
    console = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../firmware/build/unit.console')
    store_most(SHORTEST, LONGEST, OPENED_MS)
    wait_until(OPENED_MS + 3 * BETWEEN_MS)
    count = store_most(USUAL, LONGEST - OTHER_DAYS, CHANGED_MS)
    wait_until(TAPS[-1][0] + BETWEEN_MS)
    left = points()
    print(f'{left} points after {DELETED} were deleted and {ADDED} added on the screen')
    end = time.monotonic() + float(os.environ.get('OT3_WAIT_S', '600'))
    while time.monotonic() < end:   # until the debugger has stopped the unit
        with open(console + '.gdb', encoding='utf-8', errors='replace') as file:
            debugger = file.read()
        if 'picture:' in debugger:
            break
        time.sleep(1)
    expect('picture:' in debugger, 'the debugger has measured nothing')
    print('\n'.join(re.findall(r'^(?:stack|picture):.*', debugger, re.MULTILINE)))
    with open(console, encoding='utf-8', errors='replace') as file:
        print('\n'.join(re.findall(r'.*(?:a pass of the main loop|watch:|schedule).*', file.read())))
    expect(left == count - DELETED + ADDED, f'{left} points after the taps instead of {count - DELETED + ADDED}')


if __name__ == '__main__':
    if sys.argv[1] == 'taps':
        print(','.join(':'.join(map(str, tap)) for tap in TAPS))
    else:
        main(sys.argv[1])
