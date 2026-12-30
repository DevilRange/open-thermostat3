"""What the steps do, and what they refuse."""
import json
import re
import unittest
from unittest import mock

import made_flash as made
import saved_flash
import writing
from made_flash import MAC, OTHER_MAC, entry, ff, fl, number_mark, small_program
from memory_unit import MemoryUnit
from unit_case import ORIGINAL, OURS, UNITS, UnitCase, original
from words import Lost, Stop


class Backup(UnitCase):
    def test_keeps_two_equal_copies_and_the_program_that_runs(self):
        for name, (slot, _, _) in UNITS.items():
            folder = self.top / name
            unit = self.unit(name)
            self.assertTrue(self.back_up(unit, folder))
            self.assertEqual(unit.written, [])
            for copy in saved_flash.COPIES:
                self.assertEqual((folder / copy).read_bytes(), bytes(unit.flash))
                self.assertEqual((folder / copy).stat().st_mode & 0o077, 0)    # Wi-Fi password: for the user only
            self.assertEqual((folder / 'original-app.bin').read_bytes(), original())
            self.assertIn(f'{ORIGINAL}, built Dec 29 2026 18:20:05 with ESP-IDF v5.5.5, from slot {slot + 1} of 2.', '\n'.join(self.said))
        self.assertIn('Number of this thermostat in it: present.', self.said)
        self.assertIn('Boot loader: built with ESP-IDF v5.5.5, Aug 23 2026 16:32:26. It stays as it is.', self.said)
        self.assertIn('Can it start a version on trial? Unknown: its file does not say so.', self.said)

    def test_unequal_readings(self):
        unit = self.unit()
        good = unit.read
        readings = []

        def read(at, size):
            readings.append(at)
            content = bytearray(good(at, size))
            content[0x700000] ^= len(readings) - 1
            return bytes(content)
        unit.read = read
        with self.assertRaisesRegex(Stop, 'not equal'):
            self.back_up(unit)
        self.assertEqual(list(self.folder.iterdir()), [])

    def test_never_overwrites(self):
        unit = self.backed_up()
        with self.assertRaisesRegex(Stop, 'never overwritten'):
            self.back_up(unit)

    def test_units_beside_which_nothing_is_installed(self):
        moved = made.table(fl.KNOWN_TABLE[:4] + (fl.KNOWN_TABLE[4]._replace(size=0x30000),))
        trial = entry(1) + entry(2, fl.ON_TRIAL)
        for words, unit in (
                ('divided in a way', self.unit(parts=moved)), ('divided in a way', MemoryUnit(self.unit().flash[:0x400000], MAC)),
                ('ended the trial, so the version before', self.unit(slot=1, otadata=trial)), ('was not started yet', self.unit(slot=1, otadata=entry(1) + entry(2, fl.NEW))),
                ('ended the trial, so the original', self.unit(slot=1, otadata=trial, original=small_program(), other=original())),
                ('runs on this thermostat already', self.unit(original=small_program())), ('number of another', self.unit(original=original(number=number_mark(OTHER_MAC)))),
                ('does not contain the number', self.unit(original=original(number=b''))), ('not in one place', self.unit(original=original(number=number_mark(MAC) * 2))),
                ('damaged', self.unit(original=original()[:-1] + b'\0')), ('not a firmware file', self.unit(original=b''))):
            folder = self.top / str(len(self.said))
            with self.subTest(words):
                self.assertFalse(self.back_up(unit, folder))
                self.assertRegex(self.said[-1], words)
                self.assertEqual((folder / 'full-backup-2.bin').read_bytes(), bytes(unit.flash))    # the way back over USB is there all the same
                self.assertFalse((folder / 'original-app.bin').exists())
                self.refused('.', writing.plan_install, unit, folder, self.file)
                unit.flash[0x100] ^= 1
                writing.carry_out(unit, writing.plan_restore(unit, folder), self.say)
                self.assertEqual(bytes(unit.flash), (folder / 'full-backup-1.bin').read_bytes())


