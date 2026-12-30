"""Is this file a program for this thermostat? The rules are those of our own update page (F08, section 3; core/src/update/firmware_file.cpp).

tests/install/test_rules.py compares both on thousands of files."""
import hashlib
import struct
from functools import reduce
from operator import xor
from typing import NamedTuple

OURS = 'open_thermostat3'
VENDORS = 'ot-thermostat-ard-idf'

HEADER_BYTES = 24
DESCRIPTION_AT = 32
DESCRIPTION_BYTES = 256
DIGEST_BYTES = 32
BEGINNING_BYTES = DESCRIPTION_AT + DESCRIPTION_BYTES
MAPPED = ((0x3C000000, 0x3E000000), (0x42000000, 0x44000000))    # read through the cache, in pages of 64 KB
NUMBER_BYTES = 6
BEFORE_NUMBER, AFTER_NUMBER = b'\x23\x40\x29', b'\x67\x3f\x24'

TEXTS = {
    'size': 'The file is larger than the place for a program.',
    'stm32': 'This file is for the other chip in the thermostat, the STM32.',
    'packed': 'This file is compressed. Unpack it first.',
    'full': 'This is the full image for an empty device. Take the file whose name ends in -update.bin.',
    'notfw': 'This is not a firmware file.',
    'chip': 'This file is for a different chip.',
    'project': 'This file is for another device ({project}).',
    'nosum': 'This file has no checksum and cannot be verified.',
    'cut': 'The file is incomplete. Download it again.',
    'damaged': 'The file is damaged. Download it again.',
    'unit': "The number of this thermostat is not in this program of the vendor; heating would not start with it.",
}


class Revision(NamedTuple):
    """Burnt into the chip, as major * 100 + minor."""
    value: int
    newest_counts: bool = True    # False: the chip says that newer revisions stay compatible


class Thermostat(NamedTuple):
    """What a file has to fit."""
    slot_bytes: int
    number: bytes    # the chip's own address, first byte first
    chip: Revision
    block: Revision


class Report(NamedTuple):
    fault: str = ''      # a key of TEXTS, or empty
    project: str = ''
    version: str = ''
    built: str = ''
    idf: str = ''
    size: int = 0        # the program itself; the file may be longer
    numbers: tuple = ()  # the numbers of units in a file of the vendor

    @property
    def is_vendors(self):
        return self.project == VENDORS

    @property
    def text(self):
        return TEXTS[self.fault].format(project=self.project) if self.fault else ''


def _text(file, at, size):
    raw = file[at:at + size].split(b'\0')[0]
    return ''.join(chr(byte) if 0x20 <= byte <= 0x7E else '?' for byte in raw)


def _kind_fault(file, slot_bytes):
    if len(file) > slot_bytes:
        return 'size'
    if len(file) >= 8:
        stack, start = struct.unpack_from('<II', file)
        if 0x20000000 <= stack < 0x20040000 and 0x08000000 <= start < 0x08020000 and start % 2:
            return 'stm32'
    if file[:2] in (b'\x1f\x8b', b'PK'):
        return 'packed'
    is_image = file[:1] == b'\xe9'
    if is_image and len(file) >= BEGINNING_BYTES and file[DESCRIPTION_AT:DESCRIPTION_AT + 4] == b'\x32\x54\xcd\xab':
        return ''
    return 'full' if is_image and file[0x8000:0x8002] == b'\xaa\x50' else 'notfw'


def _runs_on(revision, oldest, newest):
    names_newest = newest not in (0, 0xFFFF) and revision.newest_counts
    return revision.value >= oldest and (not names_newest or revision.value <= newest)


def _fits_chip(file, thermostat):
    oldest_chip, newest_chip = struct.unpack_from('<HH', file, 15)
    oldest_block, newest_block = struct.unpack_from('<HH', file, DESCRIPTION_AT + 176)
    return (struct.unpack_from('<H', file, 12)[0] == 9 and _runs_on(thermostat.chip, oldest_chip, newest_chip)
            and _runs_on(thermostat.block, 0 if oldest_block == 0xFFFF else oldest_block, newest_block))


def _end_of_segments(file):
    """(fault, end, exclusive or of all their content): header, segments."""
    segments, end, total = file[1], HEADER_BYTES, 0xEF
    if not 1 <= segments <= 16:
        return 'damaged', 0, 0
    for _ in range(segments):
        if len(file) - end < 8:
            return 'cut', 0, 0
        address, length = struct.unpack_from('<II', file, end)
        end += 8
        is_mapped = any(first <= address < last for first, last in MAPPED)
        if length % 4 or length >= 0x1000000 or (is_mapped and address % 0x10000 != end % 0x10000):
            return 'damaged', 0, 0
        if len(file) - end < length:
            return 'cut', 0, 0
        total ^= _exclusive_or(file[end:end + length])
        end += length
    return '', end, total


def _exclusive_or(content):
    """Of all bytes. Eight at a time, because a program has some megabytes."""
    whole = len(content) // 8 * 8
    wide = reduce(xor, struct.unpack(f'<{whole // 8}Q', content[:whole]), 0)
    return reduce(xor, wide.to_bytes(8, 'little') + content[whole:], 0)


def project_in(beginning):
    """Whose program this is, from its first bytes. Empty if it is none."""
    return '' if _kind_fault(beginning, len(beginning)) else _text(beginning, 80, 32)


def version_in(beginning):
    return _text(beginning, 48, 32)


def build_in(beginning):
    """The checksum of the build. Two builds can have the same version."""
    return beginning[176:208]


def numbers_in(program):
    """The places for the number of a unit in a program of the vendor (F08, section 7)."""
    numbers, at = [], program.find(BEFORE_NUMBER)
    while at >= 0:
        behind = at + len(BEFORE_NUMBER) + NUMBER_BYTES
        if program[behind:behind + len(AFTER_NUMBER)] == AFTER_NUMBER:
            numbers.append(bytes(program[behind - NUMBER_BYTES:behind]))
        at = program.find(BEFORE_NUMBER, at + 1)
    return tuple(numbers)


def check(file, thermostat):
    """All checks in the order of F08; the first that fails counts. What is known about the file is in the report in any case."""
    fault = _kind_fault(file, thermostat.slot_bytes)
    if fault:
        return Report(fault)
    report = Report(project=_text(file, 80, 32), version=_text(file, 48, 32), idf=_text(file, 144, 32),
                    built=f'{_text(file, 128, 16)} {_text(file, 112, 16)}'.strip())
    if not _fits_chip(file, thermostat):
        return report._replace(fault='chip')
    if report.project not in (OURS, VENDORS):
        return report._replace(fault='project')
    if file[23] != 1:
        return report._replace(fault='nosum')
    fault, end, total = _end_of_segments(file)
    digest_at = (end // 16 + 1) * 16
    if not fault and len(file) < digest_at + DIGEST_BYTES:
        fault = 'cut'
    if fault:
        return report._replace(fault=fault)
    if file[digest_at - 1] != total or file[digest_at:digest_at + DIGEST_BYTES] != hashlib.sha256(file[:digest_at]).digest():
        return report._replace(fault='damaged')
    report = report._replace(size=digest_at + DIGEST_BYTES)
    if not report.is_vendors:
        return report
    report = report._replace(numbers=numbers_in(file[:digest_at + 11]))    # one that begins before the SHA-256
    has_own = report.numbers == (thermostat.number,) and any(thermostat.number)
    return report if has_own else report._replace(fault='unit')
