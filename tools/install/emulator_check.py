"""For developers: starts exactly the flash content that `install` and `restore` write, in the emulator, with the boot loader of the unit's own backup.

What it sees is the choice of the boot loader: which of both programs it has laid into the address range where programs read their constants.
That works for a program too that then stops for want of real hardware. The sensors, the radio and the second chip are not there."""
import json
import pathlib
import re
import struct
import subprocess
import tempfile
import time

import flash_layout as fl
import last_trial
import saved_flash
import writing
from memory_unit import MemoryUnit
from words import Stop

QEMU = pathlib.Path(__file__).resolve().parents[1] / 'esp/qemu-esp32s3.sh'
LOOK_BYTES = 256    # the description of a program: name, version, checksum of the build
START_S = 120       # a busy computer needs many times the 2 s of a start


class Emulator:
    """The chip with a flash in a file. It is switched off by killing it, which is a cut of the power."""

    def __init__(self, folder, mac, cable='null', extra=()):
        self.flash_file = folder / 'flash.bin'
        self._fuses = folder / 'fuses.bin'
        fuses = bytearray(1024)
        fuses[38] = 0x0C    # chip revision 0.3, as ESP-IDF's own start of the emulator has it
        fuses[24:30] = mac[::-1]
        self._fuses.write_bytes(fuses)
        self._cable = cable    # the chip's first serial port, as QEMU's option -serial takes it
        self._extra = extra
        self._process = None

    def __enter__(self):
        self._process = subprocess.Popen(
            [QEMU, '-m', '8M', '-drive', f'file={self.flash_file},if=mtd,format=raw', '-drive', f'file={self._fuses},if=none,format=raw,id=efuse',
             '-global', 'driver=nvram.esp32s3.efuse,property=drive,value=efuse', '-global', 'driver=timer.esp32s3.timg,property=wdt_disable,value=true',
             '-nic', 'none', '-display', 'none', '-serial', self._cable, '-monitor', 'stdio', *self._extra],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        return self

    def __exit__(self, *_):
        self.cut_power()

    def cut_power(self):
        self._process.kill()
        self._process.wait()

    def _memory(self, address):
        """LOOK_BYTES as the program sees them."""
        print(f'x /{LOOK_BYTES // 4}xw {address:#x}', file=self._process.stdin, flush=True)
        words = []
        while len(words) < LOOK_BYTES // 4:
            line = self._process.stdout.readline()
            if not line:
                raise Stop('The emulator has ended by itself.')
            found = re.match(r'[0-9a-f]+:((?: 0x[0-9a-f]{8})+)', line)
            words += [int(word, 16) for word in found.group(1).split()] if found else []
        return struct.pack(f'<{len(words)}I', *words)

    def first_program(self, programs, seconds=START_S):
        """The name of the first one that the boot loader lays into the address range, or None. programs: name -> image."""
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            for name, image in programs.items():
                if self._memory(struct.unpack_from('<I', image, 24)[0]) == image[32:32 + LOOK_BYTES]:
                    return name
            time.sleep(0.02)
        return None


def started(flash, mac, programs, seconds_after=0.0):
    """Switches on with this flash. Returns the program that starts, and the flash after the power was cut."""
    with tempfile.TemporaryDirectory() as folder:
        folder = pathlib.Path(folder)
        (folder / 'flash.bin').write_bytes(flash)
        with Emulator(folder, mac) as emulator:
            name = emulator.first_program(programs)
            time.sleep(seconds_after)
        return name, (folder / 'flash.bin').read_bytes()


def play(folder, file, say):
    """Returns 0 if every start was as expected."""
    if not QEMU.exists():
        raise Stop('This command needs the emulator of the project; it is not part of the tool for users.')
    try:
        record = json.loads((pathlib.Path(folder) / saved_flash.RECORD).read_text())
        mac = bytes.fromhex(record['address'].replace(':', ''))
        backup = (pathlib.Path(folder) / saved_flash.COPIES[0]).read_bytes()
    except (OSError, ValueError, KeyError) as error:
        raise Stop(f'"{folder}" holds no backup of this tool.') from error
    unit = MemoryUnit(backup, mac)
    last_trial.tell(unit, pathlib.Path(folder), say)
    plan = writing.plan_install(unit, folder, file)
    slot, entry = plan.steps
    unit.write(slot.at, slot.content)
    only_program = bytes(unit.flash)
    unit.write(entry.at, entry.content)
    installed = bytes(unit.flash)
    programs = {'the original': saved_flash.original_app(folder), 'ours': slot.content}
    results = [
        _expect(say, 'program written, entry not yet', only_program, mac, programs, 'the original'),
        _expect(say, 'cut while the entry was written', _torn(only_program, entry), mac, programs, 'the original'),
        _trial(say, installed, mac, programs, entry.at),
    ]
    writing.carry_out(unit, writing.plan_restore(unit, folder), lambda _: None)
    results.append(_expect(say, 'after restore', bytes(unit.flash), mac, programs, 'the original'))
    return 0 if all(results) else 1


def _torn(flash, entry):
    """The sector is erased and half of the entry is there."""
    return flash[:entry.at] + entry.content[:16].ljust(len(entry.content), b'\xff') + flash[entry.at + len(entry.content):]


def _expect(say, case, flash, mac, programs, expected):
    name, _ = started(flash, mac, programs)
    say(f'{"ok" if name == expected else "FAILED"}  {case}: {name or "nothing"} starts')
    return name == expected


def _trial(say, flash, mac, programs, entry_at):
    """Ours starts; then the power is cut before it is confirmed. The boot loader shows what it can do."""
    name, after = started(flash, mac, programs)
    state = struct.unpack_from('<I', after, entry_at + 24)[0]
    knows = {fl.ON_TRIAL: 'yes', fl.ABORTED: 'yes', fl.NEW: 'no, our own counter has to do it'}.get(state, f'unclear, state {state}')
    say(f'{"ok" if name == "ours" else "FAILED"}  installed: {name or "nothing"} starts. The boot loader can start a version on trial: {knows}')
    if name != 'ours' or not knows.startswith('yes'):
        return name == 'ours'
    return _expect(say, 'power cut before the confirmation', after, mac, programs, 'the original')
