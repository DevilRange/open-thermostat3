"""Records hardware calls of the real image while it runs in the emulator, in the format of tools/hw/compare_traces.py.

Runs inside of GDB, started by firmware/debug_emulator.sh. The PC simulation (tests/device/sim) replaces ESP-IDF and LovyanGFX; here both are the real ones,
so this shows what they really call. The emulator has no LCD unit and nothing answers on I2C: only the start without touch can be compared.
Settings by environment: OT3_FILE = file to write, OT3_END_MS = end in milliseconds since the scheduler started,
OT3_CALLS = names of the only calls to record, for times that the debugger disturbs less."""
import json
import os
import sys

import gdb

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
from emulator_gdb import At, address_of, argument, number, skip_endless_waits  # noqa: E402

LEVELS = {0: 'disable', 1: 'input', 2: 'output', 6: 'output_od'}
IN_ROM = {'esp_rom_gpio_connect_out_signal': 0x40001AA0}  # esp32s3.rom.ld
trace = open(os.environ['OT3_FILE'], 'w', encoding='utf-8')
end_ms = int(os.environ.get('OT3_END_MS', '1000'))
words = gdb.lookup_type('unsigned int').pointer()


def record_at(address, type_name):
    return gdb.Value(address).cast(gdb.lookup_type(type_name).pointer()).dereference()


def fields(value, **names):
    return {ours: int(value[theirs]) for ours, theirs in names.items()}


def running_task():
    core = gdb.selected_thread().num - 1
    return gdb.parse_and_eval(f'(char*)((TCB_t*)pxCurrentTCBs[{core}])->pcTaskName').string()


def write(call, **values):
    if call != 'panel_command':
        PanelCommand.finish()
    trace.write(json.dumps({'t': number('(unsigned)xTickCount'), 'task': running_task(), 'call': call, **values}) + '\n')
    trace.flush()


class PanelCommand:
    """The command that is being sent to the panel: its bytes come one by one."""
    code = None
    data = ''
    task = None

    @classmethod
    def finish(cls):
        if cls.code is not None and cls.task == running_task():
            code, cls.code = cls.code, None
            write('panel_command', cmd=code, data=cls.data)
            cls.data = ''


class Recorder(At):
    def __init__(self, function, record):
        super().__init__(IN_ROM.get(function) or address_of(function), record)
        self.function = function

    def stop(self):
        try:
            self.action()
        except (gdb.error, RuntimeError) as error:
            trace.write(json.dumps({'t': 0, 'task': 'recorder', 'call': 'error', 'where': self.function, 'text': str(error)}) + '\n')
        return number('(unsigned)xTickCount') >= end_ms


def memory(address, length):
    return gdb.selected_inferior().read_memory(address, length).tobytes().hex()


def panel_command():
    PanelCommand.finish()
    PanelCommand.task = running_task()
    PanelCommand.code = f'{argument(1) & 0xFF:02x}'  # argument 0 is the object


def panel_data():
    PanelCommand.data += f'{argument(1) & 0xFF:02x}'


def delay():
    write('vTaskDelay', ms=argument(0))


def light_channel():
    write('ledc_channel_config', **fields(record_at(argument(0), 'ledc_channel_config_t'), gpio='gpio_num', speed_mode='speed_mode', channel='channel',
                                          intr='intr_type', timer='timer_sel', duty='duty', hpoint='hpoint', sleep_mode='sleep_mode'))


def light_timer():
    write('ledc_timer_config', **fields(record_at(argument(0), 'ledc_timer_config_t'), speed_mode='speed_mode', duty_resolution='duty_resolution',
                                        timer='timer_num', freq_hz='freq_hz', clk_cfg='clk_cfg'))


def picture_bus():
    config = record_at(argument(0), 'esp_lcd_i80_bus_config_t')
    write('esp_lcd_new_i80_bus', dc=int(config['dc_gpio_num']), wr=int(config['wr_gpio_num']), clk_src=int(config['clk_src']),
          data=[int(config['data_gpio_nums'][line]) for line in range(16)], bus_width=int(config['bus_width']),
          max_transfer_bytes=int(config['max_transfer_bytes']), align=[int(config['psram_trans_align']), int(config['sram_trans_align'])])


RECORDS = {
    'vTaskDelay': delay,
    'gpio_set_level': lambda: write('gpio_set_level', gpio=argument(0), level=argument(1)),
    'gpio_set_direction': lambda: write('gpio_set_direction', gpio=argument(0), mode=LEVELS.get(argument(1), '?')),
    'esp_rom_gpio_connect_out_signal': lambda: write('esp_rom_gpio_connect_out_signal', gpio=argument(0), signal=argument(1), out_inv=argument(2) & 1,
                                                     oen_inv=argument(3) & 1),
    'ledc_channel_config': light_channel,
    'ledc_timer_config': light_timer,
    'ledc_set_duty': lambda: write('ledc_set_duty', speed_mode=argument(0), channel=argument(1), duty=argument(2)),
    'ledc_update_duty': lambda: write('ledc_update_duty', speed_mode=argument(0), channel=argument(1)),
    'esp_lcd_new_i80_bus': picture_bus,
    'uart_write_bytes': lambda: write('uart_write_bytes', uart=argument(0), data=memory(argument(1), argument(2))),
    'esp_restart': lambda: write('esp_restart'),
    'lgfx::v1::Panel_RGB::writeCommand(unsigned long, unsigned int)': panel_command,
    'lgfx::v1::Panel_RGB::writeData(unsigned long, unsigned int)': panel_data,
}

skip_endless_waits()
wanted = os.environ.get('OT3_CALLS', '').split()
for function, record in RECORDS.items():
    if wanted and function not in wanted:
        continue
    try:
        Recorder(function, record)
    except gdb.error as error:
        print(f'not recorded: {function}: {error}')
