"""Reads the picture out of the real image while it runs in the emulator: the frame buffer in PSRAM, as the LCD unit would send it to the panel.

Runs inside of GDB, started by firmware/debug_emulator.sh. The PC draws the same with device_picture; tests/device/compare_pictures.py compares them.
Settings by environment: OT3_FILE = file to write, OT3_END_MS = when, OT3_TAPS = "2500:436:76,..." touches the glass at 2500 ms at x 436, y 76. The emulator has
no touch controller, so the finger comes in where our code gives it to LVGL. OT3_ROOM = temperature of the room in degrees; without it there is no sensor.
OT3_TAP_MS = how long a touch lasts, 400 if missing: with a web page in use a pass of the main loop can take that long, and nobody looks at the glass meanwhile.
OT3_BREAK = "function=code,...": these functions of ESP-IDF fail with this error."""
import os
import sys

import gdb

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
from emulator_gdb import At, Panel, address_of, argument, break_functions, connect_room_sensor, number, return_at_once, skip_endless_waits  # noqa: E402

TAP_MS = int(os.environ.get('OT3_TAP_MS', '400'))
MAIN_STACK = 6144   # as in sdkconfig.defaults
end_ms = int(os.environ['OT3_END_MS'])
taps = [tuple(map(int, tap.split(':'))) for tap in os.environ.get('OT3_TAPS', '').split(',') if tap]
seen = {'touches': 0}


def print_stacks():
    """How much of each stack was never used: FreeRTOS fills a new stack with 0xa5, and it grows downwards."""
    stacks = {name: f"&'ot3::reserved::{name}_task()::memory'.stack" for name in ('boiler', 'smart_home')}
    stacks = {name: (number(f'(unsigned){place}'), number(f'sizeof(*{place})')) for name, place in stacks.items()}
    own = f'((TCB_t*)pxCurrentTCBs[{gdb.selected_thread().num - 1}])'
    stacks['main'] = (number(f'(unsigned){own}->pxStack'), MAIN_STACK)
    for name, (start, size) in stacks.items():
        content = gdb.selected_inferior().read_memory(start, size).tobytes()
        unused = len(content) - len(content.lstrip(b'\xa5'))
        print(f'stack: {name} {size} bytes, never used {unused} ({unused * 100 // size} %)')


def write_picture():
    first, distances = panel.write_picture(os.environ['OT3_FILE'])
    print(f"picture: frame buffer at {first:#x}, bytes from line to line {distances}, finger seen {seen['touches']} times")


def read_touch():
    now = number('(unsigned)xTickCount')
    if now >= end_ms:
        print_stacks()
        write_picture()
        return True
    for start, x, y in taps:
        if start <= now < start + TAP_MS:
            data = f'((lv_indev_data_t*){argument(1):#x})'
            for field, value in (('point.x', x), ('point.y', y), ('state', 1)):
                gdb.execute(f'set {data}->{field} = {value}')
            seen['touches'] += 1
            return_at_once()
    return False


skip_endless_waits()
break_functions(os.environ.get('OT3_BREAK', ''))
if os.environ.get('OT3_ROOM'):
    connect_room_sensor(float(os.environ['OT3_ROOM']))
panel = Panel()
At(address_of('ot3::display::Display::read_touch(_lv_indev_drv_t*, lv_indev_data_t*)'), read_touch)
