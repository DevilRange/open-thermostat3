"""Keeps the whole firmware going over its restarts in the emulator. Runs inside of GDB, started by whole_updates.sh through run_unit.sh (OT3_GDB_SCRIPT).

At every start it skips the waits that the emulator cannot end, and does what the chip does at a restart and the emulator does not: the other core stands, and
no interrupt of a device stays raised. The room has 19 degrees.
What it writes is the evidence of whole_updates.py, independent of what the firmware says about itself: "start N" when the chip begins with a program, "runs VERSION"
with the name in the memory of the program that really runs (not in the file that GDB was given), "crash" when ESP-IDF's handler for crashes is entered.
From start OT3_FINGER_START on, and only while the file OT3_FLAG exists, a finger opens the pages of the menu in turn; "page N" is each page that then opens."""
import os
import sys
import time

import gdb

sys.path.insert(0, os.path.join(os.environ['OT3_ROOT'], 'tests/device'))
from emulator_gdb import (UART0, At, address_of, argument, connect_room_sensor, return_at_once, silence_devices, skip_endless_waits, stall_cores,  # noqa: E402
                          write_registers)

MENU, SCHEDULE, WATER = (436, 76), (350, 366), (350, 232)   # the button on every page, and two tiles of the menu
TILES, MENU_PAGE = (SCHEDULE, WATER), 8                    # PageName::MenuClimate
PRESSED, STEP = 1, 4      # so many times that LVGL asks for the finger it is there, and so many from one tap to the next; 3 a second here, fewer under load
VERSION_AT, VERSION_BYTES = 16, 32    # in esp_app_desc_t
finger_start = int(os.environ.get('OT3_FINGER_START', '0'))
flag = os.environ.get('OT3_FLAG', '')
seen = {'starts': 1, 'touch': None, 'asked': 0, 'page': 0}


def tell(text):
    print(f'{text} @{time.monotonic():.2f}', flush=True)


def on_start():
    seen['starts'] += 1
    seen['page'] = 0
    write_registers([(UART0 + 0x0C, 0), (UART0 + 0x10, 0xFFFFFFFF)])   # the boot loader used it since silence_devices(): NimBLE's start hung in its interrupt
    seen['touch'].enabled = has_finger()
    tell(f'start {seen["starts"]}')


def on_version():
    memory = gdb.selected_inferior().read_memory(address_of('esp_app_desc') + VERSION_AT, VERSION_BYTES).tobytes()
    tell(f'runs {memory.split(bytes(1))[0].decode(errors="replace")}')


def has_finger():
    return 0 < finger_start <= seen['starts']


def on_page():
    seen['page'] = argument(1) & 0xFF
    tell(f'page {seen["page"]}')


def on_touch():
    """A tile is touched only in the menu: at the same place of another page is the ring that sets the temperature."""
    if not os.path.exists(flag):
        return
    tap, moment = divmod(seen['asked'], STEP)
    seen['asked'] += 1
    if moment < PRESSED:
        x, y = TILES[tap // 2 % len(TILES)] if seen['page'] == MENU_PAGE else MENU
        data = f'((lv_indev_data_t*){argument(1):#x})'
        for field, value in (('point.x', x), ('point.y', y), ('state', 1)):
            gdb.execute(f'set {data}->{field} = {value}')
        return_at_once()


skip_endless_waits()
stall_cores()
silence_devices()
connect_room_sensor(19)
seen['touch'] = At(address_of('ot3::display::Display::read_touch(_lv_indev_drv_t*, lv_indev_data_t*)'), on_touch)
seen['touch'].enabled = has_finger()
At(address_of('ot3::screen::Screen::open(ot3::screen::PageName)'), on_page)
At(address_of('ot3::app::log_version_and_memory()'), on_version)
At(address_of('esp_panic_handler'), lambda: tell('crash'))
At(address_of('call_start_cpu0'), on_start)
while True:   # until the emulator ends; the first skip of run_unit.sh stops at every start
    gdb.execute('continue')
