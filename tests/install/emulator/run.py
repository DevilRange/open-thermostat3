"""The tool with the real esptool against the emulated chip in download mode. Usage: run.py BUILD [cuts N | cable N | trial UPDATE]
BUILD: a folder of firmware/build with open_thermostat3.bin (not the emulator's variant) and the boot loader.

Without `cuts`: backup, dry run, install, restore, each compared byte by byte with the flash, and then started by the real boot loader; for both slots.
cuts N: N times the emulator is killed at any moment while the tool writes; then the unit is started, and the same command has to finish the work.
cable N: N times the connection breaks off while `install` writes, but the chip keeps its power; the port comes back and the same command goes on.
trial UPDATE: ours crashes in its trial, once after 20 s and once at its very beginning. The original comes back, and the tool says why before it writes again.
UPDATE: the build of tests/update/emulator. Ours is that test program here, with our real update and storage: the emulator's memory model cannot write
the flash under a build for the thermostat, so such a build crashes there before it notes anything.
Only socket://127.0.0.1 is ever opened. Start it through tools/run/heavy.sh; with the lane for one core it takes 20 to 40 minutes."""
import contextlib
import io
import os
import pathlib
import random
import re
import socket
import subprocess
import sys
import tempfile
import threading
import time
from unittest import mock

HERE = pathlib.Path(__file__).resolve()
sys.path[:0] = [str(HERE.parents[1]), str(HERE.parents[3] / 'tools/install')]

import serial    # noqa: E402

_open = serial.serial_for_url


class Cable:
    """The one between the tool and the emulator."""
    port, is_out = None, False

    @classmethod
    def pull(cls):
        cls.is_out = True
        cls.port._socket.shutdown(socket.SHUT_RDWR)


def only_the_emulator(url, *arguments, **options):
    if not str(url).startswith('socket://127.0.0.1:'):
        raise AssertionError(f'a test wanted to open {url}')
    port = Cable.port = _open(url, *arguments, **options)
    open_it = port.open

    def open_if_there():
        if Cable.is_out:
            raise serial.SerialException('no such port')
        open_it()
    port.open = open_if_there
    return port


serial.serial_for_url = only_the_emulator

import emulator_check    # noqa: E402
import first_install    # noqa: E402
import made_flash as made    # noqa: E402
import saved_flash    # noqa: E402
import writing    # noqa: E402
from made_flash import BLANK, MAC, entry, ff, fl, number_mark    # noqa: E402
from memory_unit import MemoryUnit    # noqa: E402

DOWNLOAD_MODE = ('-global', 'driver=esp32s3.gpio,property=strap_mode,value=0x07')


def need(condition, text):
    if not condition:
        raise AssertionError(text)


class Bench:
    """One unit: its flash in a file, the folder of its backup, and the tool."""

    def __init__(self, folder, flash):
        self.folder = pathlib.Path(folder)
        self.flash_file = self.folder / 'flash.bin'
        self.flash_file.write_bytes(flash)

    def flash(self):
        return self.flash_file.read_bytes()

    @contextlib.contextmanager
    def in_its_loader(self):
        """The emulator, waiting for the tool: (emulator, port)."""
        with socket.socket() as free:
            free.bind(('127.0.0.1', 0))
            port = free.getsockname()[1]
        with emulator_check.Emulator(self.folder, MAC, f'tcp:127.0.0.1:{port},server=on,wait=off', DOWNLOAD_MODE) as emulator:
            wait_for(port)
            yield emulator, port

    def command(self, port, *words):
        """(exit code, text, blocks of 64 KB that were written)"""
        text, written = io.StringIO(), []
        import unit_link    # not earlier: the tool itself has to load esptool, with its own settings
        write_block = unit_link.Unit._write_block

        def counted(unit, at, block):
            write_block(unit, at, block)
            written.append(at)
        with mock.patch.object(unit_link.Unit, '_write_block', counted), contextlib.redirect_stdout(text), contextlib.redirect_stderr(text):
            code = first_install.main([*words, '--folder', str(self.folder / 'backup'), '--port', f'socket://127.0.0.1:{port}'])
        return code, text.getvalue(), len(written)

    def tool(self, *words, killed_after=None):
        """As above. The emulator runs only as long as the tool, as if the cable was connected for that time."""
        with self.in_its_loader() as (emulator, port):
            if killed_after:
                threading.Thread(target=lambda: (killed_after(), emulator.cut_power()), daemon=True).start()
            return self.command(port, *words)

    def starts(self, programs):
        """The program that the real boot loader starts, and what it wrote into the flash by then."""
        name, after = emulator_check.started(self.flash(), MAC, programs)
        self.flash_file.write_bytes(after)
        return name


