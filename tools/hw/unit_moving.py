#!/usr/bin/env python3
"""F11 with whole images: ours, the original, ours, the original, one after the other on the same flash, each started by the vendor's boot loader as on the unit.

    OT3_SMALL=1 tools/run/heavy.sh python3 -I tools/hw/unit_moving.py BUILD FOLDER NAME...

BUILD: a folder with open_thermostat3.bin and .elf. FOLDER/NAME.bin: the storage to begin with, `nvs` and `nvs1`, as moving.py leaves it. After each program every entry of
`nvs` must be the same, except what F11 allows; the original must leave `nvs1` alone byte for byte. A made-up network is put in where the Wi-Fi library keeps it, by the original's
own storage code: it must stay in both directions. No boiler, no radio, no clock: this shows that both start and what they write by themselves in SECONDS, not how they heat.
FOLDER/NAME-unit-1-ours.gdb to -4-original.gdb: what the debugger said about each of the four.
Needs reference/, without it "skipped" and 77. Ends with 1 if there is a difference, with 3 if the test itself could not work: then it says nothing about the programs.
"""
import hashlib
import os
import re
import struct
import subprocess
import sys

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import unit_start
from moving import START_VALUES, Report, commit_of_checks, content_of, has_never_heated, skip_without
from moving_original import Library
from nvs_area import AREA_SIZE, PLACES, by_name, read_area

# Errors that ours logs only because unit_skips.py leaves out the radio: Bluetooth answers ESP_FAIL, and Wi-Fi was never started (ESP_ERR_WIFI_NOT_STARTED).
OF_THE_EMULATOR = '0x0', '0xffffffff', '0x3002'
LIMIT = 900  # seconds of the computer for one program
BROKEN = 3  # exit code: neither a difference nor none
SECONDS = 50  # at about 60 s the chip goes to sleep, and the emulator never wakes it
WIFI = 'nvs.net80211'  # name space of the Wi-Fi library
NETWORK = {'sta.ssid': (8).to_bytes(4, 'little') + b'made-up.'.ljust(32, b'\0'), 'sta.pswd': b'not-a-secret'.ljust(65, b'\0')}
# What a program may write by itself, and only where nothing was: F11, "What ours may write", and the Wi-Fi library on both sides.
ADDED = (('ot-thermostat', 'mqttIdTopics'), (WIFI, 'ap.sndchan'), (WIFI, 'opmode'))
# Ours alone, and only on a storage with which nobody has heated: the start values of the PID (docs/design-decisions.md, no. 89).
START_PID = {('ot-thermostat', key): ('blob', content_of('float', START_VALUES[key])) for key in ('pidKp', 'pidKi')}


def commit_of(version):
    """An image names its commit; a released one its number, and the tag of the same name says the commit (firmware/version.sh)."""
    if not re.fullmatch(r'\d+\.\d+\.\d+', version):
        return version
    answer = subprocess.run(['git', '-C', HERE, 'rev-parse', '--quiet', '--verify', '--short=8', f'refs/tags/{version}^{{commit}}'], capture_output=True, text=True, check=False)
    return answer.stdout.strip() or f'unknown-no-tag-{version}'


def name_image(build):
    """First line of every output: which image this result is about. The .elf must be the one it was made of."""
    with open(os.path.join(build, 'open_thermostat3.bin'), 'rb') as file:
        image = file.read()
    with open(os.path.join(build, 'open_thermostat3.elf'), 'rb') as file:
        elf = hashlib.sha256(file.read()).digest()
    magic, version, elf_in_image = struct.unpack_from('<I12x32s96x32s', image, 0x20)  # esp_app_desc_t
    version = version.split(b'\0')[0].decode('ascii', 'replace')
    if magic != 0xABCD5432 or not version:
        sys.exit('the image does not say which commit it was built from')
    if elf_in_image != elf:
        sys.exit('open_thermostat3.elf does not belong to open_thermostat3.bin')
    print(f'image: open_thermostat3.bin, version {version}, commit {commit_of(version)}, sha256 {hashlib.sha256(image).hexdigest()}; checks: commit {commit_of_checks()}', flush=True)


def show(entry):
    """Numbers with their value, texts and blobs only with their length: they may be names or passwords."""
    if not entry:
        return 'missing'
    kind, content = entry
    return f'{kind} of {len(content)} bytes' if kind == 'str' or len(content) > 8 else f'{kind} {content.hex()}'


def result_of(path):
    """The last word of unit_skips.py, and the errors that ours logged. No last word: either the script broke, or the emulator was stopped after its time."""
    lines = []
    if os.path.exists(path):
        with open(path, encoding='utf-8', errors='replace') as file:
            lines = file.read().splitlines()
    last = [line for line in lines if line.startswith(('reached', 'PANIC', 'STANDS'))]
    broke = [line for line in lines if line.startswith(('Python Exception', 'Error occurred in Python')) or 'Error in sourced command file' in line]
    if broke or not last and 'BEGUN' not in lines:
        print(f'  ! BROKEN OFF: the test itself did not work, this says nothing about the program: {broke[0] if broke else "the debugger did not begin"}, see {path}', flush=True)
        sys.exit(BROKEN)
    errors = [line for line in lines if line.startswith('ERROR') and line.split()[1] not in OF_THE_EMULATOR]
    return last[-1] if last else f'began, but no end within {LIMIT} s of the computer, see {path}', errors


