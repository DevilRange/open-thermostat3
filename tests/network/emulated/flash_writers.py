"""For GDB: notes which tasks write or erase the flash, and how much stack these tasks have left. For tasks whose stack lies in PSRAM (weather_check.py) or
is small (dhcp_check.py). Usage:
  OT3_GDB_SCRIPT=tests/network/emulated/flash_writers.py tests/network/emulated/run_unit.sh COMMAND
Every way to the flash goes through these functions of ESP-IDF. The result is in firmware/build/flash-writers.json: the number of calls of each task, the
calls in their order, and the lowest free stack of each of these tasks, looked at again whenever one of them writes."""
import collections
import json
import os
import sys

import gdb

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '../../device'))
from emulator_gdb import At, address_of  # noqa: E402

RESULT = os.path.join(HERE, '../../../firmware/build/flash-writers.json')
FUNCTIONS = ('esp_flash_write', 'esp_flash_write_encrypted', 'esp_flash_erase_region', 'esp_flash_erase_chip')
CALLS, ORDER, STACKS = collections.Counter(), [], {}


def stack_left(first):
    """FreeRTOS fills a new stack with this byte; what still has it was never used."""
    content = bytes(gdb.selected_inferior().read_memory(first, 8192))
    return len(content) - len(content.lstrip(b'\xa5'))


def store():
    with open(RESULT + '.new', 'w', encoding='utf-8') as file:
        json.dump({'calls': CALLS, 'order': ORDER, 'stack left': {task: stack_left(first) for task, first in STACKS.items()}}, file)
    os.replace(RESULT + '.new', RESULT)


def note(function):
    core = gdb.selected_thread().num - 1
    control = gdb.parse_and_eval(f'(TCB_t*)pxCurrentTCBs[{core}]')
    task = control['pcTaskName'].string()
    CALLS[task] += 1
    ORDER.append([task, function])
    STACKS[task] = int(control['pxStack'])
    store()


store()
for name in FUNCTIONS:
    At(address_of(name), lambda name=name: note(name))
