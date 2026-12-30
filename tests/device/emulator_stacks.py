"""How deep the stacks of all tasks have gone after a while of normal work, with a room whose temperature changes.

Runs inside of GDB, started by firmware/debug_emulator.sh; the unit works until the end in ms that is given there. OT3_ROOM = temperatures and from which
second of the unit on, such as "21.3,20.8@30,17@600" (default 20 all the time). Settings: OT3_SETTINGS and OT3_OWN_SETTINGS, see firmware/emulate.sh.
Writes a line for each change of the room and at the end those of emulator_tasks.py. The seconds are those of FreeRTOS, which fall behind while the debugger
holds the unit; the unit's own time is in FILE.console."""
import os
import sys

import gdb

HERE = os.path.dirname(os.path.realpath(__file__))
sys.path.insert(0, HERE)
from emulator_gdb import At, address_of, connect_room_sensor, number, return_values, skip_endless_waits  # noqa: E402

entries = [entry.partition('@') for entry in os.environ.get('OT3_ROOM', '20').split(',')]
steps = sorted((float(second or 0), float(value)) for value, _, second in entries)
end_ms = int(os.environ['OT3_END_MS'])
now = {'room': None}


def ticks():
    return number('(unsigned)xTickCount')


def answer(file):
    room = [value for second, value in steps if ticks() >= second * 1000][-1]
    if room != now['room']:
        now['room'] = room
        print(f'room {room} from tick {ticks()} on', file=file, flush=True)
    return_values(0, round((room + 50) / 200 * 2**20), 2**19)


skip_endless_waits()
with open(os.environ['OT3_FILE'], 'w', encoding='utf-8') as lines:
    connect_room_sensor(steps[0][1], lambda: answer(lines))
    At(address_of('ot3::app::Application::pass()'), lambda: ticks() >= end_ms)
    gdb.execute('continue', to_string=True)
    print(f'end at tick {ticks()}', file=lines)
    lines.write(gdb.execute(f'source {HERE}/emulator_tasks.py', to_string=True))
