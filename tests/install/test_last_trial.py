"""What the tool says about the last trial. our_notes.txt holds the records as our own firmware writes them (tests/update/cases/installer_notes_test.cpp)."""
import pathlib
import random
import re
import unittest
import zlib
from unittest import mock

import made_flash as made    # before the parts of the tool: it says where they lie
import last_trial
from made_flash import entry, fl, small_program
from unit_case import OURS, UnitCase
from words import Stop

NOTES = pathlib.Path(__file__).with_name('our_notes.txt')
PAGE_WORDS = made.TOP / 'firmware/web/js/texts-update.js'
AREA = fl.BY_NAME['nvs1']
CRASHES = fl.BY_NAME['coredump']
NOTED = small_program(version='1.0.0-test', filling=0xB1)    # the build in the notes
NEXT = small_program(version='1.0.0-test', filling=0xB2)    # another build of the same version
RETURNED = last_trial.RETURNED


def noted():
    """{(outcome, reason, starts): what then lies in the storage area}"""
    areas = {}
    for line in NOTES.read_text().splitlines():
        first, *rest = line.split()
        if first == 'end':
            area = areas[tuple(map(int, rest))] = bytearray(b'\xff' * last_trial.AREA_BYTES)
        else:
            area[int(first, 16):int(first, 16) + 32] = bytes.fromhex(rest[0])
    return {end: bytes(area) for end, area in areas.items()}


def resealed(area, change):
    """The newest record with another content, and with right checksums."""
    old, _ = last_trial.stored(area)
    new = change(old)
    return with_entry(area.replace(old, new), area.index(old) - 32, 28, last_trial._sum_of(new).to_bytes(4, 'little'))


def with_entry(area, at, place, content):
    """The entry at this place of the area with other bytes in it, and with a right checksum."""
    raw = bytearray(area[at:at + 32])
    raw[place:place + len(content)] = content
    raw[4:8] = last_trial._sum_of(raw[:4] + raw[8:]).to_bytes(4, 'little')
    return area[:at] + bytes(raw) + area[at + 32:]


