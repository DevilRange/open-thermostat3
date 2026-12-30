"""A thermostat in memory, a folder for its backup, and a file of ours: the common ground of the tests of the steps."""
import pathlib
import tempfile
import unittest

import made_flash as made
import saved_flash
import writing
from made_flash import BLANK, MAC, entry, ff, fl, number_mark, small_program
from memory_unit import MemoryUnit, PowerCut
from words import Stop

OURS, ORIGINAL, OLDER = 'ours 1.0', 'original 3.0', 'original 2.2'
# How a unit can come to its owner: slot of the original, list of starts, what is in the other slot
UNITS = {
    'never updated': (0, BLANK + BLANK, False),
    'started once': (0, entry(1) + BLANK, False),
    'updated once': (1, entry(1) + entry(2, fl.CONFIRMED), True),
    'updated twice': (0, entry(3, fl.CONFIRMED) + entry(2, fl.CONFIRMED), True),
    'an update failed': (1, entry(3, fl.ABORTED) + entry(2, fl.CONFIRMED), True),
    'old boot loader': (1, entry(1, fl.UNDEFINED) + entry(2, fl.UNDEFINED), True),
}


def original(version=ORIGINAL, number=number_mark(MAC), filling=0x21):
    return small_program(ff.VENDORS, version, number, filling=filling)


class UnitCase(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.top = pathlib.Path(temporary.name)
        self.folder = self.top / 'backup'
        self.file = self.top / 'open-thermostat3-1.0-update.bin'
        self.file.write_bytes(small_program(version=OURS))
        self.said = []

    def say(self, line):
        self.said.append(line)

    def unit(self, name='started once', **changes):
        slot, otadata, has_older = UNITS[name]
        other = original(OLDER, filling=0x42) if has_older else b''
        return MemoryUnit(made.whole_flash(**{'original': original(), 'slot': slot, 'otadata': otadata, 'other': other, **changes}), MAC)

    def back_up(self, unit, folder=None):
        return saved_flash.make(unit, folder or self.folder, self.say)

    def backed_up(self, name='started once', **changes):
        unit = self.unit(name, **changes)
        self.assertTrue(self.back_up(unit), self.said[-1])
        return unit

    def install(self, unit):
        writing.carry_out(unit, writing.plan_install(unit, self.folder, self.file), self.say)

    def restore(self, unit):
        writing.carry_out(unit, writing.plan_restore(unit, self.folder), self.say)

    def refused(self, words, step, *arguments):
        """The step stops with these words, and the thermostat holds what it held before."""
        unit = arguments[0]
        before = bytes(unit.flash)
        with self.assertRaisesRegex(Stop, words):
            step(*arguments)
        self.assertEqual(bytes(unit.flash), before)

    def cuts(self, unit, step):
        """Yields the unit after a cut in each block that the step writes, with none, some or all of that block written."""
        whole = MemoryUnit(unit.flash, MAC)
        step(whole)
        for number, (at, size) in enumerate(whole.written):
            for torn_bytes in (0, 4, 20, 27, 28, 30, 32, fl.SECTOR, fl.SECTOR + 10) if at == fl.OTADATA.at else (0, 4, 28, 32) if size == fl.SECTOR else (0, size - 1):
                if torn_bytes < size:
                    cut = MemoryUnit(unit.flash, MAC)
                    cut.blocks_left, cut.torn_bytes = number, torn_bytes
                    with self.assertRaises(PowerCut):
                        step(cut)
                    cut.blocks_left = None
                    yield cut, at, torn_bytes