class Installing(UnitCase):
    def test_writes_only_the_unused_slot_and_one_sector(self):
        for name, (slot, _, _) in UNITS.items():
            self.folder = self.top / name
            unit = self.backed_up(name)
            before = bytes(unit.flash)
            self.install(unit)
            free = fl.SLOTS[1 - slot]
            self.assertTrue(all(free.at <= at < free.at + free.size for at, _ in unit.written[:-1]))
            at, size = unit.written[-1]
            self.assertEqual((at in (fl.OTADATA.at, fl.OTADATA.at + fl.SECTOR), size), (True, fl.SECTOR))
            self.assertEqual(unit.flash[:fl.OTADATA.at], before[:fl.OTADATA.at])
            self.assertEqual(saved_flash.content_of(unit.flash, fl.SLOTS[slot]), saved_flash.content_of(before, fl.SLOTS[slot]))
            self.assertEqual(unit.flash[fl.SLOTS[1].at + fl.SLOTS[1].size:], before[fl.SLOTS[1].at + fl.SLOTS[1].size:])

    def test_files_that_are_not_ours(self):
        unit = self.backed_up()
        good = self.file.read_bytes()
        for words, content in (("program of the vendor", original()), ('another device .open_thermostat3_emulator', small_program('open_thermostat3_emulator')),
                               ('incomplete', good[:-1]), ('damaged', good[:5000] + b'?' + good[5001:]), ('not a firmware file', b''), ('larger', good.ljust(0x3D0001, b'\0')),
                               ('full image', made.boot_loader('').ljust(0x8000, b'\xff') + made.table()),
                               ('version of this file is "4a338e68-dirty"', small_program(version='4a338e68-dirty')), ('version of this file is "1"', small_program(version='1')),
                               ('version of this file is ""', small_program(version=''))):
            with self.subTest(words):
                self.file.write_bytes(content)
                self.refused(words, writing.plan_install, unit, self.folder, self.file)
        self.file.unlink()
        self.refused('cannot be read', writing.plan_install, unit, self.folder, self.file)

    def test_backup_that_does_not_fit(self):
        unit = self.backed_up()
        for step in (writing.plan_install, writing.plan_restore):
            extra = (self.file,) if step is writing.plan_install else ()
            self.refused('no complete backup', step, unit, self.top / 'nowhere', *extra)
            self.refused('another thermostat', step, MemoryUnit(unit.flash, OTHER_MAC), self.folder, *extra)
            self.refused('16 MB', step, MemoryUnit(unit.flash + b'\xff' * len(unit.flash), MAC), self.folder, *extra)

    def test_backup_changed_on_the_computer(self):
        unit = self.backed_up()
        first, second = (self.folder / name for name in saved_flash.COPIES)
        content = first.read_bytes()
        changed = content[:0x7C0000] + b'!' + content[0x7C0001:]
        for copy in (second, first):
            copy.write_bytes(changed)
            self.refused('no longer equal', writing.plan_restore, unit, self.folder)
            copy.write_bytes(content)
        first.write_bytes(changed)
        second.write_bytes(changed)
        self.refused('no longer equal', writing.plan_restore, unit, self.folder)
        for copy in (first, second):
            copy.write_bytes(content[:-1])
        self.refused('no longer equal', writing.plan_restore, unit, self.folder)
        (self.folder / 'backup.json').write_text(json.dumps([1]))
        self.refused('no complete backup', writing.plan_restore, unit, self.folder)

    def test_way_back_is_missing_or_another(self):
        unit = self.backed_up()
        kept = self.folder / 'original-app.bin'
        for content in (original('original 2.2'), original(number=number_mark(OTHER_MAC)), original()[:-1], b''):
            kept.write_bytes(content)
            self.refused('is not the program that runs', writing.plan_install, unit, self.folder, self.file)
        kept.unlink()
        self.refused('original-app.bin is missing', writing.plan_install, unit, self.folder, self.file)

    def test_unit_changed_since_the_backup(self):
        otadata = fl.OTADATA.at
        for words, at, content in (
                ('boot loader or the partition table', 0x2000, b'?'), ('boot loader or the partition table', 0x8003, b'?'),
                ('updated since', otadata, entry(3)), ('updated since', otadata + fl.SECTOR, entry(2, fl.NEW)), ('updated since', otadata + fl.SECTOR, entry(2, fl.ON_TRIAL)),
                ('updated since', otadata + fl.SECTOR, entry(2)), ('updated since', otadata, b'\xff' * fl.SECTOR), ('original program', fl.SLOTS[0].at + 60000, b'?'),
                ('original program', fl.SLOTS[0].at + fl.SLOTS[0].size - 1, b'?')):
            with self.subTest(words, at=hex(at)):
                self.folder = self.top / str(len(self.said))
                unit = self.backed_up()
                unit.flash[at:at + len(content)] = content
                self.refused(words, writing.plan_install, unit, self.folder, self.file)

    def test_what_an_attempt_left_behind_does_not_count(self):
        for left_behind in (entry(2)[:16].ljust(fl.SECTOR, b'\xff'), entry(2, fl.ABORTED), b'\xff' * fl.SECTOR):
            self.folder = self.top / str(len(self.said))
            unit = self.backed_up()
            unit.flash[fl.OTADATA.at + fl.SECTOR:fl.OTADATA.at + 2 * fl.SECTOR] = left_behind
            self.install(unit)
            self.assertEqual(made.program_that_starts(unit.flash)[0], 'ours 1.0')


