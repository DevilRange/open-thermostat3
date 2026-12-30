"""Whether the stacks of the three tasks that are needed only at the start go back to the heap, in the real image, start after start.

Runs inside of GDB, started by firmware/debug_emulator.sh. OT3_STARTS = how often the unit starts (default 20); it is reset in between.
Writes one line for each start: free internal memory and its largest piece before the first of these tasks and after the last one, and for each stack whether
its place is free again and how large the free piece is that it now belongs to."""
import os
import sys

import gdb

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
from emulator_gdb import At, address_of, argument, number, skip_endless_waits  # noqa: E402

SHORT = ('gpio-isr-init', 'OT Init', 'Display Setup')
INTERNAL = range(0x3FC80000, 0x3FD00000)
HEAD = 4   # bytes before a block of the heap
SETTLED_MS = 2000   # the idle task frees the stack; the network has started by then
state = {}


def blocks():
    """Every block of the internal heap: where, how long, whether it is free."""
    heap = gdb.parse_and_eval('registered_heaps')['slh_first']
    while int(heap):
        if int(heap['start']) in INTERNAL and int(heap['heap']):
            control = heap['heap'].dereference()['heap_data'].cast(gdb.lookup_type('control_t').pointer())
            at = int(control) + int(control['size']) - HEAD
            while length := (word := number(f'*(unsigned*){at + HEAD:#x}')) & ~3:   # the two lowest bits: this one is free, the one before is free
                yield at + 2 * HEAD, length, bool(word & 1)
                at += length + HEAD
        heap = heap['next']['sle_next']


def free_and_largest():
    free = [length for _, length, is_free in blocks() if is_free]
    return sum(free), max(free)


def running():
    return gdb.parse_and_eval(f'pxCurrentTCBs[{gdb.selected_thread().num - 1}]').cast(gdb.lookup_type('TCB_t').pointer())


def on_creation():
    if 'before' not in state and gdb.parse_and_eval(f'(char*){argument(1):#x}').string() == SHORT[0]:
        state['before'] = free_and_largest()


def on_end():
    task = running()
    name = task['pcTaskName'].string()
    if argument(0) == 0 and name in SHORT:
        state['stacks'][name] = int(task['pxStack'])
        state['ended_ms'] = number('(unsigned)xTickCount')


def on_pass():
    return len(state['stacks']) == len(SHORT) and number('(unsigned)xTickCount') > state['ended_ms'] + SETTLED_MS


def verdict(stack, found):
    at, length, is_free = next(block for block in found if block[0] <= stack < block[0] + block[1])
    return f'free, in a piece of {length}' if is_free else f'USED by a block of {length} at {at:#x}'


skip_endless_waits()
At(address_of('xTaskCreatePinnedToCore'), on_creation)
At(address_of('vTaskDelete'), on_end)
At(address_of('ot3::app::Application::pass()'), on_pass)
with open(os.environ['OT3_FILE'], 'w', encoding='utf-8') as file:
    for start in range(1, int(os.environ.get('OT3_STARTS', '20')) + 1):
        state.clear()
        state['stacks'] = {}
        gdb.execute('continue', to_string=True)
        found = list(blocks())
        places = '; '.join(f'{name} {verdict(stack, found)}' for name, stack in state['stacks'].items())
        print('start {}: before {} largest {}, after {} largest {}; {}'.format(start, *state['before'], *free_and_largest(), places), file=file, flush=True)
        gdb.execute('monitor system_reset')
