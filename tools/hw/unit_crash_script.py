"""Runs in GDB, started by unit_crash.py: the original crashes on purpose in its control pass, in every start. Writes OUT.events, a line of JSON for each start, word to the
co-processor, write to the flash, crash and hang (no event for HANG_S seconds of this computer; then it is switched off and on), with the ticks of that start and the time of this computer in seconds.
CRASH_AT: "task" = the first run of the function that holds the control pass; "pass" = the first control pass with a room temperature. AFTER_MS: only later in a start. STARTS."""
import json
import os
import signal
import sys
import threading
import time

import gdb

sys.path.insert(0, os.environ['DEVICE_TESTS'])
from emulator_gdb import At, argument, number, return_values

# Places in 3.0.0, which has no symbols.
TICKS, FLASH_MODE, LCD_LOOP, AFTER_LCD_LOOP, SPI_MODE = 0x3FCA3AD4, 0x3FCA0CA8, 0x42099046, 0x42099049, 0x4209D945
WIFI_START, BLUETOOTH_INIT, ABORT, STALL, RESTART, LOOP = 0x420ED35C, 0x42056CDC, 0x4038A5E8, 0x403802E0, 0x40383A98, 0x40376C11
FIRST_CODE = 0x40375744  # of the program, after the boot loader
CLOCK, LOAD_HIGH, LOAD_LOW, VALUE_HIGH, VALUE_LOW, LOAD_NOW = 0x60023004, 0x6002300C, 0x60023010, 0x60023040, 0x60023044, 0x6002305C  # system timer, unit 0, 16 MHz
PANIC, EXCEPTION = 0x40375988, 0x4037599C
UART_WRITE, FLASH_WRITE, FLASH_ERASE = 0x420A208C, 0x4038B2D0, 0x4038ADA8
SENSOR_START, SENSOR_MEASURE, SENSOR_BUSY, SENSOR_READ = 0x42043BFC, 0x42043BCC, 0x42043B8C, 0x42043CA8
CRASH = {'task': 0x420215D0, 'pass': 0x42120CD0}[os.environ['CRASH_AT']]
AFTER_MS, STARTS, ROOM_C = int(os.environ['AFTER_MS']), int(os.environ['STARTS']), 17.0
events = open(os.environ['OUT'] + '.events', 'w', encoding='utf-8')
COUNTED = int(os.environ.get('COUNTED', '2'))  # in so many starts the writes of the crash report are counted; in the later ones they take their own time
HANG_S = 90
state = {'start': 0, 'crashed': False, 'noted': False, 'before': 0, 'done': False, 'seen': time.monotonic()}
watched = []


def memory():
    return gdb.selected_inferior()


def ticks():
    return number(f'*(unsigned *){TICKS}')


def set_register(address, value):
    gdb.execute('maintenance packet Qqemu.PhyMemMode:1', to_string=True)  # otherwise a write does not reach a register
    gdb.execute(f'set {{unsigned int}}{address:#x} = {value}')
    gdb.execute('maintenance packet Qqemu.PhyMemMode:0', to_string=True)


def clock():
    """The emulator's time in system timer ticks since the last start of a program. The debugger's stops do not count."""
    set_register(CLOCK, number(f'*(unsigned *){CLOCK:#x}') | 1 << 30)
    return (number(f'*(unsigned *){VALUE_HIGH:#x}') & 0xFFFFF) << 32 | number(f'*(unsigned *){VALUE_LOW:#x}') & 0xFFFFFFFF


def on_start():
    """The first code of the program. A restart resets this counter in the chip and with it the program's own time; the emulator lets it go on."""
    state['before'] += clock()
    for address, value in ((LOAD_HIGH, 0), (LOAD_LOW, 0), (LOAD_NOW, 1)):
        set_register(address, value)
    state['start'] += 1
    state['crashed'] = state['noted'] = False
    watched[0].enabled = True
    note('start')


def note(event, **values):
    values['chip_s'] = round((state['before'] + clock()) / 16e6, 4)
    events.write(json.dumps({'start': state['start'], 'event': event, 'tick': ticks(), 's': round(time.monotonic(), 3), **values}) + '\n')
    events.flush()
    state['seen'] = time.monotonic()


def leave_lcd_loop():
    gdb.execute(f'set $pc = {AFTER_LCD_LOOP}')