class ConnectedDuringTheTrial(UnitCase):
    """The connection restarts the chip, and for the boot loader that is a failed trial."""

    def on_trial(self, name):
        unit = self.backed_up(name)
        self.install(unit)
        version, unit.flash[:] = made.program_that_starts(unit.flash)
        self.assertEqual((version, fl.state_in_force(saved_flash.content_of(unit.flash, fl.OTADATA))), (OURS, fl.ON_TRIAL))
        return unit

    def test_install_again(self):
        for name in UNITS:
            self.folder = self.top / name
            unit = self.on_trial(name)
            plan = writing.plan_install(unit, self.folder, self.file)
            self.assertRegex(plan.notes[0], 'Connecting has ended the trial.*the original starts. With --write it is installed again')
            self.assertEqual(made.program_that_starts(unit.flash)[0], ORIGINAL)    # as the note says
            unit.written.clear()
            writing.carry_out(unit, plan, self.say)
            self.assertEqual([size for _, size in unit.written], [fl.SECTOR], 'the program is there already')
            self.assertEqual(made.program_that_starts(unit.flash)[0], OURS)

    def test_installed_and_not_started_yet(self):
        unit = self.backed_up()
        self.install(unit)
        self.refused('installed already and has not started yet', writing.plan_install, unit, self.folder, self.file)
        self.assertEqual(made.program_that_starts(unit.flash)[0], OURS)

    def test_backup_and_restore_say_it(self):
        unit = self.on_trial('started once')
        self.assertIn('the original starts, even without --write', writing.plan_restore(unit, self.folder).notes[-1])
        self.assertFalse(self.back_up(unit, self.top / 'second'))
        self.assertIn('Your first backup is still the right one', self.said[-1])

    def test_the_warning_comes_before_and_after(self):
        unit = self.backed_up()
        plan = writing.plan_install(unit, self.folder, self.file)
        writing.show(plan, self.say)
        for text in ('\n'.join(self.said), plan.done):
            self.assertRegex(text, 'Leave the cable plugged in.*until.*no longer says "on trial"')


class ConfirmedAlready(UnitCase):
    def test_install_says_so_at_once(self):
        unit = self.backed_up()
        self.install(unit)
        self.assertEqual(unit.written[-1], (fl.OTADATA.at + fl.SECTOR, fl.SECTOR))
        unit.flash[fl.OTADATA.at + fl.SECTOR:fl.OTADATA.at + fl.OTADATA.size] = entry(2, fl.CONFIRMED)
        self.refused('runs on this thermostat already', writing.plan_install, unit, self.folder, self.file)


class WhatABackupContains(UnitCase):
    def test_made_during_a_trial(self):
        unit = self.unit(slot=1, otadata=entry(1) + entry(2, fl.ON_TRIAL), original=small_program(version=OURS), other=original())
        self.assertFalse(self.back_up(unit, self.folder))
        self.assertRegex(writing.plan_restore(unit, self.folder).notes[1], 'made during a trial.*the version before it starts')

    def test_original_ours_and_neither(self):
        unit = self.backed_up()
        self.assertRegex(writing.plan_restore(unit, self.folder).notes[0], rf'^This backup of 20\d\d-.* contains the original program {ORIGINAL}\.$')
        for program, words in ((small_program(version=OURS), f'contains Open Thermostat {OURS}\\.$'), (b'', 'contains a program that this tool does not know\\.$')):
            folder = self.top / str(len(program))
            self.back_up(self.unit(original=program), folder)
            plan = writing.plan_restore(unit, folder)
            self.assertRegex(plan.notes[0], words)
            self.assertEqual(any('not the way back to the original' in note for note in plan.notes), program != b'')
            self.assertNotIn('original', ' '.join(step.what + step.if_cut for step in plan.steps))


