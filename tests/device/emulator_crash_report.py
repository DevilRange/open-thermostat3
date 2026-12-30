"""The unit crashes in its main loop, caused from outside, and FILE gets the crash report from its flash. That works with every image, also with the released one.

Runs inside of GDB, started by firmware/debug_emulator.sh, whose end in ms says when it crashes."""
import os
import sys

import gdb

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
from emulator_gdb import At, address_of, break_functions, number, run_until_stopped, skip_endless_waits, stall_cores  # noqa: E402

REPORT_AT, REPORT_BYTES = 0x7F0000, 0x10000   # the partition coredump


def crash_in_time():
    if number('(unsigned)xTickCount') >= int(os.environ['OT3_END_MS']):
        gdb.execute(f"set $pc = {address_of('abort'):#x}")


skip_endless_waits()
stall_cores()
break_functions('esp_bt_controller_init=0x106,esp_wifi_init=0x106')   # "not supported": the emulator has no radio, ESP-IDF would crash or hang there by itself
At(address_of('ot3::app::Application::pass()'), crash_in_time)
At(address_of('esp_restart_noos'), lambda: True)   # behind the report
print(run_until_stopped() or 'crashed and written')
with open(os.environ['OT3_FLASH'], 'rb') as flash, open(os.environ['OT3_FILE'], 'wb') as report:
    flash.seek(REPORT_AT)
    content = flash.read(REPORT_BYTES)
    report.write(content if content[:4] != b'\xff' * 4 else b'')   # an empty file is a failure for debug_emulator.sh
gdb.execute('kill')
