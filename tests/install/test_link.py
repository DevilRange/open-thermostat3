"""The decisions of the connection, with a stand-in for esptool, so that the gate needs neither the package nor a port.

The real esptool is used in tests/install/emulator/run.py."""
import configparser
import contextlib
import importlib
import io
import os
import signal
import sys
import time
import types
import unittest
from unittest import mock

import made_flash as made
from made_flash import MAC
from words import Lost, Stop


class Chip:
    """What unit_link asks of esptool's object for a chip."""
    ESP_ROM_BAUD = 115200

    def __init__(self, flash=b'', name='ESP32-S3', flags=(), crypt_count=0, compatible=0):
        self.CHIP_NAME, self.flash, self.compatible = name, bytearray(flash), compatible
        self.security = {'flash_crypt_cnt': crypt_count, 'parsed_flags': {flag: flag in flags for flag in ('SECURE_BOOT_EN', 'SECURE_DOWNLOAD_ENABLE')}}
        self._port = mock.Mock()
        self.hard_reset, self.change_baud, self.flash_set_parameters = mock.Mock(), mock.Mock(), mock.Mock()
        self.written = []

    def get_security_info(self):
        return self.security

    def read_mac(self):
        return tuple(MAC)

    def read_reg(self, _):
        return self.compatible

    def get_chip_revision(self):
        return 2

    def get_blk_version_major(self):
        return 1

    def get_blk_version_minor(self):
        return 3

    def read_flash(self, at, size):
        return bytes(self.flash[at:at + size])

    def flash_md5sum(self, at, size):
        return made.hashlib.md5(self.flash[at:at + size]).hexdigest()


