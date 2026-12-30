#!/usr/bin/env python3
"""Size of a build against the original and the limits of docs/resource-budget.md. Usage: size_report.py BUILD_FOLDER/PROGRAM.elf

Reads the program file and the sections of the ELF file. Exit code 1 if a limit is broken,
or if a test build is where it does not belong: its mark must be in the program of the folder hanging-display and in no other.
The program must not name the home folder of whoever has built it either (the ELF file does, so it is nothing to publish).
Memory of our tasks, queues, locks and buffers is reserved at build time (coding standard), the original takes it from the heap at the start.
So it is printed as a line of its own and left out of the comparison; everything of this kind lives in the namespace ot3::reserved."""
import os
import pathlib
import re
import subprocess
import sys

TEST_MARK = b'TEST BUILD'   # in every image that is only for the bench (hang_for_test.cpp)
SLOT_BYTES = 0x3D0000
PROGRAM_LIMIT = SLOT_BYTES * 85 // 100
PSRAM_LIMIT = 7 * 1024 * 1024    # of 8 MB; the rest is for the picture (460,800 bytes) and everything else that is taken while running
ORIGINAL = {'program': 2353248, 'iram': 104236, 'data': 24400, 'bss': 25824}
# Decision of 2026-12-30 for the house build only (docs/resource-budget.md): ESP-IDF 5.5.7 itself needs about 1,000 bytes more here, and no placement of
# Espressif's is overridden to win them back. The original's figure contains the heap guarding of the option below, about 900 bytes; without it the original's limit counts.
HOUSE_IRAM_LIMIT = 106000
HEAP_GUARDING = 'CONFIG_HEAP_POISONING_LIGHT=y'
SECTIONS = {
    'iram': ('.iram0.vectors', '.iram0.text', '.iram0.text_end', '.iram0.data', '.iram0.bss'),
    'data': ('.dram0.data',),
    'bss': ('.dram0.bss', '.noinit'),
    'psram': ('.ext_ram.bss', '.ext_ram.noinit'),
}
RESERVED = re.compile(r'\bot3::reserved::')
# At every start the vendor's boot loader, which stays on the unit, writes these 16 bytes (option BOOTLOADER_SKIP_VALIDATE_IN_DEEP_SLEEP).
BOOTLOADER_BYTES = range(0x600FFFF0, 0x60100000)
INTERNAL_DATA = range(0x3FC80000, 0x3FD00000)   # PSRAM has other addresses


def run(*command):
    return subprocess.run(command, check=True, capture_output=True, text=True).stdout


def section_sizes(elf):
    rows = re.findall(r'^(\.\S+)\s+(\d+)\s+(\d+)', run('xtensa-esp32s3-elf-size', '-A', elf), re.M)
    return {name: int(size) for name, size, _ in rows}


def reserved_symbols(elf):
    """Own static memory in internal RAM, largest first: [(bytes, name)]."""
    rows = re.findall(r'^([0-9a-f]+) ([0-9a-f]+) [bBdD] (.+)$', run('xtensa-esp32s3-elf-nm', '-C', '-S', elf), re.M)
    return sorted(((int(size, 16), name) for address, size, name in rows if RESERVED.search(name) and int(address, 16) in INTERNAL_DATA), reverse=True)


def iram_limit(sdkconfig):
    is_house = os.environ.get('OT3_IDF') == '5.5.7' and HEAP_GUARDING in sdkconfig.read_text().splitlines()
    return HOUSE_IRAM_LIMIT if is_house else ORIGINAL['iram']


def names_in_bootloader_bytes(elf):
    rows = re.findall(r'^([0-9a-f]+) ([0-9a-f]+) \S (.+)$', run('xtensa-esp32s3-elf-nm', '-C', '-S', elf), re.M)
    return [name for address, size, name in rows if int(address, 16) < BOOTLOADER_BYTES.stop and int(address, 16) + int(size, 16) > BOOTLOADER_BYTES.start
            and not name.startswith('s_bootloader_retain_mem')]   # ESP-IDF's own name for what the boot loader writes there


def main():
    elf = pathlib.Path(sys.argv[1])
    sections = section_sizes(elf)
    ours = {part: sum(sections.get(name, 0) for name in names) for part, names in SECTIONS.items()}
    image = elf.with_suffix('.bin').read_bytes()
    program = len(image)
    symbols = reserved_symbols(elf)
    reserved = sum(size for size, _ in symbols)
    fixed = ours['data'] + ours['bss'] - reserved
    fixed_original = ORIGINAL['data'] + ORIGINAL['bss']
    rows = [
        ('program', program, ORIGINAL['program'], PROGRAM_LIMIT, f'{100 * program / SLOT_BYTES:.1f} % of the slot, limit 85 %'),
        ('code in internal RAM', ours['iram'], ORIGINAL['iram'], iram_limit(elf.with_name('sdkconfig')), ''),
        ('fixed data without reserved', fixed, fixed_original, fixed_original, f'data {ours["data"]}, bss {ours["bss"] - reserved}'),
        ('reserved: stacks, queues, locks', reserved, None, None, 'the original takes these from the heap'),
        ('fixed data in PSRAM', ours['psram'], None, None, ''),
        ('PSRAM with the program', program + ours['psram'], None, PSRAM_LIMIT, 'the program runs from there; a build that does not fit would not start'),
    ]
    print(f'{"bytes":<33}{"ours":>10}{"original":>11}{"limit":>11}')
    broken = ['a test build in the wrong place'] if (TEST_MARK in image) != elf.stem.endswith('_test') else []
    if os.fsencode(pathlib.Path.home()) + b'/' in image:
        broken.append("the builder's home folder in the program")
    for name, size, original, limit, note in rows:
        print(f'{name:<33}{size:>10}{original if original else "-":>11}{limit if limit else "-":>11}  {note}'.rstrip())
        if limit and size > limit:
            broken.append(name)
    for size, name in symbols[:20]:
        print(f'    {size:>7}  {name}')
    broken += [f'{name} lies where the boot loader writes' for name in names_in_bootloader_bytes(elf)]
    if broken:
        print('NOT ALLOWED: ' + ', '.join(broken))
    return 1 if broken else 0


if __name__ == '__main__':
    sys.exit(main())
