"""The connected thermostat. The only file that uses esptool, which speaks with the loader in the chip's own ROM; nothing of that is ours."""
import contextlib
import hashlib
import os
import pathlib
import sys
import threading

os.environ.setdefault('ESPTOOL_CFGFILE', str(pathlib.Path(__file__).with_name('esptool.cfg')))    # read when esptool is loaded

import esptool
import serial
from esptool.cmds import attach_flash, detect_chip, detect_flash_size, run_stub, write_flash
from esptool.logger import log
from esptool.reset import HardReset
from esptool.util import flash_size_bytes

import endings
from firmware_file import Revision
from words import Lost, Stop

try:
    from termios import error as TerminalError    # Linux, macOS: raised when the cable is pulled out while the port is set up
except ImportError:
    TerminalError = OSError

TROUBLE = (esptool.FatalError, serial.SerialException, OSError, TerminalError)
TELL_AFTER_S = 10
BLOCK = 0x10000    # one step of reading and writing
EFUSE_REPEAT_DATA4 = 0x60007040    # bit 0: newer revisions of the chip stay compatible; bit 1: the same for its eFuse blocks
SOCKET = 'socket://'    # the chip in the emulator, on this computer; it has no lines for a reset
EMULATOR = SOCKET + '127.0.0.1:'


class Unit:
    """Everything that the steps need of a thermostat: who it is, read, write, compare. The tests have a second one that lives in memory."""

    def __init__(self, port, baud, progress=None):
        self._progress = progress or (lambda *_: None)
        log.set_verbosity('silent')
        self._esp = self._port = None
        self._answers = False
        if port.startswith(SOCKET) and not port.startswith(EMULATOR):
            raise Stop('A thermostat is connected by a cable, not over the network.')
        self._has_lines = not port.startswith(SOCKET)
        try:
            self._port = _opened(port)
            self._run(self._connect, baud)
        except BaseException:    # Ctrl-C too: the chip may sit in its loader by now, and then nobody controls the heating
            self.leave()
            raise

    def _connect(self, baud):
        try:
            esp = self._esp = detect_chip(self._port, connect_mode='default-reset' if self._has_lines else 'no-reset')
        except TROUBLE as error:    # esptool holds a chip whose watchdog restarts it, but not if the port disappears just then
            raise Lost(f'The chip does not answer: {error}\nIf that stays so, for example because the thermostat restarts again and again: '
                       'the button "Boot", docs/go-back.md.') from error
        if esp.CHIP_NAME != 'ESP32-S3':
            raise Stop(f'This is an {esp.CHIP_NAME}. The thermostat has an ESP32-S3, so something else is connected.')
        security = esp.get_security_info()
        flags = security['parsed_flags']
        if security['flash_crypt_cnt'].bit_count() % 2 or flags['SECURE_BOOT_EN'] or flags['SECURE_DOWNLOAD_ENABLE']:
            raise Stop('This chip is locked: its flash is encrypted, or it only starts signed programs. Ours would not start, and a copy would be '
                       'worth nothing. Nothing was changed.')
        self.mac = bytes(esp.read_mac())
        compatible = esp.read_reg(EFUSE_REPEAT_DATA4)
        self.chip = Revision(esp.get_chip_revision(), not compatible & 1)
        self.block = Revision(esp.get_blk_version_major() * 100 + esp.get_blk_version_minor(), not compatible & 2)
        esp = self._esp = run_stub(esp)
        if baud != esp.ESP_ROM_BAUD and self._has_lines:
            esp.change_baud(baud)
        attach_flash(esp)
        size = detect_flash_size(esp)
        if size is None:
            raise Stop('The size of the flash is not known, so a full copy is not possible. Nothing was changed.')
        self.flash_bytes = flash_size_bytes(size)
        esp.flash_set_parameters(self.flash_bytes)

    def _run(self, work, *arguments):
        """Trouble with cable, port or chip in one kind of exception."""
        self._answers = False    # stays so if the work is broken off by whatever
        try:
            with _told_if_slow():
                result = work(*arguments)
        except TROUBLE as error:
            raise Lost(f'The connection to the thermostat broke off: {error}') from error
        self._answers = True
        return result

    def read(self, at, size):
        content = bytearray()
        while len(content) < size:
            step = min(BLOCK, size - len(content))
            content += self._run(self._esp.read_flash, at + len(content), step)
            self._progress('Reading', len(content), size)
        return bytes(content)

    def digest(self, at, size):
        """MD5 of a part of the flash. The chip works it out itself, so it takes a second and not minutes."""
        return bytes.fromhex(self._run(self._esp.flash_md5sum, at, size))

    def write(self, at, content):
        """Whole sectors. Blocks that hold their content already are left alone; esptool compares every other one after writing."""
        for start in range(0, len(content), BLOCK):
            block = content[start:start + BLOCK]
            if self.digest(at + start, len(block)) != hashlib.md5(block).digest():
                self._run(self._write_block, at + start, block)
            self._progress('Writing', start + len(block), len(content))

    def _write_block(self, at, block):
        write_flash(self._esp, [(at, block)], no_progress=True)

    def leave(self):
        """Lets the thermostat start again, in whatever state the connection is."""
        with endings.ignored():
            self._leave()

    def _leave(self):
        if self._port is None:
            return
        port, self._port = self._port, None
        with contextlib.suppress(OSError):    # the window may be closed
            print('Starting the thermostat again ...', flush=True)
        try:
            if self._has_lines and self._answers:
                self._esp.hard_reset()
            elif self._has_lines:    # without a question to the chip: esptool would wait for the answers, and Ctrl-C does nothing here
                port.dtr = port.rts = False    # takes back a request for the loader that esptool may have begun
                HardReset(port)()
        except TROUBLE:
            print('The thermostat could not be restarted over the cable, so nobody controls the heating now. Take its power away for a moment.', file=sys.stderr)
        finally:
            port.close()


@contextlib.contextmanager
def _told_if_slow():
    """esptool waits without a word. Nobody shall take that for a program that hangs, and pull out the cable."""
    is_over = threading.Event()

    def tell():
        waited = 0
        while not is_over.wait(TELL_AFTER_S):
            waited += TELL_AFTER_S
            print(f'\n   Still waiting for the chip, {waited} seconds so far. Leave the cable in: the tool gives up by itself if no answer comes.', flush=True)
    watcher = threading.Thread(target=tell, daemon=True)
    watcher.start()
    try:
        yield
    finally:
        is_over.set()
        watcher.join()


def _opened(port):
    """As esptool does it, but here, so that the port is known even if the search for the chip is stopped."""
    try:
        link = serial.serial_for_url(port, exclusive=True, do_not_open=True)
        if sys.platform == 'win32':
            link.rts = link.dtr = False    # else Windows restarts the chip
        link.open()
        return link
    except TROUBLE as error:
        needs_right = ' Your user needs the right to it: sudo usermod -a -G dialout $USER, then log in again. On some systems the group is called uucp.'
        hint = needs_right if sys.platform.startswith('linux') and 'ermission' in str(error) else ' Is it the right one, and does no other program use it?'
        raise Stop(f'The port {port} cannot be opened: {error}.{hint}') from error


def ports():
    """The serial ports of this computer with their descriptions. Opens none."""
    from serial.tools.list_ports import comports
    return [f'{port.device}  {port.description}' for port in comports()]