class Connection(unittest.TestCase):
    def link(self, chip, size='8MB'):
        """The module, with a package esptool that finds this chip."""
        self.opened = []

        def serial_for_url(port, exclusive, do_not_open):
            self.assertTrue(exclusive and do_not_open)
            self.opened.append(port)
            return chip._port

        def detect_chip(port, connect_mode):
            self.assertIs(port, chip._port)
            port.open.assert_called_once()
            self.opened.append(connect_mode)
            return chip

        def write_flash(_, parts, no_progress):
            for at, content in parts:
                chip.flash[at:at + len(content)] = content
                chip.written.append((at, len(content)))
        names = ('esptool', 'esptool.cmds', 'esptool.logger', 'esptool.reset', 'esptool.util', 'serial')
        package, commands, logger, reset, util, serial = (types.ModuleType(name) for name in names)
        package.FatalError = type('FatalError', (RuntimeError,), {})
        serial.SerialException = type('SerialException', (OSError,), {})
        serial.serial_for_url = serial_for_url
        self.reset_without_chip = mock.Mock()
        reset.HardReset = lambda port: self.reset_without_chip
        commands.detect_chip, commands.write_flash = detect_chip, write_flash
        commands.attach_flash, commands.run_stub, commands.detect_flash_size = (lambda _: None), (lambda esp: esp), (lambda _: size)
        logger.log = mock.Mock()
        util.flash_size_bytes = lambda text: int(text.removesuffix('MB')) * 0x100000
        patch = mock.patch.dict(sys.modules, dict(zip(names, (package, commands, logger, reset, util, serial))))
        patch.start()
        self.addCleanup(patch.stop)
        sys.modules.pop('unit_link', None)
        self.addCleanup(sys.modules.pop, 'unit_link', None)
        return importlib.import_module('unit_link')

    def test_who_it_is(self):
        chip = Chip(compatible=2)
        unit = self.link(chip).Unit('COM5', 460800)
        self.assertEqual((unit.mac, unit.flash_bytes, unit.chip, unit.block), (MAC, 0x800000, (2, True), (103, False)))
        self.assertEqual(self.opened, ['COM5', 'default-reset'])
        chip.change_baud.assert_called_once_with(460800)
        unit.leave()
        chip.hard_reset.assert_called_once()
        chip._port.close.assert_called_once()
        unit.leave()

    def test_refused_and_let_go(self):
        for words, chip, size in (('something else is connected', Chip(name='ESP32'), '8MB'), ('locked', Chip(crypt_count=1), '8MB'), ('locked', Chip(crypt_count=7), '8MB'),
                                  ('locked', Chip(flags=('SECURE_BOOT_EN',)), '8MB'), ('locked', Chip(flags=('SECURE_DOWNLOAD_ENABLE',)), '8MB'),
                                  ('size of the flash is not known', Chip(), None)):
            with self.subTest(words):
                with self.assertRaisesRegex(Stop, words):
                    self.link(chip, size).Unit('COM5', 115200)
                self.reset_without_chip.assert_called_once()
                chip._port.close.assert_called_once()

    def test_encryption_that_was_switched_off_again(self):
        self.assertEqual(self.link(Chip(crypt_count=3)).Unit('COM5', 115200).mac, MAC)

    def test_not_over_the_network(self):
        link = self.link(Chip())
        for port in ('socket://192.168.1.5:3333', 'socket://127.0.0.1.example.org:80', 'socket://localhost:1'):
            with self.assertRaisesRegex(Stop, 'not over the network'):
                link.Unit(port, 115200)
        self.assertEqual(self.opened, [])

    def test_reads_and_writes_in_blocks(self):
        chip = Chip(bytes(range(256)) * 0x800)
        steps = []
        unit = self.link(chip).Unit('COM5', 115200, lambda *step: steps.append(step))
        self.assertEqual(unit.read(0x1000, 0x18000), bytes(chip.flash[0x1000:0x19000]))
        self.assertEqual(steps, [('Reading', 0x10000, 0x18000), ('Reading', 0x18000, 0x18000)])
        content = bytes(chip.flash[:0x10000]) + b'\x07' * 0x1000
        unit.write(0, content)
        self.assertEqual(chip.written, [(0x10000, 0x1000)])    # the first block held its content already
        self.assertEqual(bytes(chip.flash[:0x11000]), content)

    def test_trouble_with_the_cable(self):
        chip = Chip()
        link = self.link(chip)
        unit = link.Unit('COM5', 115200)
        for error in (link.esptool.FatalError('lost'), link.serial.SerialException('gone'), OSError('unplugged'), link.TerminalError('no longer there')):
            chip.read_flash = mock.Mock(side_effect=error)
            with self.assertRaisesRegex(Lost, f'connection to the thermostat broke off: {error}'):
                unit.read(0, 10)
        self.reset_without_chip.side_effect = link.TerminalError('no longer there')
        with contextlib.redirect_stderr(io.StringIO()) as text:
            unit.leave()
        self.assertIn('Take its power away for a moment', text.getvalue())
        chip.hard_reset.assert_not_called()    # it would ask the chip, and wait
        chip._port.close.assert_called_once()

    def test_stopped_while_it_connects(self):
        """The chip sits in its loader from the first moment on; whatever happens then, it has to start again."""
        for place in ('detect_chip', 'run_stub'):
            for error in (KeyboardInterrupt(), MemoryError()):
                chip = Chip()
                link = self.link(chip)
                with self.subTest(place), mock.patch.object(link, place, mock.Mock(side_effect=error)), self.assertRaises(type(error)):
                    link.Unit('COM5', 460800)
                self.assertEqual((chip.hard_reset.called, self.reset_without_chip.called), (False, True))
                self.assertTrue(chip._port.dtr is False and chip._port.rts is False, 'the request for the loader is taken back')
                chip._port.close.assert_called_once()

    def test_ctrl_c_during_the_restart(self):
        chip = Chip()
        chip.hard_reset.side_effect = lambda: os.kill(os.getpid(), signal.SIGINT)
        before = signal.getsignal(signal.SIGINT)
        said = mock.Mock()
        said.write.side_effect = lambda _: os.kill(os.getpid(), signal.SIGINT)    # already while the line is printed
        with contextlib.redirect_stdout(said):
            self.link(chip).Unit('COM5', 460800).leave()
        self.assertIn(mock.call('Starting the thermostat again ...'), said.write.mock_calls)
        chip.hard_reset.assert_called_once()
        chip._port.close.assert_called_once()
        self.assertIs(signal.getsignal(signal.SIGINT), before)

    def test_no_answer(self):
        link = self.link(Chip())
        with mock.patch.object(link, 'detect_chip', mock.Mock(side_effect=link.esptool.FatalError('no sync'))), self.assertRaisesRegex(Lost, '(?s)no sync.*Boot'):
            link.Unit('COM5', 460800)
        self.reset_without_chip.assert_called_once()

    def test_says_that_it_waits(self):
        chip = Chip()
        link = self.link(chip)
        unit = link.Unit('COM5', 460800)
        chip.read_flash = lambda *_: time.sleep(0.2) or b'x'
        with contextlib.redirect_stdout(io.StringIO()) as quick:
            unit.read(0, 1)
        with contextlib.redirect_stdout(io.StringIO()) as slow, mock.patch.object(link, 'TELL_AFTER_S', 0.05):
            unit.read(0, 1)
        self.assertEqual(quick.getvalue(), '')
        self.assertIn('Still waiting for the chip', slow.getvalue())

    def test_longer_waits_than_esptools_own(self):
        settings = configparser.ConfigParser()
        self.link(Chip())
        settings.read(os.environ['ESPTOOL_CFGFILE'])
        self.assertGreaterEqual(settings.getint('esptool', 'timeout'), 10)

    def test_port_that_cannot_be_opened(self):
        for system, error, words in (('linux', '[Errno 13] Permission denied', 'dialout'), ('linux', '[Errno 2] No such file', 'the right one'),
                                     ('win32', 'PermissionError(13)', 'no other program')):
            chip = Chip()
            link = self.link(chip)
            chip._port.open.side_effect = link.serial.SerialException(error)
            with self.subTest(error), mock.patch.object(sys, 'platform', system), self.assertRaisesRegex(Stop, f'(?s)COM5 cannot be opened.*{words}'):
                link.Unit('COM5', 460800)
            self.assertFalse(chip.hard_reset.called or self.reset_without_chip.called)


if __name__ == '__main__':
    unittest.main()
