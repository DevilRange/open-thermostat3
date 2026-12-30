"""Reads and prepares the storage of the settings in the flash file of the emulator, while no unit runs. The form is that of ESP-IDF (nvs_page.hpp): pages of
4096 bytes with a header, two bits for the state of each of the 126 entries, and entries of 32 bytes."""
import os
import re
import struct
import zlib
from pathlib import Path

FIRMWARE = Path(__file__).resolve().parents[3] / 'firmware'
FLASH = FIRMWARE / 'build' / os.environ.get('OT3_VARIANT', 'emulator') / 'emulated_flash.bin'
PAGE, ENTRY, ENTRIES, FIRST = 4096, 32, 126, 64
ACTIVE, FULL, VERSION = 0xFFFFFFFE, 0xFFFFFFFC, 0xFE
WRITTEN, EMPTY = 2, 3   # 0: erased
U8, U32 = 0x01, 0x04
FOREIGN = 200   # a namespace that the program does not have


def place():
    """Offset and size of the partition "nvs"."""
    return (int(number, 16) for number in re.search(r'^nvs,.*?(0x\w+),\s*(0x\w+)', (FIRMWARE / 'partitions.csv').read_text(), re.MULTILINE).groups())


def header(state, number):
    content = struct.pack('<IB', number, VERSION) + b'\xff' * 19
    return struct.pack('<I', state) + content + struct.pack('<I', zlib.crc32(content, 0xFFFFFFFF))


class Storage:
    def __init__(self):
        self.offset, size = place()
        with FLASH.open('rb') as file:
            file.seek(self.offset)
            content = file.read(size)
        self.pages = [bytearray(content[at:at + PAGE]) for at in range(0, size, PAGE)]

    def save(self):
        with FLASH.open('r+b') as file:
            file.seek(self.offset)
            file.write(b''.join(self.pages))

    def entries(self):
        """Page, place in it, namespace, type, key and value of every entry that counts."""
        for page in self.pages:
            index = 0
            while page[0:4] != b'\xff' * 4 and index < ENTRIES:
                at = FIRST + index * ENTRY
                if state(page, index) != WRITTEN:
                    index += 1
                    continue
                yield page, index, page[at], page[at + 1], bytes(page[at + 8:at + 24]).split(b'\0')[0].decode(), bytes(page[at + 24:at + 32])
                index += max(1, page[at + 2])

    def find(self, namespace, key=None):
        """The entry of a number, without a key of any one in this namespace. None if there is none."""
        everything = list(self.entries())
        number = next((value[0] for _, _, owner, _, name, value in everything if owner == 0 and name == namespace), None)
        return next(((page, index, value) for page, index, owner, _, name, value in everything if owner == number and key in (None, name)), None)


def state(page, index):
    return page[32 + index // 4] >> index % 4 * 2 & 3


def set_state(page, index, value):
    page[32 + index // 4] = page[32 + index // 4] & ~(3 << index % 4 * 2) | value << index % 4 * 2


def page_to_clear(number):
    """A full page of which only one entry still counts: the storage copies this one and erases the rest."""
    page = bytearray(header(FULL, number).ljust(PAGE, b'\xff'))
    for index in range(ENTRIES):
        set_state(page, index, WRITTEN if index == 0 else 0)
    key, value = f'left{number}'.encode().ljust(16, b'\0'), b'\1'.ljust(8, b'\xff')
    begin = struct.pack('<BBBB', FOREIGN, U8, 1, 0xFF)
    page[FIRST:FIRST + ENTRY] = begin + struct.pack('<I', zlib.crc32(begin + key + value, 0xFFFFFFFF)) + key + value
    return page