class LastTrial(UnitCase):
    def after(self, area=b'', state=fl.ABORTED, ours=NOTED, crash=b''):
        """The original runs again after a trial of ours. ours: the program in the other slot."""
        unit = self.unit(otadata=entry(1) + entry(2, state), other=ours)
        for part, content in ((AREA, area), (CRASHES, crash or b'\xff' * 16)):
            unit.flash[part.at:part.at + len(content)] = content
        return unit

    def told(self, unit):
        """Everything that is said; nothing may be written to the thermostat."""
        self.said, before = [], bytes(unit.flash)
        last_trial.tell(unit, self.folder, self.say)
        self.assertEqual((bytes(unit.flash), unit.written), (before, []))
        return '\n'.join(self.said)

    def test_every_end(self):
        words = {
            (0, 0, 0): 'was chosen after 3.0.0, but noted no start: it has not started yet, or stopped', (0, 0, 1): 'started once and was never confirmed: it crashed or lost power',
            (0, 0, 3): 'started at least 3 times and was never confirmed', (1, 0, 1): 'passed its trial, but the power was gone before the boot loader knew it',
            (2, 1, 3): r'did not stay: it crashed or lost power during the trial\. It had started at least 3 times', (2, 2, 1): 'did not stay: no contact with the STM32',
            (2, 3, 1): 'did not stay: no Wi-Fi', (2, 4, 1): 'did not stay: its web page did not answer', (2, 5, 1): 'did not stay: its settings could not be read',
            (2, 6, 0): r'did not stay: it restarted again and again\.$', (2, 6, 1): r'did not stay: it restarted again and again\.$', (2, 7, 1): 'did not stay: somebody ended the trial',
            (3, 3, 1): 'did not pass its trial: no Wi-Fi. It stayed', (3, 6, 1): 'restarted again and again. It stayed',
        }
        areas = noted()
        self.assertEqual(set(areas), set(words))
        self.assertEqual({reason for outcome, reason, _ in areas if outcome == RETURNED}, set(range(1, len(last_trial.WHY))))
        for end, area in areas.items():
            with self.subTest(end):
                self.assertRegex(self.told(self.after(area)), f'Last trial of Open Thermostat: Version 1.0.0-test {words[end]}')

    def test_words_of_our_page(self):
        text = PAGE_WORDS.read_text()
        said = re.findall(r"(\w+): '([^']+)'", text[text.index('const REASONS'):].split('};')[0])
        self.assertEqual([words for _, words in said], list(last_trial.WHY[1:7]))

    def test_still_on_trial(self):
        unit = self.after(noted()[0, 0, 1], state=fl.ON_TRIAL)
        self.assertRegex(self.told(unit), '1.0.0-test was on trial until now. Connecting this tool has ended the trial')
        self.assertIn('1.0.0-test was on trial until now, but has noted nothing yet', self.told(self.after(state=fl.ON_TRIAL)))
        for area in (b'', noted()[0, 0, 1]):    # a boot loader without trials
            self.assertIn('the one of version 1.0.0-test is not over yet', self.told(self.after(area, state=fl.NEW)))

    def test_stopped_before_it_could_note_anything(self):
        self.assertRegex(self.told(self.after()), 'Version 1.0.0-test seems to have started and not stayed, but noted nothing.*not finished.$')

    def test_note_of_an_earlier_trial(self):
        """A version that crashes at its very beginning leaves the note of the one before."""
        area = noted()[2, 3, 1]
        self.assertRegex(self.told(self.after(area, ours=NEXT)), 'seems to have started.*The change of version before: Version 1.0.0-test did not stay: no Wi-Fi')
        self.assertRegex(self.told(self.after(area, ours=NEXT, state=fl.ON_TRIAL)), 'was on trial until now, but has noted nothing yet.*before: Version 1.0.0-test did not stay')
        back = resealed(noted()[0, 0, 0], lambda old: old[:1] + b'1.0.0'.ljust(32, b'\0') + b'3.0.0'.ljust(32, b'\0') + b'\x21' * 32 + old[97:])
        self.assertRegex(self.told(self.after(back, ours=NEXT)), 'seems to have started.*before: Version 3.0.0 was chosen after 1.0.0: the way back to the original.$')
        self.assertRegex(self.told(self.after(back, ours=NEXT, state=fl.CONFIRMED)), 'Thermostat: Version 3.0.0 was chosen after 1.0.0: the way back to the original.$')

    def test_written_but_never_started(self):
        for older in (entry(1, fl.ABORTED), entry(1, fl.NEW), entry(2, fl.NEW)):    # about the slot of the original, or not in force any more
            self.assertIn('none is noted', self.told(self.unit(otadata=entry(3) + older, other=small_program(version=OURS))))
        self.assertIn('none is noted', self.told(self.unit(otadata=entry(4) + entry(2, fl.ABORTED), other=small_program(version=OURS))))    # tried again since

    def test_nothing_to_tell(self):
        for unit in (self.unit('never updated'), self.unit('an update failed'), self.after(ours=b'', crash=b'of the original')):
            self.assertEqual(self.told(unit), 'Last trial of Open Thermostat: none is noted in this thermostat.')
        self.assertIn('divided in another way', self.told(self.unit(parts=made.table(fl.KNOWN_TABLE[:-1]))))
        self.assertFalse(self.folder.exists())

    def test_of_another_version(self):
        area = noted()[2, 3, 1]
        for change in (lambda old: b'\x02' + old[1:], lambda old: old[:99] + b'\x63' + old[100:], lambda old: old[:33] + b'\x07' + old[34:]):
            self.assertIn('its note cannot be read', self.told(self.after(resealed(area, change))))
        self.assertRegex(self.told(self.after(resealed(area, lambda old: old))), r'no Wi-Fi\. It had started once\.$')

    def test_name_space_of_another_part(self):
        area = noted()[2, 3, 1]
        self.assertIn('noted nothing', self.told(self.after(with_entry(area, 64, 8, b'ot3-another'))))

    def test_damaged(self):
        """Whatever is damaged: never another reason, never an error."""
        area = noted()[2, 3, 1]
        right, _ = last_trial.stored(area)
        chance = random.Random(3)
        used = len(area.rstrip(b'\xff'))
        for bit in range(used * 8):
            damaged = bytearray(area)
            damaged[bit // 8] ^= 1 << bit % 8
            content, is_damaged = last_trial.stored(bytes(damaged))
            self.assertTrue(content in (right, None) or 32 <= bit // 8 < 64, f'bit {bit}')    # the marks have no checksum: an older record can come back
            self.assertTrue(content or is_damaged or 32 <= bit // 8 < 64, f'bit {bit}')
        for size in range(2000):
            spoiled = bytearray(area)
            for _ in range(chance.choice((1, 5, 200))):
                at = chance.randrange(used + 40)
                spoiled[at:at + 4] = chance.randbytes(4)
            last_trial.stored(bytes(spoiled))
            last_trial.stored(chance.randbytes(size))
        self.assertIn('its note cannot be read', self.told(self.after(chance.randbytes(last_trial.AREA_BYTES))))

    def test_newest_of_two_records(self):
        """A cut of the power can leave the old one beside the new one; and the newer page counts, wherever it lies."""
        older, newer = (noted()[end][:fl.SECTOR] for end in ((2, 2, 1), (2, 3, 1)))
        begin = newer[:4] + (7).to_bytes(4, 'little') + newer[8:28]
        newer = begin + zlib.crc32(begin[4:], 0xFFFFFFFF).to_bytes(4, 'little') + newer[32:]
        for area in (older + newer, newer + older):
            self.assertRegex(self.told(self.after(area.ljust(last_trial.AREA_BYTES, b'\xff'))), r'no Wi-Fi\. It had started once\.$')
        spoiled = newer[:5] + b'\x01' + newer[6:]
        self.assertRegex(self.told(self.after((older + spoiled).ljust(last_trial.AREA_BYTES, b'\xff'))), 'no contact with the STM32.*Part of its storage is damaged')

    def test_kept_beside_the_backup(self):
        self.backed_up()
        before = {path.name for path in self.folder.iterdir()}
        unit = self.after(noted()[2, 2, 1], crash=b'\x10\x20 a crash')
        text = self.told(unit)
        self.assertRegex(text, 'report of a crash.*can contain passwords.*never send it to anybody')
        kept = sorted(path for path in self.folder.iterdir() if path.name not in before)
        self.assertEqual([re.sub('-[0-9a-f]{8}', '', path.name) for path in kept], ['crash-report.bin', 'last-trial.txt'])
        self.assertEqual(kept[0].read_bytes(), bytes(unit.flash[CRASHES.at:CRASHES.at + CRASHES.size]))
        self.assertIn('no contact with the STM32', kept[1].read_text())
        self.assertNotRegex(self.told(unit), '(?i)kept')    # once is enough
        self.assertEqual(len(self.told(self.after(noted()[2, 3, 1])).split('Kept')), 2)
        self.assertNotIn('report of a crash', '\n'.join(self.said))

    def test_disk_that_keeps_nothing(self):
        self.backed_up()
        with mock.patch.object(last_trial.saved_flash, 'store', mock.Mock(side_effect=Stop('full'))):
            self.assertRegex(self.told(self.after(noted()[2, 3, 1])), '(?s)no Wi-Fi.*could not be kept')


if __name__ == '__main__':
    unittest.main()
