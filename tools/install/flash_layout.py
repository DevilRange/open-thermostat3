"""What lies where in the thermostat's flash, and which program its boot loader starts. Works on bytes only.

The formats are ESP-IDF's: gen_esp32part.py, esp_flash_partitions.h, esp_bootloader_desc.h, bootloader_utility.c."""
import hashlib
import struct
import zlib
from typing import NamedTuple

SECTOR = 0x1000
TABLE_AT = 0x8000
START_AREA_BYTES = 0x9000    # boot loader and partition table: everything before the first partition


class Part(NamedTuple):
    name: str
    kind: int
    subtype: int
    at: int
    size: int


# firmware/partitions.csv. Every unit we know of has it, and nothing is installed on another one.
KNOWN_TABLE = (
    Part('nvs', 1, 0x02, 0x9000, 0x5000),
    Part('otadata', 1, 0x00, 0xE000, 0x2000),
    Part('app0', 0, 0x10, 0x10000, 0x3D0000),
    Part('app1', 0, 0x11, 0x3E0000, 0x3D0000),
    Part('nvs1', 1, 0x02, 0x7B0000, 0x40000),
    Part('coredump', 1, 0x03, 0x7F0000, 0x10000),
)
BY_NAME = {part.name: part for part in KNOWN_TABLE}
OTADATA = BY_NAME['otadata']
SLOTS = (BY_NAME['app0'], BY_NAME['app1'])
END_OF_TABLE = KNOWN_TABLE[-1].at + KNOWN_TABLE[-1].size

# States of an entry in "otadata", the list of starts
NEW, ON_TRIAL, CONFIRMED, INVALID, ABORTED = range(5)
UNDEFINED = 0xFFFFFFFF
ERASED = 0xFFFFFFFF


class Entry(NamedTuple):
    sequence: int
    state: int


def parse_table(sector):
    """The partitions in the order of the table, or None if this is no table with a right checksum."""
    parts = []
    for at in range(0, len(sector) - 31, 32):
        entry = sector[at:at + 32]
        if entry[:2] == b'\xeb\xeb':
            return tuple(parts) if entry[16:] == hashlib.md5(sector[:at]).digest() else None
        mark, kind, subtype, start, size, name = struct.unpack('<HBBII16s4x', entry)
        if mark != 0x50AA:
            return None
        parts.append(Part(name.rstrip(b'\0').decode('ascii', 'replace'), kind, subtype, start, size))
    return None


def is_known_table(flash):
    """flash: its beginning is enough."""
    return parse_table(flash[TABLE_AT:TABLE_AT + SECTOR]) == KNOWN_TABLE


def _sum_of(sequence_bytes):
    return zlib.crc32(sequence_bytes, 0xFFFFFFFF) & 0xFFFFFFFF


def entries_in(otadata):
    """For each of the two sectors its entry, or None if it holds none that the boot loader would use."""
    entries = []
    for at in (0, SECTOR):
        sequence, state, checksum = struct.unpack('<I20xII', otadata[at:at + 32])
        is_usable = sequence != ERASED and checksum == _sum_of(otadata[at:at + 4]) and state not in (INVALID, ABORTED)
        entries.append(Entry(sequence, state) if is_usable else None)
    return entries


def place_in_force(otadata):
    """The sector (0 or 1) whose entry the boot loader follows, or None: then it starts the first slot."""
    entries = entries_in(otadata)
    places = [place for place in (0, 1) if entries[place]]
    return max(places, key=lambda place: (entries[place].sequence, -place)) if places else None


def slot_that_starts(otadata):
    place = place_in_force(otadata)
    return 0 if place is None else (entries_in(otadata)[place].sequence - 1) % len(SLOTS)


def state_in_force(otadata):
    place = place_in_force(otadata)
    return None if place is None else entries_in(otadata)[place].state


def trial_entry(otadata):
    """(sector, content) that make the boot loader start the other slot, as "new".

    As ESP-IDF's esp_ota_set_boot_partition(): never the sector of the entry in force, so that this one still counts if the power fails meanwhile."""
    place = place_in_force(otadata)
    if place is None:
        sequence, place = 2, 1    # the first slot runs without an entry
    else:
        sequence = entries_in(otadata)[place].sequence + 1
    if sequence >= ERASED:
        raise ValueError('the list of starts is at its end')
    head = struct.pack('<I', sequence)
    entry = head + b'\xff' * 20 + struct.pack('<II', NEW, _sum_of(head))
    return 1 - place, entry.ljust(SECTOR, b'\xff')


class BootLoader(NamedTuple):
    idf: str      # empty: the file does not say it
    built: str


def describe_boot_loader(flash):
    """Only what the file says about itself. Older boot loaders say nothing."""
    mark, idf, built = struct.unpack('<B7x32s24s16x', flash[0x20:0x20 + 80])
    if flash[:1] != b'\xe9' or mark != 0x50:
        return BootLoader('', '')
    texts = [text.split(b'\0')[0].decode('ascii', 'replace') for text in (idf, built)]
    return BootLoader(*texts) if all(text.isprintable() and text for text in texts) else BootLoader('', '')
