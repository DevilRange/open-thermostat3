"""Whether the program notices that something has written past the end of a block of the heap (CONFIG_HEAP_POISONING_LIGHT), and whether the next start says why.

Runs inside of GDB, started by firmware/debug_emulator.sh. While the main loop runs, the byte behind the next block that is freed gets another value.
Expected: the unit restarts, and the text for the log and the page System names the check of the heap.
Before that the 16 bytes that the vendor's boot loader overwrites at every start are filled with rubbish: the record of the clock beside them has to stay good."""
import os
import sys

import gdb

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
from emulator_gdb import At, address_of, argument, number, skip_endless_waits  # noqa: E402

MARK_BEFORE = 0xABBA1234   # stands 8 bytes before a block, its length 4 bytes before it
BOOTLOADER_BYTES = range(0x600FFFF0, 0x60100000, 4)


def reason():
    return gdb.parse_and_eval("(char*)&'ot3::app::restart_reason::(anonymous namespace)::kept_text()::text'").string()


def clock_is_good():
    """The check of ESP-IDF itself (esp_clk.c)."""
    at = address_of('s_rtc_timer_retain_mem')
    *content, checksum = [number(f'*(unsigned*){at + place:#x}') for place in range(0, 24, 4)]
    wanted = 0
    for word in content:
        wanted = ((wanted << 5) - wanted ^ word) & 0xFFFFFFFF
    return wanted == checksum


def run_until(function, condition):
    stop = At(address_of(function), condition)
    gdb.execute('continue', to_string=True)
    stop.delete()


skip_endless_waits()
run_until('ot3::app::Application::pass()', lambda: True)
run_until('multi_heap_free', lambda: argument(1) != 0 and number(f'*(unsigned*){argument(1) - 8:#x}') == MARK_BEFORE)
block = argument(1)
length = number(f'*(unsigned*){block - 4:#x}')
with open(os.environ['OT3_FILE'], 'w', encoding='utf-8') as file:
    print(f'reason before: "{reason()}"; record of the clock good: {clock_is_good()}', file=file, flush=True)
    for word in BOOTLOADER_BYTES:
        gdb.execute(f'set var *(unsigned*){word:#x} = 0xDEADBEEF')
    print(f'after rubbish in the bytes of the boot loader: record of the clock good: {clock_is_good()}', file=file, flush=True)
    gdb.execute(f'set var *(unsigned char*){block + length:#x} = 0')
    print(f'damaged: the byte behind a block of {length} bytes at {block:#x}', file=file, flush=True)
    run_until('ot3::app::Application::pass()', lambda: reason() != '')
    print(f'reason after the restart: "{reason()}"', file=file)
