#!/usr/bin/env python3
"""The notices of a release are complete, and a foreign part without an entry stops them.

    python3 -I tests/release/test_notices.py releases/0.9.0        # the folder holds open_thermostat3.map and .elf; takes half a minute
"""
import copy
import pathlib
import sys
import tomllib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / 'tools/release'))
import make_notices as mn

MAP, FILES = mn.read_release(pathlib.Path(sys.argv[1])) if len(sys.argv) == 2 else sys.exit(__doc__)
TABLE = tomllib.loads(mn.TABLE.read_text())
# Recognised only by an entry of their own, inside a library or file that has one already: nothing can notice that the entry is missing.
INSIDE_OTHERS = {'FreeBSD net80211 (in Espressif\'s Wi-Fi library)', 'Mozilla\'s list of certificate authorities', 'Montserrat', 'Font Awesome Free',
                 'pow() of FreeBSD msun', 'Health Icons', 'Feather', 'posix_tz_db'}


class Notices(unittest.TestCase):
    def planted(self, library):
        """The release with one more library in its link map."""
        line = f'\n.flash.text\n .text.planted  0x42000020       0x40 {library}(planted.c.obj)\nCross Reference Table'
        return mn.make(MAP.replace('\nCross Reference Table', line, 1), FILES, TABLE).problems

    def test_complete(self):
        notices = mn.make(MAP, FILES, TABLE)
        self.assertEqual(notices.problems, [])
        text, _ = notices.written()
        for part in notices.parts:
            self.assertIn(f'\n- {part["name"]}', text)
            self.assertTrue(part['licence'] and part['url'].startswith('https://'), part['name'])
        for needed in ('Copyright (c) 2026 DevilRange', 'Copyright (c) 2021 LVGL Kft', 'Jouni Malinen', 'Swedish Institute of Computer Science',
                       'END OF TERMS AND CONDITIONS', 'Mozilla Public License Version 2.0', 'Attribution 4.0 International', 'Runtime Inc, copyright 2015'):
            self.assertIn(needed, text)
        self.assertEqual(text.count('END OF TERMS AND CONDITIONS'), 1)

    def test_unknown_library(self):
        for library in ('esp-idf/planted/libplanted.a', '/somewhere/libplanted.a'):
            self.assertIn(f'library without a part: {library}', self.planted(library))
        self.assertEqual(self.planted('esp-idf/lwip/liblwip.a'), [])

    def test_unknown_source_file(self):
        """A foreign file in a component of ESP-IDF, a file from nowhere, and one that is not there."""
        foreign = '/toolchain/esp-idf-v5.5.7/components/json/cJSON/cJSON.c'
        self.assertIn('Dave Gamble', ' '.join(mn.make(MAP, [*FILES, foreign], TABLE).problems))
        for shown in ('/toolchain/planted/planted.h', '/toolchain/esp-idf-v5.5.7/components/log/planted.c'):
            self.assertTrue(mn.make(MAP, [*FILES, shown], TABLE).problems)

    def test_every_entry_is_needed(self):
        names = {p['name'] for p in TABLE['part']}
        self.assertLessEqual(INSIDE_OTHERS, names)
        for name in names - INSIDE_OTHERS - {'ESP-IDF'}:
            table = copy.deepcopy(TABLE)
            table['part'] = [p for p in table['part'] if p['name'] != name]
            with self.subTest(name):
                self.assertTrue(mn.make(MAP, FILES, table).problems)


if __name__ == '__main__':
    unittest.main(argv=sys.argv[:1])