def on_restart():
    """The emulator resets the registers at a restart but leaves an interrupt of UART 1 raised, and the next start would serve it for ever. So it is taken back before."""
    note('restart')
    set_register(0x6001000C, 0)
    set_register(0x60010010, 0xFFFFFFFF)


def set_flash_mode():
    memory().write_memory(FLASH_MODE, (3).to_bytes(4, 'little'))  # QIO to DIO: the emulator's flash cannot do QIO


def on_uart():
    if argument(0) == 1:
        frame = memory().read_memory(argument(1), argument(2)).tobytes()
        note('uart', data=frame.hex())
        state['done'] = state['start'] > STARTS and len(frame) > 11 and frame[2] == 4
    return state['done']


def on_crash():
    if not state['crashed'] and ticks() >= AFTER_MS:
        state['crashed'] = True
        note('crash')
        if state['start'] > STARTS:
            state['done'] = True
            return True
        gdb.execute(f'set $pc = {ABORT}')
    return False


def on_panic(kind):
    """Every crash, also one that was not planned."""
    if not state['noted']:
        state['noted'] = True
        frame = argument(0)
        saved = memory().read_memory(frame, 104).tobytes()  # XtExcFrame: exit, pc, ps, a0 to a15, sar, exccause, excvaddr
        pc, a0, cause, address = (int.from_bytes(saved[4 * place:4 * place + 4], 'little') for place in (1, 3, 20, 21))
        note('panic', kind=kind, core=gdb.selected_thread().num - 1, pc=hex(pc), called_from=hex(a0), cause=cause, address=hex(address))
    watched[0].enabled = state['start'] <= COUNTED  # each of the many small writes of the crash report would wait for the debugger


def on_stall():
    """The emulator ignores esp_cpu_stall(): the other core goes on and can take the flash away from the crash report. Here it waits in a loop without interrupts."""
    here, other = gdb.selected_thread(), argument(0) + 1
    note('stall', core=other - 1)
    for thread in memory().threads():
        if thread.num == other and thread.num != here.num:
            thread.switch()
            gdb.execute('set $ps = $ps | 15')
            gdb.execute(f'set $pc = {LOOP}')
    here.switch()


def on_sensor_read():
    note('room value')
    sensor = argument(0)
    memory().write_memory(sensor + 0x0C, (2**19).to_bytes(4, 'little') + round((ROOM_C + 50) / 200 * 2**20).to_bytes(4, 'little'))
    memory().write_memory(sensor + 0x14, b'\0')  # neither value was asked for since this reading
    return_values(1)


gdb.execute('set confirm off')
At(LCD_LOOP, leave_lcd_loop)
At(FIRST_CODE, on_start)
At(SPI_MODE, set_flash_mode)
At(WIFI_START, lambda: return_values(0))
At(BLUETOOTH_INIT, lambda: return_values(-1))
At(SENSOR_START, lambda: return_values(1))
At(SENSOR_MEASURE, lambda: return_values(1))
At(SENSOR_BUSY, lambda: return_values(0))
At(SENSOR_READ, on_sensor_read)
At(UART_WRITE, on_uart)
watched.append(At(FLASH_WRITE, lambda: note('write', at=argument(2), size=argument(3))))
At(PANIC, lambda: on_panic('panic'))
At(EXCEPTION, lambda: on_panic('exception'))
At(FLASH_ERASE, lambda: note('erase', at=argument(1), size=argument(2)))
At(STALL, on_stall)
At(RESTART, on_restart)
At(CRASH, on_crash)
def wake_up():
    while not state['done']:
        time.sleep(5)
        if time.monotonic() - state['seen'] > HANG_S:
            state['seen'] = time.monotonic()
            os.kill(os.getpid(), signal.SIGINT)


def words_at(address, count):
    return ' '.join(f'{number(f"*(unsigned *){address + 4 * index:#x}") & 0xFFFFFFFF:x}' for index in range(count))


def note_hang():
    places = []
    for thread in memory().threads():
        thread.switch()
        places.append(' '.join(f'{name}={number("$" + name) & 0xFFFFFFFF:#x}' for name in ('pc', 'ps', 'a0', 'a1')))
    note('hang', cores=places, uart1=words_at(0x60010000, 32))  # its registers


threading.Thread(target=wake_up, daemon=True).start()
while not state['done']:
    try:
        gdb.execute('continue')
    except KeyboardInterrupt:
        pass
    if not state['done']:
        note_hang()
        gdb.execute('monitor system_reset')
print('ended in start', state['start'])
