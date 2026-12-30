"""One thermostat in the emulator: its flash in a file, start, cut of the power, console and requests."""
import hashlib
import os
import pathlib
import re
import signal
import socket
import struct
import subprocess
import time
import zlib

HERE = pathlib.Path(__file__).resolve().parent
TOP = HERE.parents[2]
BUILT = TOP / f"build/update_emulator-{os.environ.get('OT3_IDF', '5.5.5')}"
# Another one than ours, such as the one that a unit was delivered with. It stays where it is; nothing of it is kept here.
BOOTLOADER = pathlib.Path(os.environ.get('OT3_BOOTLOADER', BUILT / 'bootloader/bootloader.bin'))
FLASH_BYTES = 8 * 1024 * 1024
OTADATA = 0xE000
OWN_AREA, OWN_AREA_BYTES = 0x7B0000, 0x40000    # with the record of the update
SLOTS = (0x10000, 0x3E0000)
SLOT_BYTES = 0x3D0000
NEW, ON_TRIAL, VALID, INVALID, ABORTED = range(5)    # states in the list of starts
VERSION_AT, BUILD_AT = 48, 176    # in the program: the text and the checksum that tell one build from another


def program(version):
    """The test program under another name, as if it had been built again."""
    image = bytearray((BUILT / 'open_thermostat3_emulator.bin').read_bytes()[:-32])
    before = image[VERSION_AT:VERSION_AT + 32] + image[BUILD_AT:BUILD_AT + 32]
    after = version.encode().ljust(32, b'\0') + hashlib.sha256(version.encode()).digest()
    image[VERSION_AT:VERSION_AT + 32], image[BUILD_AT:BUILD_AT + 32] = after[:32], after[32:]
    for byte in before + after:
        image[-1] ^= byte    # ESP-IDF's simple checksum over all segments is the last byte before the SHA-256
    return bytes(image) + hashlib.sha256(image).digest()


def start_entry(sequence, state):
    head = struct.pack('<I', sequence)
    return head + b'\xff' * 20 + struct.pack('<II', state, zlib.crc32(head, 0xFFFFFFFF) & 0xFFFFFFFF)


def starts_in(flash):
    """The list of starts: for each of its two places (sequence, state), or None if nothing valid is there."""
    entries = []
    for at in (OTADATA, OTADATA + 0x1000):
        sequence, state, check = struct.unpack('<I20xII', flash[at:at + 32])
        is_valid = sequence != 0xFFFFFFFF and check == zlib.crc32(flash[at:at + 4], 0xFFFFFFFF) & 0xFFFFFFFF
        entries.append((sequence, state) if is_valid else None)
    return entries


def slot_that_starts(flash):
    """As ESP-IDF's bootloader chooses: the highest sequence that was not given up; without one, the first slot."""
    usable = [entry[0] for entry in starts_in(flash) if entry and entry[1] not in (INVALID, ABORTED)]
    return (max(usable) - 1) % 2 if usable else 0


def is_start_unwatched(flash):
    """After the first start of a new version: has the bootloader left it as "new"? Then only the program itself can go back."""
    return max(entry for entry in starts_in(flash) if entry)[1] == NEW


def number_of(image):
    """The unit's number in the vendor's program, or None."""
    found = re.search(rb'\x23\x40\x29(.{6})\x67\x3f\x24', image, re.S)
    return found and found.group(1)