def wait_for(port):
    """A connection to try it would be the only one that QEMU takes; so look at the list of open ports instead."""
    wanted = f'0100007F:{port:04X} 00000000:0000 0A'
    end = time.monotonic() + 60
    while wanted not in pathlib.Path('/proc/net/tcp').read_text():
        need(time.monotonic() < end, 'the emulator does not start')
        time.sleep(0.05)
    time.sleep(0.5)


def new_unit(build, slot):
    ours = (build / 'open_thermostat3.bin').read_bytes()
    original = made.renamed(ours, ff.VENDORS, 'stands for 3.0.0', number_mark(MAC))
    older = made.renamed(ours, ff.VENDORS, 'stands for 2.2', number_mark(MAC))
    flash = made.whole_flash(original, slot, entry(1) + (entry(2) if slot else BLANK), older if slot else b'', (build / 'bootloader/bootloader.bin').read_bytes())
    return flash, {'the original': original, 'ours': ours, 'the older original': older}


def installed(flash, backup, ours):
    """What the flash has to hold after `install`, by the plan and without a cable."""
    unit = MemoryUnit(flash, MAC)
    writing.carry_out(unit, writing.plan_install(unit, backup, ours), lambda _: None)
    return bytes(unit.flash)


def whole_way(build, slot, folder):
    flash, programs = new_unit(build, slot)
    bench = Bench(folder, flash)
    ours = str(build / 'open_thermostat3.bin')

    def step(name, *words, code=0):
        begin = time.monotonic()
        result, text, _ = bench.tool(*words)
        need(result == code, f'{name}: {text}')
        print(f'   {name}: {time.monotonic() - begin:.0f} s', flush=True)
        return text

    step('backup', 'backup')
    for name in saved_flash.COPIES:
        need((bench.folder / 'backup' / name).read_bytes() == flash, f'{name} is not the flash')
    need('Nothing was written' in step('dry run of install', 'install', ours), 'no word that nothing was written')
    need(bench.flash() == flash, 'the dry run has written')
    step('install', 'install', ours, '--write')
    need(bench.flash() == installed(flash, bench.folder / 'backup', ours), 'the flash is not what the plan says')
    need(bench.starts(programs) == 'ours', 'ours does not start')
    need(bench.starts(programs) == 'the original', 'the original does not come back after a cut during the trial')
    need('Nothing was written' in step('dry run of restore', 'restore'), 'no word that nothing was written')
    step('restore', 'restore', '--write')
    need(bench.flash() == flash, 'not the backup')
    need(bench.starts(programs) == 'the original', 'the original does not start after restore')


def a_moment(bench, chance, longest=40):
    """Waits until the tool writes, and then a little."""
    before = bench.flash()

    def wait():
        while bench.flash() == before:
            time.sleep(0.05)
        time.sleep(chance.uniform(0, longest) if chance.random() < 0.7 else 0)
    return wait


def cable_out(build, number, folder):
    """The connection breaks off for longer than esptool tries to get it back, and the chip keeps its power."""
    flash, programs = new_unit(build, number % 2)
    bench = Bench(folder, flash)
    ours = str(build / 'open_thermostat3.bin')
    saved_flash.make(MemoryUnit(flash, MAC), bench.folder / 'backup', lambda _: None)
    wait = a_moment(bench, random.Random(number), 15)
    with bench.in_its_loader() as (emulator, port):
        threading.Thread(target=lambda: (wait(), Cable.pull()), daemon=True).start()
        code, text, first_blocks = bench.command(port, 'install', ours, '--write')
        need(code == 1 and 'repeat the same command' in text, f'no word on what to do: {text}')
        Cable.is_out = False
        print('system_reset', file=emulator._process.stdin, flush=True)    # what the lines of a real cable do when the tool connects
        time.sleep(2)
        code, text, second_blocks = bench.command(port, 'install', ours, '--write')
        need(code == 0, f'the same command again: {text}')
    need(bench.flash() == installed(flash, bench.folder / 'backup', ours), 'the flash is not what the plan says')
    need(bench.starts(programs) == 'ours', 'ours does not start')
    return f'install, cable out after {first_blocks} blocks, {second_blocks} written by the same command again: ours starts'


