#!/usr/bin/env python3
"""Starts a whole image in the emulator as the unit does: with the vendor's boot loader, which the unit keeps.

    OT3_SMALL=1 tools/run/heavy.sh python3 -I tools/hw/unit_start.py BUILD OUT [--seconds 60] [--own-boot] [--other BUILD] [--keep] [--gdb SCRIPT] [-- more options of QEMU]

BUILD: a folder with open_thermostat3.bin, or `original` (3.0.0; it needs a script for --gdb that skips what the emulator lacks). OUT: start of the file names of the results:
OUT.flash (the 8 MB afterwards), OUT.console (first serial line; the variant `compare` prints nothing there), OUT.gdb (what SCRIPT prints).
--own-boot takes our own boot loader from BUILD, to compare. --other puts a second image into the second place. --keep goes on with OUT.flash.
Boot loader and table of the vendor lie in reference/firmware/web-flasher-3.0.0 and never go into the repository. The unit number is made up.
"""
import argparse
import hashlib
import os
import random
import struct
import subprocess
import sys
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
UNIT_NUMBER = bytes(range(0xA1, 0xA7))
SLOTS = 0x10000, 0x3E0000
OTADATA = 0xE000


def project():
    """The main folder of the project: reference/ and .toolchain/ are only there, not in further working folders of git."""
    common = subprocess.run(['git', '-C', HERE, 'rev-parse', '--path-format=absolute', '--git-common-dir'], check=True, capture_output=True, text=True).stdout
    return os.path.dirname(common.strip())


def read(*path):
    with open(os.path.join(*path), 'rb') as file:
        return file.read()


def original(root):
    """The original with a made-up unit number; without one it sleeps for ten minutes. Checksum and hash are made new."""
    image = bytearray(read(root, 'reference/firmware/3.0.0-stock.bin'))
    place = image.find(bytes.fromhex('234029')) + 3
    if image[place:place + 6] != bytes(6):
        sys.exit('the place for the unit number is not where it should be')
    image[place:place + 6] = UNIT_NUMBER
    at, check = 24, 0xEF
    for _ in range(image[1]):
        size = struct.unpack_from('<I', image, at + 4)[0]
        for byte in image[at + 8:at + 8 + size]:
            check ^= byte
        at += 8 + size
    end = at + 16 & ~15
    image[end - 1] = check
    return image[:end] + hashlib.sha256(image[:end]).digest()


def image_of(build, root):
    return original(root) if build == 'original' else read(build, 'open_thermostat3.bin')


def make_flash(root, build, other, own_boot):
    flash = bytearray(b'\xff' * 0x800000)
    vendor = os.path.join(root, 'reference/firmware/web-flasher-3.0.0')
    boot = read(build, 'bootloader/bootloader.bin') if own_boot else read(vendor, 'bootloader.bin')
    sequence = struct.pack('<I', 1)  # a valid entry, as on a unit that has started before: the emulator crashes when the boot loader writes the first one
    entry = sequence + b'\xff' * 20 + struct.pack('<II', 2, zlib.crc32(sequence, 0xFFFFFFFF))
    parts = {0: boot, 0x8000: read(vendor, 'partitions.bin'), OTADATA: entry, SLOTS[0]: image_of(build, root)}
    if other:
        parts[SLOTS[1]] = image_of(other, root)
    for at, content in parts.items():
        flash[at:at + len(content)] = content
    return flash


def main():
    own, _, more = ' '.join(sys.argv[1:]).partition(' -- ')
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('build')
    parser.add_argument('out')
    parser.add_argument('--seconds', type=int, default=60)
    parser.add_argument('--other')
    parser.add_argument('--gdb')
    parser.add_argument('--own-boot', action='store_true')
    parser.add_argument('--keep', action='store_true')
    wanted = parser.parse_args(own.split())
    root = project()
    if not wanted.keep:
        with open(wanted.out + '.flash', 'wb') as file:
            file.write(make_flash(root, wanted.build, wanted.other, wanted.own_boot))
    fuses = bytearray(1024)
    fuses[38] = 0x0C  # chip revision 0.3
    fuses[24:30] = UNIT_NUMBER[::-1]
    with open(wanted.out + '.efuse', 'wb') as file:
        file.write(fuses)
    command = [os.path.join(root, 'tools/esp/qemu-esp32s3.sh'), '-m', '8M', '-global', 'driver=ssi_psram,property=is_octal,value=true',
               '-drive', f'file={wanted.out}.flash,if=mtd,format=raw', '-drive', f'file={wanted.out}.efuse,if=none,format=raw,id=efuse',
               '-global', 'driver=nvram.esp32s3.efuse,property=drive,value=efuse', '-global', 'driver=timer.esp32s3.timg,property=wdt_disable,value=true',
               '-nic', 'none', '-display', 'none', '-monitor', 'none', '-serial', f'file:{wanted.out}.console'] + more.split()
    port = random.randint(20000, 29000)
    if wanted.gdb:
        command += ['-gdb', f'tcp:127.0.0.1:{port}', '-S']
    with open(wanted.out + '.qemu', 'wb') as log:
        emulator = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=log, stderr=log)
        try:
            if wanted.gdb:
                time.sleep(3)
                debug(root, wanted, port)
            else:
                emulator.wait(wanted.seconds)
        except subprocess.TimeoutExpired:
            pass  # the end of the run, as intended
        finally:
            emulator.terminate()
            emulator.wait()


def debug(root, wanted, port):
    folder = os.path.join(root, '.toolchain/esp/tools/tools/xtensa-esp-elf-gdb')
    program = os.path.join(folder, sorted(os.listdir(folder))[-1], 'xtensa-esp-elf-gdb/bin/xtensa-esp32s3-elf-gdb')
    symbols = [] if wanted.build == 'original' else [os.path.join(wanted.build, 'open_thermostat3.elf')]
    # A released image names ESP-IDF's folder only as /toolchain; the scripts find the source beside this one (tests/device/emulator_gdb.py). Any version will do, the image names its own.
    idf = os.environ.get('IDF_PATH') or os.path.join(root, '.toolchain/esp/esp-idf')
    with open(wanted.out + '.gdb', 'wb') as log:
        subprocess.run([program, '-nx', '-batch', '-ex', 'set pagination off', '-ex', f'target remote 127.0.0.1:{port}', '-ex', f'source {wanted.gdb}', *symbols],
                       timeout=wanted.seconds, stdin=subprocess.DEVNULL, stdout=log, stderr=log, check=False, env={**os.environ, 'OUT': wanted.out, 'IDF_PATH': idf})


if __name__ == '__main__':
    main()
