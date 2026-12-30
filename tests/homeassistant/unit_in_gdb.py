"""What the whole unit does not have in the emulator, played by the debugger while it runs. Inside of GDB, started by real_unit.py. OT3_PLAY says what:
`sensor 22.5`: the built-in sensor measures this until the file OT3_STOP exists. `hour`: for the counts of F05 an hour passes at once, and no other clock moves."""
import os
import sys

import gdb

sys.path.insert(0, os.path.join(os.path.dirname(os.path.realpath(__file__)), '../device'))
from emulator_gdb import At, address_of, connect_room_sensor, number, return_values  # noqa: E402

HOUR_MS = 3_600_000


def answer():
    return_values(0, round((float(value) + 50) / 200 * 2**20), 2**19)
    return os.path.exists(os.environ['OT3_STOP'])


def let_an_hour_pass():
    """The function has just been called with the time since its last call, its second argument; see `argument` in emulator_gdb.py."""
    turn = number('$ps') >> 16 & 3
    gdb.execute(f'set $a{2 + 4 * turn + 1} = {HOUR_MS}')
    return True


what, _, value = os.environ['OT3_PLAY'].partition(' ')
if what == 'sensor':
    connect_room_sensor(float(value), answer)
else:
    At(address_of('ot3::control::BurnerHours::pass(unsigned long)'), let_an_hour_pass)
gdb.execute('continue', to_string=True)
print(f'{what}: done')
