"""For scripts inside of GDB: a restart of the second chip becomes due although it answers (docs/features/F13). To be called at the entry of ChipRestart::pass()."""
import gdb

from emulator_gdb import argument

CHIP_SILENT_MS, LONG_GAP_MS, WORDS = 90_000, 3_600_000, 20   # core/src/chip_restart.cpp


def rule():
    return f'((ot3::link::ChipRestart*){argument(0):#x})'


def given():
    """Pulses since the start."""
    return int(gdb.parse_and_eval(f'{rule()}->since_start_'))


def make_due():
    words = f'((ot3::link::ChipRestart::PassInput*){argument(1):#x})->words_sent'
    for field, value in (('has_reported_', 'false'), ('chip_silent_ms_', CHIP_SILENT_MS), ('since_restart_ms_', LONG_GAP_MS), ('words_at_report_', f'{words} - {WORDS}')):
        gdb.execute(f'set var {rule()}->{field} = {value}')