class Unit:
    """Has `version` confirmed in slot 0; the other slot is empty."""

    def __init__(self, folder, version, backup=None):
        """backup: the whole flash of a real unit; then `version` is put beside its program, as by the first installation (F08, section 11)."""
        self.folder = pathlib.Path(folder)
        self.folder.mkdir(parents=True, exist_ok=True)
        self.flash_file, self.fuses, self.console = (self.folder / name for name in ('flash.bin', 'fuses.bin', 'console.txt'))
        self.flash_file.write_bytes(self.first_installation(backup, version) if backup else self.new_flash(version))
        fuses = bytearray(1024)
        fuses[38] = 0x0C    # chip revision 0.3, as ESP-IDF's own start of the emulator has it
        number = backup and number_of(backup)
        if number:
            fuses[24:30] = number[::-1]
        self.fuses.write_bytes(fuses)
        self.console.write_bytes(b'')
        self.process, self.port = None, 0
        self.has_crashed = False
        self.has_watchdog = False    # with it, a start on a busy computer can take too long for the chip

    @staticmethod
    def new_flash(version):
        flash = bytearray(b'\xff' * FLASH_BYTES)
        for at, part in ((0, BOOTLOADER), (0x8000, BUILT / 'partition_table/partition-table.bin')):
            content = part.read_bytes()
            flash[at:at + len(content)] = content
        flash[OTADATA:OTADATA + 32] = start_entry(1, 2)
        content = program(version)
        flash[SLOTS[0]:SLOTS[0] + len(content)] = content
        return flash

    @staticmethod
    def first_installation(backup, version):
        """Into the slot that is not in use, marked "new". Bootloader, partition table and settings stay as they are."""
        flash = bytearray(backup)
        in_use = slot_that_starts(flash)
        entries = starts_in(flash)
        last = max((entry[0] for entry in entries if entry), default=0)
        sequence = next(number for number in (last + 1, last + 2) if (number - 1) % 2 != in_use)
        place = 1 if entries[0] and entries[0][0] == last else 0    # not over the entry that holds now
        at = OTADATA + 0x1000 * place
        flash[at:at + 0x1000] = start_entry(sequence, NEW).ljust(0x1000, b'\xff')
        content, slot = program(version), SLOTS[1 - in_use]
        flash[slot:slot + SLOT_BYTES] = content.ljust(SLOT_BYTES, b'\xff')
        return flash

    def flash(self):
        return self.flash_file.read_bytes()

    def power_on(self):
        with socket.socket() as free:
            free.bind(('127.0.0.1', 0))
            self.port = free.getsockname()[1]
        (self.folder / 'serial.txt').write_bytes(b'')
        self.process = subprocess.Popen(
            [TOP / 'tools/esp/qemu-esp32s3.sh', '-m', '8M', '-drive', f'file={self.flash_file},if=mtd,format=raw',
             '-drive', f'file={self.fuses},if=none,format=raw,id=efuse', '-global', 'driver=nvram.esp32s3.efuse,property=drive,value=efuse',
             '-global', f'driver=timer.esp32s3.timg,property=wdt_disable,value={str(not self.has_watchdog).lower()}',
             '-nic', f'user,model=open_eth,restrict=on,hostfwd=tcp:127.0.0.1:{self.port}-:80',
             '-display', 'none', '-monitor', 'none', '-serial', f'file:{self.folder}/serial.txt'],
            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=(self.folder / 'emulator.txt').open('w'))

    def cut_power(self):
        """The emulator is killed at once; what it has written to the file stays."""
        self.has_crashed = self.emulator_has_crashed()
        self.process.kill()
        self.process.wait()
        with self.console.open('ab') as every_run, (self.folder / 'serial.txt').open('rb') as this_run:
            every_run.write(this_run.read() + b'\n--- power cut ---\n')

    def emulator_has_crashed(self):
        """The emulator itself, not the program in it, in this start or an earlier one: QEMU 9.2.2 sometimes ends with a segmentation fault, when one core uses
        an entry of its table of addresses that another thread is just clearing."""
        return self.has_crashed or self.process is not None and self.process.poll() not in (None, 0, -signal.SIGKILL)

    def said(self):
        """The marked lines of the console since the power came."""
        text = (self.folder / 'serial.txt').read_bytes().decode(errors='replace')
        return [line for line in text.splitlines() if line.startswith(('START ', 'CHECKED ', 'REDUCED ', 'CONNECTED', 'RESTART'))]

    def starts(self):
        return [line.split()[1] for line in self.said() if line.startswith('START ')]

    def wait(self, is_reached, seconds, pause=0.05):
        """False if it did not come within the time, or if the emulator has ended."""
        end = time.monotonic() + seconds
        while not is_reached():
            if time.monotonic() > end or self.process.poll() is not None:
                return False
            time.sleep(pause)
        return True

    def ask(self, line, body=b'', pause=None):
        """One request; returns the whole answer, or '' if the connection was lost. pause(sent) is called between the parts of the body."""
        try:
            with socket.create_connection(('127.0.0.1', self.port), timeout=30) as connection:
                connection.sendall(line.encode() + b'\n')
                for at in range(0, len(body), 65536):
                    connection.sendall(body[at:at + 65536])
                    if pause:
                        pause(at)
                answer = b''
                while part := connection.recv(4096):
                    answer += part
                return answer.decode()
        except OSError:
            return ''

    def state(self):
        lines = self.ask('GET / HTTP/1.0\r\n\r').splitlines()
        state = dict(line.split('=', 1) for line in lines if '=' in line)
        state['progress'] = lines[2] if len(lines) > 2 else ''
        return state

    def install(self, version, **options):
        content = program(version)
        return self.ask(f'PUT {len(content)}', content, **options)