def start(report, step, who, flash_file, build):
    """One program on this flash. The place for programs gets its image, everything else stays."""
    root = unit_start.project()
    image = unit_start.image_of('original' if who == 'original' else build, root)
    with open(flash_file, 'r+b') as file:
        file.seek(unit_start.SLOTS[0])
        file.write(image.ljust(unit_start.SLOTS[1] - unit_start.SLOTS[0], b'\xff'))
    out = flash_file.removesuffix('.flash')
    if os.path.exists(out + '.gdb'):
        os.remove(out + '.gdb')  # of the program before: if this one does not even start, its "reached" must not count
    tests = os.environ.get('DEVICE_TESTS', os.path.join(HERE, '../../tests/device'))
    subprocess.run([sys.executable, '-I', os.path.join(HERE, 'unit_start.py'), 'original' if who == 'original' else build, out, '--keep', '--seconds', str(LIMIT),
                    '--gdb', os.path.join(HERE, 'unit_skips.py')], check=False, env={**os.environ, 'WHO': who, 'SECONDS_CHIP': str(SECONDS), 'DEVICE_TESTS': tests})
    kept = f'{out}-{step}-{who}.gdb'
    if os.path.exists(out + '.gdb'):
        os.replace(out + '.gdb', kept)  # the next program writes there again
    last, errors = result_of(kept)
    for error in errors:
        report.finding(f'{who} logs {error}')
    if not last.startswith('reached') or int(last.split()[1]) < SECONDS:
        report.finding(f'{who}, {SECONDS} s wanted: {last}')
    report.say(f'  {who}: {last}')
    with open(flash_file, 'rb') as file:
        return file.read()


def may_change(name, old, new, may_start_pid):
    if name in START_PID:
        return may_start_pid and old is None and new == START_PID[name]
    return (name in ADDED and old is None) or (name[1].startswith('floorMode') and new is None)


def with_network(area):
    """The area `nvs` after the Wi-Fi library has stored a network."""
    library = Library()
    errors = [library.boot(area)[0], library.open(WIFI), *(library.set_entry(key, 'nvs_set_blob', content.hex()) for key, content in NETWORK.items())]
    if any(errors):
        sys.exit(f'the network cannot be stored: {errors}')
    return bytes(library.flash)


def compare(report, who, before, after):
    old, new = (by_name(read_area(flash[PLACES['nvs']])[0]) for flash in (before, after))
    changes = [name for name in sorted(old.keys() | new.keys()) if old.get(name) != new.get(name)]
    may_start_pid = who == 'ours' and has_never_heated([*old, *by_name(read_area(before[PLACES['nvs1']])[0])])
    allowed = [name for name in changes if may_change(name, old.get(name), new.get(name), may_start_pid)]
    for name in changes:
        if name not in allowed:
            report.finding(f'{who} changes {"/".join(name)}: {show(old.get(name))} becomes {show(new.get(name))}')
    if {key: new.get((WIFI, key)) for key in NETWORK} != {key: ('blob', content) for key, content in NETWORK.items()}:
        report.finding(f'{who}: the stored network is not the one that was put in')
    own = 'unchanged' if before[PLACES['nvs1']] == after[PLACES['nvs1']] else 'written'
    if who == 'original' and own != 'unchanged':
        report.finding('the original has written into nvs1')
    report.say(f'  {who}: {len(new)} entries, allowed changes: {", ".join(f"{name[1]} ({show(old.get(name))} becomes {show(new.get(name))})" for name in allowed) or "none"}; nvs1 {own}')


def chain(report, build, folder, name):
    with open(os.path.join(folder, name + '.bin'), 'rb') as file:
        areas = file.read()
    flash = unit_start.make_flash(unit_start.project(), build, None, False)
    areas = with_network(areas[:AREA_SIZE]) + areas[AREA_SIZE:]
    for place, area in zip(('nvs', 'nvs1'), (areas[:AREA_SIZE], areas[AREA_SIZE:])):
        begin = PLACES[place].start
        flash[begin:begin + len(area)] = area
    flash_file = os.path.join(folder, name + '-unit.flash')
    with open(flash_file, 'wb') as file:
        file.write(flash)
    report.say(f'{name}: {len(read_area(areas[:AREA_SIZE])[0])} entries')
    before = bytes(flash)
    for step, who in enumerate(('ours', 'original', 'ours', 'original'), 1):
        after = start(report, step, who, flash_file, build)
        compare(report, who, before, after)
        before = after
    os.remove(flash_file)


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    build, folder, *names = sys.argv[1:]
    skip_without(os.path.join(build, 'open_thermostat3.elf'))
    name_image(build)
    report = Report()
    for name in names:
        chain(report, build, folder, name)
    sys.exit(report.end())


if __name__ == '__main__':
    main()