def failed_trials(build, update, slot, folder):
    flash, programs = new_unit(build, slot)
    del programs['ours']
    bench = Bench(folder, flash)
    saved_flash.make(MemoryUnit(flash, MAC), bench.folder / 'backup', lambda _: None)
    crashes = {}
    for conduct in ('crash', 'stop'):
        programs[conduct] = made.renamed((update / 'open_thermostat3_emulator.bin').read_bytes(), ff.OURS, f'1.0.0-{conduct}')
        crashes[conduct] = folder / f'{conduct}.bin'
        crashes[conduct].write_bytes(programs[conduct])
    of_first = 'Version 1.0.0-crash started once and was never confirmed: it crashed or lost power during the trial'
    of_second = f'Version 1.0.0-stop seems to have started and not stayed, but noted nothing.*The change of version before: {of_first}'

    def installed_and_crashed(conduct, reason):
        code, text, _ = bench.tool('install', str(crashes[conduct]), '--write')
        need(code == 0 and re.search(f'Last trial of Open Thermostat: {reason}.*1 of 2', text, re.DOTALL), f'install: {text}')
        with emulator_check.Emulator(bench.folder, MAC, extra=('-nic', 'user,model=open_eth,restrict=on')) as emulator:
            need(emulator.first_program(programs) == conduct, f'{conduct} does not start')
            print(f'   1.0.0-{conduct} starts', flush=True)
            need(emulator.first_program({'the original': programs['the original']}, 600) == 'the original', 'the original does not come back by itself')
        print('   it crashes, the original comes back by itself', flush=True)

    def told(reason, notes):
        before = bench.flash()
        code, text, _ = bench.tool('trial')
        need(code == 0 and re.search(f'Last trial of Open Thermostat: {reason}', text), f'trial: {text}')
        need(bench.flash() == before, 'the command "trial" has written')
        need(len(list((bench.folder / 'backup').glob('last-trial-*.txt'))) == notes, 'the reason was not kept')
        print('   ' + text.strip().replace(str(bench.folder), '...').replace('\n', '\n   '), flush=True)

    installed_and_crashed('crash', 'none is noted')
    told(of_first, 1)
    reports = [path.read_bytes() for path in (bench.folder / 'backup').glob('crash-report-*.bin')]
    need(len(reports) == 1 and b'\x7fELF' in reports[0][:64], 'no real report of the crash was kept')
    installed_and_crashed('stop', of_first)
    told(of_second, 2)


def cut_somewhere(build, number, folder):
    """Returns what was hit."""
    chance = random.Random(number)
    flash, programs = new_unit(build, number % 2)
    bench = Bench(folder, flash)
    ours = str(build / 'open_thermostat3.bin')
    saved_flash.make(MemoryUnit(flash, MAC), bench.folder / 'backup', lambda _: None)
    words = ('install', ours, '--write')
    if number % 4 >= 2:
        flash_now = bytearray(installed(flash, bench.folder / 'backup', ours))
        flash_now[fl.BY_NAME['nvs'].at:fl.BY_NAME['nvs'].at + 3000] = bytes(3000)
        bench.flash_file.write_bytes(flash_now)
        words = ('restore', '--write')
    code, text, first_blocks = bench.tool(*words, killed_after=a_moment(bench, chance))
    hit = 'cut' if code else 'finished before the cut'
    need(code == 0 or 'What the thermostat does now' in text or 'Nothing' in text, text)
    first = bench.starts(programs)
    need(first is not None, 'nothing starts')
    if code and first == 'the original' or words[0] == 'restore':
        code, text, second_blocks = bench.tool(*words)
        need(code == 0, f'the same command again: {text}')
        hit += f' after {first_blocks} blocks, {second_blocks} written by the same command again'
        need(bench.starts(programs) == ('ours' if words[0] == 'install' else 'the original'), 'after the second attempt')
    return f'{words[0]}, {hit}: {first} starts'


CASES = {'cuts': cut_somewhere, 'cable': cable_out}


def main():
    words = sys.argv[2:]
    if len(sys.argv) not in (2, 4) or words and words[0] not in (*CASES, 'trial'):
        sys.exit(__doc__)
    build = pathlib.Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory() as top:
        if words and words[0] in CASES:
            for number in range(int(words[1])):
                folder = pathlib.Path(top) / str(number)
                folder.mkdir()
                print(f'{number}: {CASES[words[0]](build, number, folder)}   (load {os.getloadavg()[0]:.0f})', flush=True)
        else:
            for slot in (0, 1):
                folder = pathlib.Path(top) / str(slot)
                folder.mkdir()
                print(f'original in slot {slot + 1}', flush=True)
                if words:
                    failed_trials(build, pathlib.Path(words[1]).resolve(), slot, folder)
                else:
                    whole_way(build, slot, folder)
    print('all passed')


main()
