"""Restarts the second chip 200 times while the unit works (docs/features/F13): the memory of the heap after the 10th and after the last pulse, and the stacks at the end.

Runs inside of GDB, started by firmware/debug_emulator.sh with the longest time in ms; with the house-emulator image and OT3_BOILER=recorded, so that the
unit works as usual between the pulses. Before each pass the rule is told that the chip has been silent for long enough; everything after that is the program's own work.
Writes "pulse N free F lowest L largest B" for both moments, then the lines of emulator_tasks.py. Nothing else may take memory, so no browser and no broker."""
import os
import sys

import gdb

HERE = os.path.dirname(os.path.realpath(__file__))
sys.path.insert(0, HERE)
from emulator_gdb import At, address_of, connect_room_sensor, number, return_values, skip_endless_waits  # noqa: E402
from emulator_pulse import given, make_due  # noqa: E402

PULSES = int(os.environ.get('OT3_PULSES', '200'))
FIRST = 10
END_MS = int(os.environ['OT3_END_MS'])
measured = []


def memory():
    """Of all internal heaps: free, and free at the lowest; the blocks are walked by ESP-IDF's own counters."""
    free = lowest = 0
    heap = gdb.parse_and_eval('registered_heaps')['slh_first']
    while int(heap):
        caps = heap['caps']
        if int(heap['heap']) and any(int(caps[place]) & 1 << 11 for place in range(3)):
            free += int(heap['heap']['free_bytes'])
            lowest += int(heap['heap']['minimum_free_bytes'])
        heap = heap['next']['sle_next']
    return free, lowest


def before_pass():
    pulses = given()
    if pulses in (FIRST, PULSES) and (not measured or measured[-1][0] != pulses):
        measured.append((pulses, *memory()))
    if number('(unsigned)xTickCount') >= END_MS or pulses >= PULSES:
        return True
    make_due()
    return False


skip_endless_waits()
connect_room_sensor(20, lambda: return_values(0, round(70 / 200 * 2**20), 2**19))
At(address_of('ot3::link::ChipRestart::pass(ot3::link::ChipRestart::PassInput const&)'), before_pass)
with open(os.environ['OT3_FILE'], 'w', encoding='utf-8') as lines:
    gdb.execute('continue', to_string=True)
    for pulses, free, lowest in measured:
        print(f'pulse {pulses} free {free} lowest {lowest}', file=lines)
    print(f'{given()} pulses, end at tick {number("(unsigned)xTickCount")}', file=lines)
    lines.write(gdb.execute(f'source {HERE}/emulator_tasks.py', to_string=True))
gdb.execute('kill')
