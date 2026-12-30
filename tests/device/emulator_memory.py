"""How much internal memory a whole image has left after a while: free, lowest since the start and the largest block, as ESP-IDF's heap_caps_get_info() tells them.

Runs inside of GDB, started by firmware/debug_emulator.sh with the end in ms (50000 for the comparison with the original in docs/resource-budget.md) and
OT3_VARIANT=house, the image for the thermostat. What the emulator lacks is left out as it was for the original: Wi-Fi is answered with "good" without
starting, Bluetooth with "failed". Writes one line: "internal free F lowest L largest B at tick T, unrounded U". ESP-IDF rounds the largest block down to one of its size classes, here 8,192
bytes apart; U shows how near the next lower one is."""
import os
import sys

import gdb

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
from emulator_gdb import At, address_of, number, return_values, run_until_stopped, skip_endless_waits  # noqa: E402

INTERNAL = 1 << 11   # MALLOC_CAP_INTERNAL
HEAD = 4   # bytes before a block of the heap


def largest_block(heap):
    """The largest piece that malloc() can still give, rounded down by the allocator to one of its size classes, and the piece itself."""
    control = heap['heap_data'].cast(gdb.lookup_type('control_t').pointer())
    at, largest = int(control) + int(control['size']) - HEAD, 0
    while length := (word := number(f'*(unsigned*){at + HEAD:#x}')) & ~3:   # the lowest bit: this block is free
        if word & 1:
            largest = max(largest, length)
        at += length + HEAD
    rounded = largest
    if largest >= int(control['small_block_size']):
        rounded &= ~((1 << largest.bit_length() - 1) // int(control['sl_index_count']) - 1)
    return rounded, largest


def internal_heaps():
    heap = gdb.parse_and_eval('registered_heaps')['slh_first']
    while int(heap):
        caps = heap['caps']
        if int(heap['heap']) and any(int(caps[place]) & INTERNAL for place in range(3)):
            yield heap['heap'].dereference()
        heap = heap['next']['sle_next']


def leave_out(function, answer):
    def leave():
        return_values(answer)
        return False
    At(address_of(function), leave)


end_ms = int(os.environ['OT3_END_MS'])
skip_endless_waits()
leave_out('esp_wifi_start', 0)
leave_out('esp_bt_controller_init', -1)
At(address_of('ot3::app::Application::pass()'), lambda: number('(unsigned)xTickCount') >= end_ms)
At(address_of('esp_restart_noos'), lambda: True)
hanging = run_until_stopped()
ticks = number('(unsigned)xTickCount')
if hanging or ticks < end_ms:
    print(f'the unit did not reach {end_ms} ms, it stopped at {ticks}: {hanging or "a crash or a restart"}')
else:
    heaps = list(internal_heaps())
    with open(os.environ['OT3_FILE'], 'w', encoding='utf-8') as file:
        largest, unrounded = max(map(largest_block, heaps))
        print(f"internal free {sum(int(heap['free_bytes']) for heap in heaps)} lowest {sum(int(heap['minimum_free_bytes']) for heap in heaps)} "
              f'largest {largest} at tick {ticks}, unrounded {unrounded}', file=file)
gdb.execute('kill')