class TroubleOnTheComputer(UnitCase):
    def test_disk_full_or_no_right(self):
        unit = self.unit()
        for name, words in (('mkdir', 'cannot be used: No space left'), ('open', 'could not be stored on this computer: No space left.*not complete')):
            place = saved_flash.pathlib.Path if name == 'mkdir' else saved_flash.os
            folder = self.top / name
            with self.subTest(name), mock.patch.object(place, name, side_effect=OSError(28, 'No space left')), self.assertRaisesRegex(Stop, words):
                self.back_up(unit, folder)
        self.refused('holds no complete backup', writing.plan_install, unit, self.top / 'open', self.file)

    def test_no_backup_inside_the_tool(self):
        for folder in (saved_flash.TOOL, saved_flash.TOOL / 'my-backup', saved_flash.TOOL.parent / 'web/..' / saved_flash.TOOL.name / 'my-backup'):
            with self.assertRaisesRegex(Stop, 'inside the folder of this tool'):
                self.back_up(self.unit(), folder)
            self.assertFalse((saved_flash.TOOL / 'my-backup').exists())


class Writing(UnitCase):
    """A flash that does not keep what is written to it."""

    def test_no_entry_without_a_good_program(self):
        for spoiled_at in (fl.SLOTS[1].at + 5000, fl.SLOTS[0].at + 5000, 0x100, fl.BY_NAME['nvs1'].at):    # in ours; then where nothing is written
            self.folder = self.top / hex(spoiled_at)
            unit = self.backed_up()
            plan = writing.plan_install(unit, self.folder, self.file)
            good = unit.write

            def write(at, content, spoiled_at=spoiled_at, good=good, unit=unit):
                good(at, content)
                unit.flash[spoiled_at] ^= 0x10
            unit.write = write
            with self.assertRaisesRegex(Stop, 'The original starts as before'):
                writing.carry_out(unit, plan, self.say)
            self.assertTrue(all(at >= fl.SLOTS[1].at for at, _ in unit.written))
            self.assertNotIn(plan.done, self.said)

    def test_stopped_by_the_user(self):
        unit = self.backed_up()
        plan = writing.plan_install(unit, self.folder, self.file)

        def write(*_):
            raise KeyboardInterrupt
        unit.write = write
        with self.assertRaisesRegex(Stop, r'(?s)Stopped\..*The original starts as before'):
            writing.carry_out(unit, plan, self.say)

    def test_connection_lost(self):
        """The advice to pull out the cable must not come while ours may be running on trial: that would end it."""
        for number, (kind, words) in enumerate(((Lost, 'The original starts as before'), (Stop, 'do not pull out the cable.*Wait 12 minutes'))):
            self.folder = self.top / str(number)
            unit = self.backed_up()
            plan = writing.plan_install(unit, self.folder, self.file)
            good = unit.write

            def write(at, content, lost_at=plan.steps[number].at, good=good):
                good(at, content)
                if at == lost_at:
                    raise Lost('gone')
            unit.write = write
            with self.subTest(number), self.assertRaisesRegex(Stop, words) as caught:
                writing.carry_out(unit, plan, self.say)
            self.assertIs(type(caught.exception), kind)

    def test_time_of_the_trial(self):
        text = (made.TOP / 'core/include/ot3/update/trial.h').read_text()
        start_ms, limit_ms = (int(re.search(rf'{name} = ([\d\']+);', text)[1].replace("'", '')) for name in ('kControlStartMs', 'kLimitMs'))
        self.assertEqual(writing.TRIAL_AT_MOST_MIN * 60_000, start_ms + limit_ms)

    def test_restore_leaves_equal_blocks_alone(self):
        unit = self.backed_up()
        backup = bytes(unit.flash)
        self.install(unit)
        unit.written.clear()
        self.restore(unit)
        self.assertEqual(bytes(unit.flash), backup)
        self.assertTrue(all(at >= fl.OTADATA.at for at, _ in unit.written), 'boot loader written without need')
        self.assertLess(sum(size for _, size in unit.written), 0x50000)

    def test_restore_of_a_larger_flash(self):
        unit = self.backed_up(size=0x1000000)
        unit.flash[0xF00000] = 1
        self.restore(unit)
        self.assertEqual(bytes(unit.flash), (self.folder / 'full-backup-1.bin').read_bytes())


if __name__ == '__main__':
    unittest.main()
