"""Programs and whole flashes for the tests. Nothing of the vendor's is in them: what stands for the original is small and made up here, or a build of ours
under the original's name (in the emulator)."""
import hashlib
import pathlib
import struct
import sys
import zlib

TOP = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(TOP / 'tools/install'))

import firmware_file as ff    # noqa: E402
import flash_layout as fl    # noqa: E402

FLASH_BYTES = 0x800000
MAC = bytes.fromhex('102030405060')
OTHER_MAC = bytes.fromhex('102030405061')
NUMBER_AT = 232    # in the unused end of a program's description


def number_mark(number):
    return ff.BEFORE_NUMBER + number + ff.AFTER_NUMBER


def _sealed(body, segments_xor):
    """With both checksums of ESP-IDF at the end."""
    body = bytes(body).ljust(len(body) // 16 * 16 + 15, b'\0') + bytes([segments_xor])
    return body + hashlib.sha256(body).digest()


def small_program(project=ff.OURS, version='1.0.0', number=b'', code_bytes=70000, filling=0x5A, idf='v5.5.5'):
    """Everything that a file must have, but no program. number: one or more marks as number_mark() makes them."""
    description = struct.pack('<I12x32s32s16s16s32s32sHH', 0xABCD5432, version.encode(), project.encode(), b'18:20:05', b'Dec 29 2026', idf.encode(),
                              bytes([filling]) * 32, 0, 199).ljust(256, b'\0')
    image = bytearray(struct.pack('<BBBBI4x', 0xE9, 2, 2, 0x3F, 0x40374000) + struct.pack('<HBHH4xB', 9, 0, 0, 99, 1))
    total = 0xEF
    code = bytes([filling]) * 100 + number + bytes([filling, 0x11, 0x77, 0x01] * (code_bytes // 4))
    for address, content in ((0x3C000000, description), (0x42000000, code + b'\0' * (-len(code) % 4))):
        image += struct.pack('<II', address + (len(image) + 8) % 0x10000, len(content)) + content
        total ^= ff._exclusive_or(content)
    return _sealed(image, total)


def renamed(image, project, version, number=b''):
    """A real build under another name, as if it had been built that way; it still runs."""
    changed = bytearray(image[:-32])
    for at, content in ((48, version.encode().ljust(32, b'\0')), (80, project.encode().ljust(32, b'\0')),
                        (176, hashlib.sha256(version.encode()).digest()), (NUMBER_AT, number)):
        for place, byte in enumerate(content, at):
            changed[-1] ^= changed[place] ^ byte
            changed[place] = byte
    return bytes(changed) + hashlib.sha256(changed).digest()


def table(parts=fl.KNOWN_TABLE):
    content = b''.join(struct.pack('<HBBII16s4x', 0x50AA, part.kind, part.subtype, part.at, part.size, part.name.encode()) for part in parts)
    return (content + b'\xeb\xeb' + b'\xff' * 14 + hashlib.md5(content).digest()).ljust(fl.SECTOR, b'\xff')


def entry(sequence, state=fl.CONFIRMED):
    head = struct.pack('<I', sequence)
    return (head + b'\xff' * 20 + struct.pack('<II', state, zlib.crc32(head, 0xFFFFFFFF) & 0xFFFFFFFF)).ljust(fl.SECTOR, b'\xff')


BLANK = b'\xff' * fl.SECTOR


def boot_loader(idf='v5.5.5', built='Aug 23 2026 16:32:26'):
    described = struct.pack('<B7x32s24s16x', 0x50, idf.encode(), built.encode()) if idf else b'\x12' * 80
    return b'\xe9' + b'\x02' * 31 + described + b'\x33' * 20000


def whole_flash(original, slot=0, otadata=None, other=b'', loader=None, parts=None, size=FLASH_BYTES):
    """The flash of a unit whose original program runs in `slot`."""
    flash = bytearray(b'\xff' * size)
    settings = b''.join(hashlib.sha256(bytes([number % 256, number // 256])).digest() for number in range(640))
    contents = ((0, loader or boot_loader()), (fl.TABLE_AT, parts or table()), (fl.BY_NAME['nvs'].at, settings),
                (fl.OTADATA.at, otadata or (entry(1) + BLANK if slot == 0 else entry(1) + entry(2))),
                (fl.SLOTS[slot].at, original), (fl.SLOTS[1 - slot].at, other), (fl.BY_NAME['coredump'].at, b'a crash long ago'))
    for at, content in contents:
        flash[at:at + len(content)] = content
    return bytes(flash)


def program_that_starts(flash, knows_trials=True):
    """(version, flash afterwards) as the boot loader of ESP-IDF decides (bootloader_utility.c); version is None if nothing starts.

    The emulator shows the same choice with the real one (`first_install.py check`, tests/install/emulator/run.py)."""
    flash = bytearray(flash)
    otadata = fl.OTADATA
    if knows_trials:
        for at in (otadata.at, otadata.at + fl.SECTOR):
            if flash[at + 24:at + 28] == struct.pack('<I', fl.ON_TRIAL):
                flash[at + 24:at + 28] = struct.pack('<I', fl.ABORTED)
    lists = bytes(flash[otadata.at:otadata.at + otadata.size])
    first, place = fl.slot_that_starts(lists), fl.place_in_force(lists)
    if knows_trials and fl.state_in_force(lists) == fl.NEW:
        at = otadata.at + place * fl.SECTOR + 24
        flash[at:at + 4] = struct.pack('<I', fl.ON_TRIAL)
    for slot in (first, 1 - first):
        part = fl.SLOTS[slot]
        report = ff.check(bytes(flash[part.at:part.at + part.size]), ff.Thermostat(part.size, MAC, ff.Revision(3), ff.Revision(0)))
        if report.fault in ('', 'unit'):
            return report.version, bytes(flash)
    return None, bytes(flash)


def after_our_update(flash, newer):
    """After the first update of ours from a file: the original is gone, ours in both slots, the newer one runs."""
    flash = bytearray(flash)
    otadata = fl.OTADATA
    lists = bytes(flash[otadata.at:otadata.at + otadata.size])
    in_use, place = fl.slot_that_starts(lists), fl.place_in_force(lists)
    sequence = fl.entries_in(lists)[place].sequence
    slot = fl.SLOTS[1 - in_use]
    flash[slot.at:slot.at + len(newer)] = newer
    for at, content in ((place, entry(sequence)), (1 - place, entry(sequence + 1))):
        flash[otadata.at + at * fl.SECTOR:otadata.at + (at + 1) * fl.SECTOR] = content
    return bytes(flash)
