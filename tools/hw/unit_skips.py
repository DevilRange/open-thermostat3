"""Runs in GDB, started by unit_moving.py: a whole image, ours or the original, runs for SECONDS_CHIP seconds of its own time. Left out is what the emulator does not have:
the sign of the LCD unit, the calibration of the clock, the radio (Wi-Fi is answered with ESP_OK without starting, Bluetooth with ESP_FAIL). Prints "BEGUN" when everything is in place, at the end
"reached N s", "PANIC" or "STANDS" (the clock, or in ours the main loop), and "ERROR" for every error of ESP-IDF that ours logs."""
import os
import signal
import sys
import threading

import gdb

sys.path.insert(0, os.environ['DEVICE_TESTS'])
import emulator_gdb
from emulator_gdb import At, address_of, argument, number, return_values

ORIGINAL = os.environ['WHO'] == 'original'
SECONDS = float(os.environ['SECONDS_CHIP'])
# The original has no symbols: places in 3.0.0.
WIFI, BLUETOOTH, TICKS = (0x420ED35C, 0x42056CDC, 0x3FCA3AD4) if ORIGINAL else (address_of('esp_wifi_start'), address_of('esp_bt_controller_init'), number('&xTickCount'))
PANIC = (0x40375988, 0x4037599C, 0x40383A98) if ORIGINAL else tuple(address_of(name) for name in ('panicHandler', 'xt_unhandled_exception', 'esp_restart_noos'))
found = []


def answer(value):
    return_values(value)
    return False


def leave_lcd_loop():
    gdb.execute('set $pc = 0x42099049')


def flash_mode():
    gdb.selected_inferior().write_memory(0x3FCA0CA8, (3).to_bytes(4, 'little'))  # QIO to DIO: the emulator's flash cannot do QIO


def panic():
    found.append(f'PANIC at {number("$pc"):#x}, cause {number("$exccause")}, address {number("$excvaddr"):#x}')
    return True


gdb.execute('set confirm off')
if ORIGINAL:
    At(0x42099046, leave_lcd_loop)
    At(0x4209D945, flash_mode)
else:
    getattr(emulator_gdb, 'skip_endless_waits', emulator_gdb.skip_wait_for_lcd)()
At(WIFI, lambda: answer(0))
At(BLUETOOTH, lambda: answer(-1))
if not ORIGINAL:  # ours asks for the name of every error that it logs
    At(address_of('esp_err_to_name'), lambda: print(f'ERROR {argument(0):#x} at {number(f"*(unsigned *){TICKS}")} ms') or False)
for place in PANIC:
    At(place, panic)
print('BEGUN')
before, standing = -1, 0
for _ in range(60):
    ticks = number(f'*(unsigned *){TICKS}')
    left = SECONDS - ticks / 1000
    standing = standing + 1 if ticks == before else 0
    before = ticks
    if left <= 0 or found:
        break
    if standing == 5:  # each time at least a second, at the start 50
        found.append(f'STANDS at {ticks} ms: the clock of the system does not go on')
        break
    timer = threading.Timer(max(1, left), lambda: os.kill(os.getpid(), signal.SIGINT))
    timer.start()
    try:
        gdb.execute('continue')
    except KeyboardInterrupt:
        pass
    timer.cancel()
if not found and not ORIGINAL:  # the clock goes on in an interrupt: does the main loop work too?
    passes = At(address_of('ot3::app::Application::pass()'), lambda: True)
    timer = threading.Timer(60, lambda: os.kill(os.getpid(), signal.SIGINT))
    timer.start()
    try:
        gdb.execute('continue')
    except KeyboardInterrupt:
        pass
    timer.cancel()
    if not found and number('$pc') != address_of('ot3::app::Application::pass()'):
        found.append('STANDS: the clock goes on, the main loop does not')
print(found[0] if found else f'reached {number(f"*(unsigned *){TICKS}") // 1000} s' + ('' if ORIGINAL else ', the main loop works'))
