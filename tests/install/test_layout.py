"""The list of starts, the partition table and what a boot loader says about itself."""
import unittest

import made_flash as made
from made_flash import BLANK, entry, fl

TORN = entry(9)[:16].ljust(fl.SECTOR, b'\xff')


class ListOfStarts(unittest.TestCase):
    def test_slot(self):
        for name, content, slot, place in (
                ('blank', BLANK + BLANK, 0, None), ('first start', entry(1) + BLANK, 0, 0), ('one update', entry(1) + entry(2), 1, 1),
                ('two updates', entry(3) + entry(2), 0, 0), ('trial failed', entry(1) + entry(2, fl.ABORTED), 0, 0),
                ('given up', entry(3, fl.INVALID) + entry(2), 1, 1), ('torn', entry(2) + TORN, 1, 0), ('both failed', entry(4, fl.ABORTED) + entry(3, fl.INVALID), 0, None),
                ('state never written', entry(2, fl.UNDEFINED) + entry(1), 1, 0), ('new', entry(1) + entry(2, fl.NEW), 1, 1),
                ('wrong checksum', entry(1) + b'\x08' + entry(2)[1:], 0, 0), ('equal', entry(2) + entry(2), 1, 0)):
            with self.subTest(name):
                self.assertEqual((fl.slot_that_starts(content), fl.place_in_force(content)), (slot, place))

    def test_trial_entry_names_the_other_slot_and_spares_the_entry_in_force(self):
        for content in (BLANK + BLANK, entry(1) + BLANK, entry(1) + entry(2), entry(3) + entry(2), entry(3) + entry(4, fl.ABORTED), entry(3, fl.INVALID) + entry(2),
                        entry(4, fl.ABORTED) + BLANK, entry(7) + TORN, TORN + entry(8)):
            place, sector = fl.trial_entry(content)
            after = content[:fl.SECTOR] + sector if place else sector + content[fl.SECTOR:]
            self.assertEqual(fl.slot_that_starts(after), 1 - fl.slot_that_starts(content))
            self.assertEqual((fl.state_in_force(after), len(sector)), (fl.NEW, fl.SECTOR))
            self.assertNotEqual(place, fl.place_in_force(content))

    def test_list_at_its_end(self):
        with self.assertRaises(ValueError):
            fl.trial_entry(entry(0xFFFFFFFE) + BLANK)


class Table(unittest.TestCase):
    def test_known(self):
        self.assertTrue(fl.is_known_table(made.whole_flash(b'')))
        text = (made.TOP / 'firmware/partitions.csv').read_text()
        rows = [[cell.strip() for cell in line.split(',')] for line in text.splitlines() if line and not line.startswith('#')]
        self.assertEqual([(row[0], int(row[3], 0), int(row[4], 0)) for row in rows], [(part.name, part.at, part.size) for part in fl.KNOWN_TABLE])

    def test_unknown(self):
        good = made.table()
        moved = fl.KNOWN_TABLE[:4] + (fl.KNOWN_TABLE[4]._replace(size=0x30000),) + fl.KNOWN_TABLE[5:]
        for name, content in (('moved', made.table(moved)),
                              ('one less', made.table(fl.KNOWN_TABLE[:5])), ('blank', BLANK), ('zeros', bytes(fl.SECTOR)),
                              ('changed bit', good[:9] + bytes([good[9] ^ 1]) + good[10:]), ('wrong checksum', good[:208] + bytes([good[208] ^ 1]) + good[209:]), ('no checksum', good[:192] + b'\xff' * (fl.SECTOR - 192)), ('cut', good[:200])):
            with self.subTest(name):
                self.assertFalse(fl.is_known_table(b'\xff' * fl.TABLE_AT + content))


class BootLoader(unittest.TestCase):
    def test_says_only_what_is_there(self):
        self.assertEqual(fl.describe_boot_loader(made.boot_loader()), ('v5.5.5', 'Aug 23 2026 16:32:26'))
        self.assertEqual(fl.describe_boot_loader(made.boot_loader(idf='')), ('', ''))
        self.assertEqual(fl.describe_boot_loader(b'\xff' * 0x8000), ('', ''))
        self.assertEqual(fl.describe_boot_loader(made.boot_loader(idf='\x07\x08')), ('', ''))


if __name__ == '__main__':
    unittest.main()
