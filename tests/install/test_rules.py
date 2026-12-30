"""The tool and our update page must say the same about every file: both checks look at the same good and damaged ones."""
import hashlib
import pathlib
import random
import shutil
import subprocess
import tempfile
import unittest

import made_flash as made
from made_flash import MAC, OTHER_MAC, ff, number_mark, small_program

THERMOSTAT = ff.Thermostat(0x3D0000, MAC, ff.Revision(3), ff.Revision(0))
FAULTS = ('', 'size', 'stm32', 'packed', 'full', 'notfw', 'chip', 'project', 'nosum', 'cut', 'damaged', 'unit')    # the order of FileFault in firmware_file.h
FILES = 4000


def damaged(chance, file):
    """One to three changes, mostly where the header and the sums are."""
    file = bytearray(file)
    for _ in range(chance.randrange(1, 4)):
        kind = chance.randrange(6)
        at = chance.choice((chance.randrange(32), chance.randrange(300), chance.randrange(len(file)), len(file) - 1 - chance.randrange(64)))
        if kind == 0:
            del file[at:]
        elif kind == 1:
            file += bytes(chance.randrange(1, 5000))
        elif kind == 2:
            file[at:at + 2] = chance.choice((b'\x00\x00', b'\xff\xff', b'\x63\x00', b'\x04\x00'))
        elif at < len(file):
            file[at] ^= 1 << chance.randrange(8)
        if len(file) < 400:
            break
    return bytes(file)


def resealed(file):
    """Right checksums over a changed content, so that the later checks are reached too."""
    fault, end, total = ff._end_of_segments(file) if len(file) > 24 else ('cut', 0, 0)
    return file if fault else made._sealed(file[:end], total)


def revised(file, at, value):
    """With another oldest or newest revision of the chip (15, 17) or of its eFuse block (208, 210)."""
    return resealed(file[:at] + value.to_bytes(2, 'little') + file[at + 2:])


class SameAsThePage(unittest.TestCase):
    @unittest.skipUnless(shutil.which('g++'), 'no compiler')
    def test_same_answers(self):
        vendors = [small_program(ff.VENDORS, number=mark) for mark in (number_mark(MAC), number_mark(OTHER_MAC), b'', number_mark(MAC) * 2, number_mark(MAC)[:-1])]
        good = [small_program(), small_program('something_else'), *vendors]
        stm32 = (0x20001000).to_bytes(4, 'little') + (0x08000199).to_bytes(4, 'little') + bytes(500)
        full = b'\xe9' + bytes(0x7FFF) + b'\xaa\x50' + bytes(100)
        files = [*good, stm32, full, b'', b'\xe9', b'PK' + bytes(400), b'\x1f\x8b' + bytes(400), good[0].ljust(0x3D0000, b'\xff'), good[0].ljust(0x3D0001, b'\xff')]
        files += [revised(good[0], at, value) for at in (15, 17, 208, 210) for value in (0, 1, 3, 4, 99, 0xFFFF)]
        body = good[0][:-33] + bytes([good[0][-33] ^ 1])
        files.append(body + hashlib.sha256(body).digest())    # only the simple checksum is wrong
        chance = random.Random(1)
        while len(files) < FILES:
            file = damaged(chance, chance.choice(good))
            files.append(resealed(file) if chance.random() < 0.5 else file)
        theirs = self.answers_of_the_page(files)
        ours = [(report.fault, report.size if not report.fault else 0) for report in (ff.check(file, THERMOSTAT) for file in files)]
        self.assertEqual({fault for fault, _ in ours}, set(FAULTS), 'a kind of fault that no file has')
        for number, (mine, page) in enumerate(zip(ours, theirs, strict=True)):
            self.assertEqual(mine, page, f'file {number}')

    def answers_of_the_page(self, files):
        with tempfile.TemporaryDirectory() as folder:
            program = pathlib.Path(folder) / 'check_file'
            core = made.TOP / 'core'
            subprocess.run(['g++', '-std=c++20', '-O1', f'-I{core / "include"}', made.TOP / 'tests/install/check_file.cpp',
                            core / 'src/update/firmware_file.cpp', core / 'src/update/sha256.cpp', '-o', program], check=True)
            sent = b''.join(b'%d\n' % len(file) + file for file in files)
            lines = subprocess.run([program], input=sent, stdout=subprocess.PIPE, check=True).stdout.decode().splitlines()
        answers = [(FAULTS[int(fault)], int(size)) for fault, size in (line.split() for line in lines)]
        return [(fault, size if not fault else 0) for fault, size in answers]


if __name__ == '__main__':
    unittest.main()
