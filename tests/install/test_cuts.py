"""The cable is pulled out or the power fails in every block that is written, and the thermostat is switched on again."""
import unittest

import made_flash    # noqa: F401  it makes the tool importable
import saved_flash
from made_flash import BLANK, after_our_update, entry, ff, fl, program_that_starts, small_program
from memory_unit import MemoryUnit
from unit_case import MAC, ORIGINAL, OURS, UNITS, UnitCase

KNOWS = (True, False)    # whether the boot loader can start a version on trial


class Installing(UnitCase):
    def test_original_starts_until_the_entry_is_complete(self):
        for name in UNITS:
            self.folder = self.top / name
            unit = self.backed_up(name)
            for cut, at, torn_bytes in self.cuts(unit, self.install):
                is_complete = fl.OTADATA.at <= at < fl.OTADATA.at + fl.OTADATA.size and torn_bytes >= 32
                with self.subTest(name, at=hex(at), torn_bytes=torn_bytes):
                    for knows in KNOWS:
                        self.assertEqual(program_that_starts(cut.flash, knows)[0], OURS if is_complete else ORIGINAL)
                    if not is_complete:
                        self.install(cut)    # the same command again
                        self.assertEqual(program_that_starts(cut.flash)[0], OURS)

    def test_original_comes_back_if_the_trial_is_not_confirmed(self):
        for name in UNITS:
            self.folder = self.top / name
            unit = self.backed_up(name)
            self.install(unit)
            version, flash = program_that_starts(unit.flash)
            self.assertEqual(version, OURS)
            version, flash = program_that_starts(flash)
            self.assertEqual(version, ORIGINAL, name)
            again = MemoryUnit(flash, MAC)    # and ours can be installed once more
            self.install(again)
            self.assertEqual(program_that_starts(again.flash)[0], OURS)


class Restoring(UnitCase):
    def states(self, name):
        """What a unit can hold when its owner wants the backup back."""
        unit = self.backed_up(name)
        backup = bytes(unit.flash)
        self.install(unit)
        installed = bytes(unit.flash)
        yield 'installed', installed
        started = bytearray(program_that_starts(installed)[1])
        settings = fl.BY_NAME['nvs']
        started[settings.at:settings.at + 100] = b'\x07' * 100
        yield 'on trial', bytes(started)
        yield 'after our first update', after_our_update(started, small_program(version='ours 1.1', filling=0x66))
        yield 'list of starts gone', backup[:fl.OTADATA.at] + BLANK + BLANK + backup[fl.OTADATA.at + fl.OTADATA.size:]

    def test_something_starts_at_every_moment(self):
        for name in UNITS:
            self.folder = self.top / name
            for state, flash in self.states(name):
                backup = (self.folder / 'full-backup-1.bin').read_bytes()
                for cut, at, torn_bytes in self.cuts(MemoryUnit(flash, MAC), self.restore):
                    with self.subTest(name, state=state, at=hex(at), torn_bytes=torn_bytes):
                        for knows in KNOWS:
                            self.assertIsNotNone(program_that_starts(cut.flash, knows)[0])
                    if torn_bytes == 0:
                        self.restore(cut)
                        self.assertEqual(bytes(cut.flash), backup)

    def test_list_never_names_a_program_that_is_not_whole(self):
        """The boot loader would take the other slot then, but that is its last resort and not our plan."""
        for name, (slot, _, _) in UNITS.items():
            self.folder = self.top / name
            unit = self.backed_up(name)
            self.install(unit)
            unit.flash[fl.SLOTS[slot].at + 5000] ^= 1    # the original is damaged, ours runs
            for cut, at, _ in self.cuts(unit, self.restore):
                if at < fl.SLOTS[1 - slot].at or at >= fl.SLOTS[1 - slot].at + fl.SLOTS[1 - slot].size:
                    named = fl.SLOTS[fl.slot_that_starts(bytes(cut.flash[fl.OTADATA.at:fl.OTADATA.at + fl.OTADATA.size]))]
                    program = bytes(cut.flash[named.at:named.at + named.size])
                    self.assertEqual(ff.check(program, saved_flash.expected_by(cut)).fault, '', f'{name}, cut at {at:#x}')

    def test_sectors_of_the_list_in_any_state(self):
        """Both sectors are written in one go; the chip may have erased, begun or finished each of them."""
        for name in UNITS:
            self.folder = self.top / name
            unit = self.backed_up(name)
            before = bytes(unit.flash[fl.OTADATA.at:fl.OTADATA.at + fl.OTADATA.size])
            self.install(unit)
            now = bytes(unit.flash[fl.OTADATA.at:fl.OTADATA.at + fl.OTADATA.size])
            for first in range(4):
                for second in range(4):
                    sectors = [(now[at:at + fl.SECTOR], BLANK, before[at:at + 17].ljust(fl.SECTOR, b'\xff'), before[at:at + fl.SECTOR])[kind]
                               for at, kind in ((0, first), (fl.SECTOR, second))]
                    unit.flash[fl.OTADATA.at:fl.OTADATA.at + fl.OTADATA.size] = b''.join(sectors)
                    self.assertIn(program_that_starts(unit.flash)[0], (ORIGINAL, OURS))

    def test_new_boot_loader_comes_first_and_can_be_repeated(self):
        unit = self.backed_up()
        backup = bytes(unit.flash)
        unit.flash[0x3000:0x3010] = bytes(16)
        for cut, _, torn_bytes in self.cuts(unit, self.restore):
            if torn_bytes == 0:
                self.restore(cut)
                self.assertEqual(bytes(cut.flash), backup)


class Model(unittest.TestCase):
    def test_entry_without_a_state_is_no_trial(self):
        """Why the entry is written in one block: a chip that lost its power between checksum and state would start ours without a trial.
        That is a window of microseconds within one page of the flash, and ESP-IDF's own updates have it too."""
        self.assertEqual(fl.state_in_force(entry(1) + entry(2, fl.UNDEFINED)), fl.UNDEFINED)


if __name__ == '__main__':
    unittest.main()
