"""A finger opens every page of the screen while burner protection (F05) lets the burner rest; then the stacks of all tasks, as emulator_tasks.py writes them.

Runs inside of GDB, started by firmware/debug_emulator.sh. The room gets 0.2 C colder after 15 s, so that the unit asks for heat.
The first line of FILE tells which pages were opened and when, by the ticks of FreeRTOS. With OT3_PULSE_EVERY=N the second chip also gets its restart (F13) in every Nth pass
of the main loop meanwhile; the line then ends with their number."""
import itertools
import os
import sys

import gdb

HERE = os.path.dirname(os.path.realpath(__file__))
sys.path.insert(0, HERE)
from emulator_gdb import At, address_of, argument, connect_room_sensor, number, return_at_once, return_values, skip_endless_waits  # noqa: E402
from emulator_pulse import given, make_due  # noqa: E402

UP = 3
PAGES = ('heating', 'water', 'sensor', 'schedule', 'wifi', 'display', 'info', 'reset', 'menu', 'second menu')
START_MS = 100_000


def tap(x, y):
    return [(x, y)] * 2


def drag(x, y, to_x, to_y, parts=5):
    return [(x + (to_x - x) * i // parts, y + (to_y - y) * i // parts) for i in range(parts + 1)]


MENU, NEXT = tap(436, 76), tap(446, 256)
UL, UR, LL, LR = tap(130, 146), tap(350, 146), tap(130, 366), tap(350, 366)
UPWARD, DOWNWARD = drag(200, 360, 200, 190), drag(200, 200, 200, 350)
REST = [None] * 40   # looks without a finger: the page is drawn anew with the rest of the burner
WALK = [REST, tap(5, 475), MENU, UL, REST, MENU, UL, REST, MENU, UR, MENU, LL, UPWARD, UPWARD, UPWARD, DOWNWARD,
        MENU, LR, UPWARD, UPWARD, tap(416, 238), UPWARD, tap(416, 184), DOWNWARD,
        tap(240, 437), tap(143, 172), drag(306, 267, 306, 225), tap(427, 118), tap(131, 430),
        tap(112, 130), tap(430, 130), drag(400, 300, 100, 300), tap(240, 437), tap(349, 430),
        MENU, NEXT, UL, MENU, NEXT, UR, UPWARD, UPWARD, UPWARD, MENU, NEXT, LL, UPWARD, MENU, NEXT, LR, MENU, UL, REST]
steps = [point for step in WALK for point in step + [None] * UP]
looks, opened = itertools.count(), []
pulse_every, passes, pulses = int(os.environ.get('OT3_PULSE_EVERY', '0')), itertools.count(), [0]


def ticks():
    return number('(unsigned)xTickCount')


def finger():
    if ticks() < START_MS:
        return False
    look = next(looks)
    if look >= len(steps):
        return True
    if steps[look]:
        data = f'((lv_indev_data_t*){argument(1):#x})'
        for field, value in zip(('point.x', 'point.y', 'state'), (*steps[look], 1)):
            gdb.execute(f'set {data}->{field} = {value}')
        return_at_once()
    return False


def before_pulse():
    if ticks() >= START_MS and next(passes) % pulse_every == 0:
        make_due()
    pulses[0] = given()
    return False


def answer():
    room = 21.05 if ticks() < 15_000 else 20.85
    return_values(0, round((room + 50) / 200 * 2**20), 2**19)


skip_endless_waits()
connect_room_sensor(21.05, answer)
At(address_of('ot3::screen::Screen::open(ot3::screen::PageName)'), lambda: opened.append(f'{PAGES[argument(1)]}@{ticks()}'))
At(address_of('ot3::display::Display::read_touch(_lv_indev_drv_t*, lv_indev_data_t*)'), finger)
if pulse_every:
    At(address_of('ot3::link::ChipRestart::pass(ot3::link::ChipRestart::PassInput const&)'), before_pulse)
with open(os.environ['OT3_FILE'], 'w', encoding='utf-8') as lines:
    gdb.execute('continue', to_string=True)
    print(f'opened: {", ".join(opened)}; end at tick {ticks()}' + (f'; {pulses[0]} pulses' if pulse_every else ''), file=lines)
    lines.write(gdb.execute(f'source {HERE}/emulator_tasks.py', to_string=True))
gdb.execute('kill')
