"""The command line: what the user types and reads. No port of this computer is opened: the thermostat is one in memory."""
import contextlib
import io
import os
import shlex
import signal
import sys
import unittest
from unittest import mock

from made_flash import entry, fl, program_that_starts
from unit_case import ORIGINAL, OURS, UnitCase

import endings
import first_install
from words import Lost


class Commands(UnitCase):
    def run_tool(self, *words, unit=None):
        """(exit code, everything printed)"""
        text = io.StringIO()
        connect = mock.patch.object(first_install, 'connect', lambda _: unit) if unit else contextlib.nullcontext()
        with connect, contextlib.redirect_stdout(text), contextlib.redirect_stderr(text):
            code = first_install.main([*words, '--folder', str(self.folder)])
        return code, text.getvalue()

    def test_the_whole_way(self):
        unit = self.unit()
        left = []
        unit.leave = lambda: left.append(1)
        backup = bytes(unit.flash)
        self.assertEqual(self.run_tool('backup', unit=unit)[0], 0)
        code, text = self.run_tool('install', str(self.file), unit=unit)
        self.assertEqual((code, bytes(unit.flash)), (0, backup), 'written without --write')
        self.assertIn('Nothing was written.', text)
        self.assertEqual(text.count('If the power fails or the cable is pulled out'), 2)
        code, text = self.run_tool('install', str(self.file), '--write', unit=unit)
        self.assertEqual((code, program_that_starts(unit.flash)[0]), (0, OURS))
        self.assertIn('Leave the cable plugged in', text)
        installed = bytes(unit.flash)
        code, text = self.run_tool('restore', unit=unit)
        self.assertEqual((code, bytes(unit.flash)), (0, installed), 'written without --write')
        self.assertIn('Nothing was written.', text)
        self.assertEqual(self.run_tool('restore', '--write', unit=unit)[0], 0)
        self.assertEqual((bytes(unit.flash), program_that_starts(unit.flash)[0]), (backup, ORIGINAL))
        self.assertEqual(len(left), 5, 'the thermostat has to start again after every command')

    def test_refusals_are_plain_words_and_an_exit_code(self):
        unit = self.unit()
        code, text = self.run_tool('install', str(self.file), '--write', unit=unit)
        self.assertEqual(code, 1)
        self.assertIn('holds no complete backup of this tool', text)
        self.assertNotIn('Traceback', text)
        self.assertEqual(self.run_tool('backup', unit=self.unit(original=b''))[0], 3)

    def test_without_the_package_or_a_port(self):
        with mock.patch.dict(sys.modules, {'esptool': None, 'unit_link': None}):
            code, text = self.run_tool('backup', '--port', 'nothing')
        self.assertEqual(code, 1)
        self.assertIn('pip install -r requirements.txt', text)
        link = mock.Mock(ports=lambda: ['COM5  USB'])
        with mock.patch.dict(sys.modules, {'unit_link': link}):
            code, text = self.run_tool('backup')
        self.assertEqual(code, 1)
        self.assertIn('COM5  USB', text)
        link.Unit.assert_not_called()
        link.ports = list
        with mock.patch.dict(sys.modules, {'unit_link': link}):
            self.assertIn('touch it so that it lights up', self.run_tool('backup')[1])

    def test_says_that_nobody_heats_before_it_connects(self):
        said = io.StringIO()
        link = mock.Mock(Unit=lambda *_: self.assertIn('nobody controls the heating', said.getvalue()))
        with mock.patch.dict(sys.modules, {'unit_link': link}), contextlib.redirect_stdout(said):
            first_install.connect(mock.Mock(port='COM5'))
        self.assertIn('unplug the thermostat and plug it in again', said.getvalue())

    def test_closed_window(self):
        """SIGHUP and SIGTERM leave the thermostat running, like Ctrl-C, and a second one changes nothing."""
        for name in ('SIGHUP', 'SIGTERM', 'SIGINT'):
            if not hasattr(signal, name) or sys.platform == 'win32':
                continue
            handlers = [(number, signal.getsignal(number)) for number in endings.SIGNALS]
            unit = self.unit()
            unit.leave = mock.Mock(side_effect=lambda: os.kill(os.getpid(), signal.SIGINT))
            unit.read = lambda *_, name=name: os.kill(os.getpid(), getattr(signal, name))
            try:
                endings.treat_like_ctrl_c()
                code, text = self.run_tool('backup', unit=unit)
            finally:
                for number, handler in handlers:
                    signal.signal(number, handler)
            self.assertEqual((code, list(self.folder.iterdir())), (1, []))
            self.assertIn('Nothing was written', text)
            unit.leave.assert_called_once()
            self.folder.rmdir()

    def test_reason_of_the_last_trial(self):
        """Before anything is written, and with a command that writes nothing."""
        self.back_up(self.unit())
        for words in (['trial'], ['install', str(self.file)], ['install', str(self.file), '--write'], ['restore'], ['restore', '--write']):
            unit = self.unit(otadata=entry(1) + entry(2, fl.ABORTED), other=self.file.read_bytes())
            before = bytes(unit.flash)
            code, text = self.run_tool(*words, unit=unit)
            with self.subTest(words):
                self.assertEqual(code, 0, text)
                self.assertRegex(text.lstrip(), '^Last trial of Open Thermostat: Version ours 1.0 seems to have started')
                self.assertEqual(bytes(unit.flash) == before, '--write' not in words)

    def test_connection_lost(self):
        """The command to copy is one that the shell understands again."""
        self.back_up(self.unit())
        for write in ([], ['--write']):
            unit = self.unit()
            name = 'write' if write else 'digest'
            setattr(unit, name, mock.Mock(side_effect=Lost('The connection broke off: gone')))
            code, text = self.run_tool('install', str(self.file), *write, unit=unit)
            command = next(line for line in text.splitlines() if line.startswith('   python '))
            self.assertEqual(code, 1)
            self.assertEqual(shlex.split(command)[2:], ['install', str(self.file), *write, '--folder', str(self.folder)])
            self.assertIn('--baud 115200', text)
            self.assertEqual('What the thermostat does now' in text, bool(write))
            self.assertEqual('not written again' in text, bool(write))

    def test_folder_in_the_home_folder(self):
        with mock.patch.dict(os.environ, {'HOME': str(self.top), 'USERPROFILE': str(self.top)}):
            options = first_install.parser().parse_args(['restore', '--folder', '~/kept'])
        self.assertEqual(options.folder, self.top / 'kept')


if __name__ == '__main__':
    unittest.main()
