#!/usr/bin/env python3
"""Reads the raw content of an NVS area of ESP-IDF (format version 2), without its library: python3 -I tools/hw/nvs_area.py FILE

FILE is one area of 20 KB, two of them (`nvs`, `nvs1`), or the whole flash of 8 MB."""
import collections
import sys
import zlib

PAGE, ENTRY, ENTRIES = 4096, 32, 126
AREA_SIZE = 0x5000
FLASH_SIZE = 0x800000
PLACES = {'nvs': slice(0x9000, 0xE000), 'nvs1': slice(0x7B0000, 0x7B5000)}  # in the whole flash; of nvs1 the part that ours uses (F11, B2)
NUMBERS = {0x01: ('u8', 1), 0x11: ('i8', 1), 0x02: ('u16', 2), 0x12: ('i16', 2), 0x04: ('u32', 4), 0x14: ('i32', 4),
           0x08: ('u64', 8), 0x18: ('i64', 8)}
TEXT, OLD_BLOB, BLOB_DATA, BLOB_INDEX = 0x21, 0x41, 0x42, 0x48
STATES = {0xFFFFFFFF: 'empty', 0xFFFFFFFE: 'active', 0xFFFFFFFC: 'full', 0xFFFFFFF8: 'freeing', 0: 'corrupt'}
WRITTEN, ERASED = 2, 0
Entry = collections.namedtuple('Entry', 'space key kind content page')


def read_area(area):
    """(entries, problems, {'pages': states, 'used', 'erased', 'free'}). A key that is stored twice is there twice."""
    found, problems, names, parts, indexes = [], [], {}, collections.defaultdict(dict), []
    count = collections.Counter()
    states = []
    for number in range(len(area) // PAGE):
        page = area[number * PAGE:(number + 1) * PAGE]
        state = STATES.get(int.from_bytes(page[:4], 'little'), 'unknown')
        states.append(state)
        if state in ('empty', 'corrupt', 'unknown'):
            count['free'] += ENTRIES
            if state != 'empty':
                problems.append(f'page {number} is {state}')
            continue
        if zlib.crc32(page[4:28], 0xFFFFFFFF) != int.from_bytes(page[28:32], 'little') or page[8] != 0xFE:
            problems.append(f'page {number}: header is wrong, version {page[8]:#x}')
        bits = int.from_bytes(page[32:64], 'little')
        at = 0
        while at < ENTRIES:
            mark = bits >> 2 * at & 3
            if mark != WRITTEN:
                count['erased' if mark == ERASED else 'free'] += 1
                at += 1
                continue
            entry = page[64 + at * ENTRY:64 + (at + 1) * ENTRY]
            space, kind, span, chunk = entry[:4]
            if zlib.crc32(entry[:4] + entry[8:], 0xFFFFFFFF) != int.from_bytes(entry[4:8], 'little'):
                problems.append(f'page {number}, entry {at}: checksum is wrong')
            key = entry[8:24].split(b'\0')[0].decode('latin1')
            size = int.from_bytes(entry[24:26], 'little')
            body = page[64 + (at + 1) * ENTRY:64 + (at + 1) * ENTRY + size]
            if kind in NUMBERS and space == 0:
                names[entry[24]] = key
            elif kind in NUMBERS:
                name, length = NUMBERS[kind]
                found.append((space, key, name, entry[24:24 + length], number))
            elif kind == TEXT:
                found.append((space, key, 'str', body, number))
            elif kind == OLD_BLOB:
                found.append((space, key, 'blob (old form)', body, number))
            elif kind == BLOB_DATA:
                parts[space, key][chunk] = body
            elif kind == BLOB_INDEX:
                indexes.append((space, key, int.from_bytes(entry[24:28], 'little'), entry[28], entry[29], number))
            else:
                problems.append(f'page {number}, entry {at}: unknown type {kind:#x}')
            count['used'] += span
            at += max(span, 1)
    for space, key, size, pieces, first, number in indexes:
        content = b''.join(parts[space, key].get(first + i, b'') for i in range(pieces))
        if len(content) != size:
            problems.append(f'{names.get(space, space)}/{key}: {len(content)} of {size} bytes')
        found.append((space, key, 'blob', content, number))
    entries = [Entry(names.get(space, f'name space {space}'), *rest) for space, *rest in found]
    for (space, key), n in collections.Counter((e.space, e.key) for e in entries).items():
        if n > 1:
            problems.append(f'{space}/{key} is stored {n} times')
    return entries, problems, {'pages': states, **{k: count[k] for k in ('used', 'erased', 'free')}}


def by_name(entries):
    return {(e.space, e.key): (e.kind, e.content) for e in entries}


def main():
    with open(sys.argv[1], 'rb') as file:
        data = file.read()
    if len(data) == FLASH_SIZE:
        areas = {name: data[place] for name, place in PLACES.items()}
    else:
        areas = {'nvs': data[:AREA_SIZE], 'nvs1': data[AREA_SIZE:]}
    for name, area in areas.items():
        if not area.strip(b'\xff'):
            print(name, 'is blank')
            continue
        content, faults, use = read_area(area)
        for line in sorted(content):
            print(f'{line.space:16}{line.key:16}{line.kind:6}{line.content.hex()[:100]}')
        print(name, use, *faults, sep='\n')


if __name__ == '__main__':
    main()
